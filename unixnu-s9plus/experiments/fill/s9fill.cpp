// SPDX-License-Identifier: MIT
// s9fill: Turnip's fill rate on the S9+ under iOS 27, away from Core Animation (unixnu-s9plus experiments/fill, 2026-12-17).
//
// The Settings frame's slow first pass is large solid fills: a 5-instruction, no-texture fragment shader, no blending, one
// sample, writing BGRA8 into a 1440 x 2960 pass with an RGBA16F and an R32F target bound but never written, and it fills at
// ~1.5 Gpx/s or less (experiments/scroll draws1). This draws the same thing alone: k full-screen triangles of a constant
// colour (UniXNU's smoke_swap.vert and smoke_triangle.frag) into a 1440 x 2960 BGRA8 target that the pass loads and stores,
// with 1 or 3 colour attachments (the other two don't-care, as Core Animation's), in system memory and GMEM
// (tu_sheng_set_thread_render_mode), with the BGRA8 target linear (as an IOSurface) or optimally tiled. Each case runs five
// times; a pass is timed by two timestamps around it (vkCmdWriteTimestamp, bottom of pipe) and by the CPU around the submit.
// The cost of one draw is the slope over k = 0, 1, 4, 16. fill2 (2026-12-17): 1 target ~10 Gpx/s in GMEM, 3 targets ~1.6 Gpx/s in
// both modes and tilings; att3m (write mask 0 on targets 1-2) and att3u (them unused in the subpass) tell which setting costs it.
//
//   s9fill [path to libvulkan_freedreno.dylib]
//
// Prints one line per case and one fit per configuration. Needs the AGXDeviceUserClient grant (as adrenoprobed), a trust
// cache entry and the PAC rewriter's code ranges (it is arm64e). It creates its own Vulkan device next to the render
// server's; the screen is left alone.
#include "NativeTurnipSmoke.h"
#include "NativeTurnipShaders.h"
#include <algorithm>
#include <mach/mach_time.h>
#include <vector>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
using namespace turnip;

namespace {

constexpr uint32_t kW = 1440, kH = 2960;

struct Extra {
    PFN_vkCreateQueryPool vkCreateQueryPool = nullptr;
    PFN_vkDestroyQueryPool vkDestroyQueryPool = nullptr;
    PFN_vkCmdResetQueryPool vkCmdResetQueryPool = nullptr;
    PFN_vkCmdWriteTimestamp vkCmdWriteTimestamp = nullptr;
    PFN_vkGetQueryPoolResults vkGetQueryPoolResults = nullptr;
    PFN_vkCmdSetViewport vkCmdSetViewport = nullptr;
    PFN_vkCmdSetScissor vkCmdSetScissor = nullptr;
};

struct Image {
    VkImage image = nullptr;
    VkDeviceMemory memory = nullptr;
    VkImageView view = nullptr;
    const uint8_t *bytes = nullptr;   // mapped, linear only
    VkDeviceSize pitch = 0;
};

bool makeImage(Device &d, VkFormat format, bool linear, Image &o) {
    VkImageCreateInfo ic = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ic.imageType = VK_IMAGE_TYPE_2D;
    ic.format = format;
    ic.extent = {kW, kH, 1};
    ic.mipLevels = 1;
    ic.arrayLayers = 1;
    ic.samples = VK_SAMPLE_COUNT_1_BIT;
    ic.tiling = linear ? VK_IMAGE_TILING_LINEAR : VK_IMAGE_TILING_OPTIMAL;
    ic.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (d.vkCreateImage(d.device, &ic, nullptr, &o.image) != VK_SUCCESS) return false;
    VkMemoryRequirements req = {};
    d.vkGetImageMemoryRequirements(d.device, o.image, &req);
    VkMemoryAllocateInfo mai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = d.memoryType(req.memoryTypeBits, linear ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
                                                                  : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mai.memoryTypeIndex == UINT32_MAX) mai.memoryTypeIndex = d.memoryType(req.memoryTypeBits, 0);
    if (mai.memoryTypeIndex == UINT32_MAX || d.vkAllocateMemory(d.device, &mai, nullptr, &o.memory) != VK_SUCCESS ||
        d.vkBindImageMemory(d.device, o.image, o.memory, 0) != VK_SUCCESS) return false;
    if (linear) {
        void *mapped = nullptr;
        if (d.vkMapMemory(d.device, o.memory, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS) return false;
        o.bytes = static_cast<const uint8_t *>(mapped);
        o.pitch = kW * 4;   // Turnip's linear BGRA8 at this width (1440 x 4 is 64-byte aligned)
    }
    VkImageViewCreateInfo vc = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vc.image = o.image;
    vc.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vc.format = format;
    vc.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    return d.vkCreateImageView(d.device, &vc, nullptr, &o.view) == VK_SUCCESS;
}

void destroy(Device &d, Image &o) {
    if (o.view) d.vkDestroyImageView(d.device, o.view, nullptr);
    if (o.image) d.vkDestroyImage(d.device, o.image, nullptr);
    if (o.memory) {
        if (o.bytes) d.vkUnmapMemory(d.device, o.memory);
        d.vkFreeMemory(d.device, o.memory, nullptr);
    }
    o = Image();
}

struct Pass {
    VkRenderPass pass = nullptr;
    VkFramebuffer framebuffer = nullptr;
    VkPipeline pipeline = nullptr;
};

// variant 0: as Core Animation (every target referenced, write mask f); 1: targets 1 and 2 with write mask 0; 2: targets 1 and 2
// VK_ATTACHMENT_UNUSED in the subpass; 3: the subpass has only target 0; 4: all three targets BGRA8 (as 0, write mask f).
bool makePass(Device &d, uint32_t colors, int variant, const VkImageView *views, VkShaderModule vs, VkShaderModule fs,
              VkPipelineLayout layout, Pass &p) {
    const VkFormat formats[3] = {VK_FORMAT_B8G8R8A8_UNORM, variant == 4 ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_R16G16B16A16_SFLOAT,
                                 variant == 4 ? VK_FORMAT_B8G8R8A8_UNORM : VK_FORMAT_R32_SFLOAT};
    VkAttachmentDescription att[3];
    VkAttachmentReference ref[3];
    for (uint32_t i = 0; i < colors; ++i) {
        const bool keep = i == 0;
        att[i] = {0, formats[i], VK_SAMPLE_COUNT_1_BIT, keep ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                  keep ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                  VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL};
        ref[i] = {variant == 2 && i ? VK_ATTACHMENT_UNUSED : i, VK_IMAGE_LAYOUT_GENERAL};
    }
    VkSubpassDescription subpass = {};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = variant == 3 ? 1 : colors;
    subpass.pColorAttachments = ref;
    VkSubpassDependency dep = {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                               VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_HOST_READ_BIT, 0};
    VkRenderPassCreateInfo rp = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = colors;
    rp.pAttachments = att;
    rp.subpassCount = 1;
    rp.pSubpasses = &subpass;
    rp.dependencyCount = 1;
    rp.pDependencies = &dep;
    if (d.vkCreateRenderPass(d.device, &rp, nullptr, &p.pass) != VK_SUCCESS) return false;
    VkFramebufferCreateInfo fb = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fb.renderPass = p.pass;
    fb.attachmentCount = colors;
    fb.pAttachments = views;
    fb.width = kW;
    fb.height = kH;
    fb.layers = 1;
    if (d.vkCreateFramebuffer(d.device, &fb, nullptr, &p.framebuffer) != VK_SUCCESS) return false;
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState blend[3] = {};
    for (uint32_t i = 0; i < 3; ++i) blend[i].colorWriteMask = variant == 1 && i ? 0 : 0xf;
    VkPipelineColorBlendStateCreateInfo cb = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = variant == 3 ? 1 : colors;
    cb.pAttachments = blend;
    const VkDynamicState dynamic[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynamic;
    VkPipelineShaderStageCreateInfo stages[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr}};
    VkGraphicsPipelineCreateInfo gp = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dyn;
    gp.layout = layout;
    gp.renderPass = p.pass;
    return d.vkCreateGraphicsPipelines(d.device, nullptr, 1, &gp, nullptr, &p.pipeline) == VK_SUCCESS;
}

void destroy(Device &d, Pass &p) {
    if (p.pipeline) d.vkDestroyPipeline(d.device, p.pipeline, nullptr);
    if (p.framebuffer) d.vkDestroyFramebuffer(d.device, p.framebuffer, nullptr);
    if (p.pass) d.vkDestroyRenderPass(d.device, p.pass, nullptr);
    p = Pass();
}

double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    return v.empty() ? 0 : v[v.size() / 2];
}

}  // namespace

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    const char *path = argc > 1 ? argv[1] : "/private/var/ngpu/addons/NativeAdrenoMetal.bundle/libvulkan_freedreno.dylib";
    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) {printf("fill setup e1 %s\n", dlerror()); return 1;}
    auto setMode = reinterpret_cast<void (*)(char)>(dlsym(lib, "tu_sheng_set_thread_render_mode"));
    auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lib, "vk_icdGetInstanceProcAddr"));
    if (!setMode || !gipa) {printf("fill setup e1 symbols\n"); return 1;}
    auto createInstance = reinterpret_cast<PFN_vkCreateInstance>(gipa(nullptr, "vkCreateInstance"));
    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "s9fill";
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    VkInstance instance = nullptr;
    if (!createInstance || createInstance(&ici, nullptr, &instance) != VK_SUCCESS) {printf("fill setup e2\n"); return 1;}
    auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(gipa(instance, "vkEnumeratePhysicalDevices"));
    auto memoryProps = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(gipa(instance, "vkGetPhysicalDeviceMemoryProperties"));
    auto props = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(gipa(instance, "vkGetPhysicalDeviceProperties"));
    auto createDevice = reinterpret_cast<PFN_vkCreateDevice>(gipa(instance, "vkCreateDevice"));
    auto deviceProc = reinterpret_cast<PFN_vkGetDeviceProcAddr>(gipa(instance, "vkGetDeviceProcAddr"));
    uint32_t count = 1;
    VkPhysicalDevice physical = nullptr;
    if (!enumerate || !memoryProps || !props || !createDevice || !deviceProc || enumerate(instance, &count, &physical) < 0 || !physical) {
        printf("fill setup e3\n");
        return 1;
    }
    VkPhysicalDeviceProperties pp = {};
    props(physical, &pp);
    const double period = pp.limits.timestampPeriod;
    printf("fill device %s period %.3f ns valid-bits %u\n", pp.deviceName, period, pp.limits.timestampComputeAndGraphics);
    float priority = 1.0f;
    VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;
    VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    Device d;
    if (createDevice(physical, &dci, nullptr, &d.device) != VK_SUCCESS) {printf("fill setup e4\n"); return 1;}
    bool resolved = true;
#define FILL_RESOLVE(name) d.name = reinterpret_cast<PFN_##name>(deviceProc(d.device, #name)); resolved &= d.name != nullptr;
    TURNIP_DEVICE_FNS(FILL_RESOLVE)
#undef FILL_RESOLVE
    Extra x;
#define FILL_EXTRA(name) x.name = reinterpret_cast<PFN_##name>(deviceProc(d.device, #name)); resolved &= x.name != nullptr;
    FILL_EXTRA(vkCreateQueryPool) FILL_EXTRA(vkDestroyQueryPool) FILL_EXTRA(vkCmdResetQueryPool) FILL_EXTRA(vkCmdWriteTimestamp)
    FILL_EXTRA(vkGetQueryPoolResults) FILL_EXTRA(vkCmdSetViewport) FILL_EXTRA(vkCmdSetScissor)
#undef FILL_EXTRA
    if (!resolved) {printf("fill setup e5\n"); return 1;}
    memoryProps(physical, &d.memory);
    d.vkGetDeviceQueue(d.device, 0, 0, &d.queue);
    VkCommandPoolCreateInfo pci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    if (d.vkCreateCommandPool(d.device, &pci, nullptr, &d.pool) != VK_SUCCESS) {printf("fill setup e6\n"); return 1;}
    cai.commandPool = d.pool;
    if (d.vkAllocateCommandBuffers(d.device, &cai, &d.cmd) != VK_SUCCESS) {printf("fill setup e6\n"); return 1;}
    VkQueryPoolCreateInfo qp = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qp.queryType = VK_QUERY_TYPE_TIMESTAMP;
    qp.queryCount = 2;
    VkQueryPool queries = nullptr;
    if (x.vkCreateQueryPool(d.device, &qp, nullptr, &queries) != VK_SUCCESS) {printf("fill setup e7\n"); return 1;}
    VkShaderModule vs = shaderModule(d, kSpv_smoke_swap_vert, sizeof kSpv_smoke_swap_vert);
    VkShaderModule fs = shaderModule(d, kSpv_smoke_triangle_frag, sizeof kSpv_smoke_triangle_frag);
    VkPushConstantRange push = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16};
    VkPipelineLayoutCreateInfo pl = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &push;
    VkPipelineLayout layout = nullptr;
    if (!vs || !fs || d.vkCreatePipelineLayout(d.device, &pl, nullptr, &layout) != VK_SUCCESS) {printf("fill setup e8\n"); return 1;}
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);

    const double mpx = double(kW) * kH / 1e6;
    const uint32_t drawCounts[4] = {0, 1, 4, 16};
    for (const bool linear : {true}) {
        Image images[5];
        const VkFormat formats[5] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R32_SFLOAT, VK_FORMAT_B8G8R8A8_UNORM,
                                     VK_FORMAT_B8G8R8A8_UNORM};
        bool ok = true;
        for (int i = 0; i < 5 && ok; ++i) ok = makeImage(d, formats[i], i == 0 ? linear : false, images[i]);
        if (!ok) {printf("fill images e9 linear=%d\n", linear); for (auto &im : images) destroy(d, im); continue;}
        const struct {uint32_t colors; int variant;} configs[5] = {{1, 0}, {3, 0}, {3, 2}, {3, 3}, {3, 4}};
        for (const auto &config : configs) {
            const uint32_t colors = config.colors;
            const int variant = config.variant;
            const VkImageView views[3] = {images[0].view, images[variant == 4 ? 3 : 1].view, images[variant == 4 ? 4 : 2].view};
            Pass p;
            if (!makePass(d, colors, variant, views, vs, fs, layout, p)) {printf("fill pass e10 colors=%u\n", colors); destroy(d, p); continue;}
            for (const char mode : {'s', 'g'}) {
                double gpuMs[4] = {}, wallMs[4] = {};
                for (int k = 0; k < 4; ++k) {
                    std::vector<double> gpu, wall;
                    for (int rep = 0; rep < 6; ++rep) {
                        setMode(mode);
                        if (d.begin() != VK_SUCCESS) break;
                        x.vkCmdResetQueryPool(d.cmd, queries, 0, 2);
                        x.vkCmdWriteTimestamp(d.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, 0);
                        VkRenderPassBeginInfo rb = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
                        rb.renderPass = p.pass;
                        rb.framebuffer = p.framebuffer;
                        rb.renderArea = {{0, 0}, {kW, kH}};
                        d.vkCmdBeginRenderPass(d.cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
                        const VkViewport viewport = {0, 0, float(kW), float(kH), 0, 1};
                        const VkRect2D scissor = {{0, 0}, {kW, kH}};
                        x.vkCmdSetViewport(d.cmd, 0, 1, &viewport);
                        x.vkCmdSetScissor(d.cmd, 0, 1, &scissor);
                        d.vkCmdBindPipeline(d.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p.pipeline);
                        for (uint32_t i = 0; i < drawCounts[k]; ++i) {
                            const float colour[4] = {0.2f, 0.4f, float(i & 1) * 0.6f + 0.2f, 1.0f};
                            d.vkCmdPushConstants(d.cmd, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof colour, colour);
                            d.vkCmdDraw(d.cmd, 3, 1, 0, 0);
                        }
                        d.vkCmdEndRenderPass(d.cmd);
                        x.vkCmdWriteTimestamp(d.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, 1);
                        const bool ended = d.vkEndCommandBuffer(d.cmd) == VK_SUCCESS;
                        setMode(0);
                        if (!ended) break;
                        const uint64_t t0 = mach_absolute_time();
                        if (d.submitAndWait() != VK_SUCCESS) {printf("fill submit failed\n"); break;}
                        const uint64_t t1 = mach_absolute_time();
                        uint64_t ts[2] = {};
                        if (x.vkGetQueryPoolResults(d.device, queries, 0, 2, sizeof ts, ts, 8,
                                                    VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) == VK_SUCCESS && ts[1] > ts[0])
                            gpu.push_back(double(ts[1] - ts[0]) * period / 1e6);
                        wall.push_back(double(t1 - t0) * tb.numer / tb.denom / 1e6);
                    }
                    if (!gpu.empty()) gpu.erase(gpu.begin());   // the first run warms the pipeline and the memory
                    if (!wall.empty()) wall.erase(wall.begin());
                    gpuMs[k] = median(gpu);
                    wallMs[k] = median(wall);
                    char pixel[16] = "-";
                    if (images[0].bytes && drawCounts[k]) {
                        const uint8_t *px = images[0].bytes + (kH / 2) * images[0].pitch + (kW / 2) * 4;
                        snprintf(pixel, sizeof pixel, "%02x%02x%02x", px[0], px[1], px[2]);
                    }
                    printf("fill %s att%u%s %s draws=%-2u gpu=%7.3f ms wall=%7.3f ms runs=%zu px=%s\n", mode == 'g' ? "gmem" : "sysm", colors,
                           &"\0m\0u\0s\0b"[2 * variant], linear ? "linear" : "optimal", drawCounts[k], gpuMs[k], wallMs[k], gpu.size(), pixel);
                }
                // Least-squares slope of the GPU time over the draw count: one full-screen draw's cost.
                double sx = 0, sy = 0, sxx = 0, sxy = 0;
                for (int k = 0; k < 4; ++k) {sx += drawCounts[k]; sy += gpuMs[k]; sxx += double(drawCounts[k]) * drawCounts[k]; sxy += drawCounts[k] * gpuMs[k];}
                const double slope = (4 * sxy - sx * sy) / (4 * sxx - sx * sx), base = (sy - slope * sx) / 4;
                printf("FIT %s att%u%s %s: pass %.3f ms + %.3f ms a full-screen draw = %.2f Gpx/s\n", mode == 'g' ? "gmem" : "sysm", colors,
                       &"\0m\0u\0s\0b"[2 * variant], linear ? "linear" : "optimal", base, slope, slope > 0 ? mpx / slope : 0.0);
            }
            destroy(d, p);
        }
        for (auto &im : images) destroy(d, im);
    }
    d.vkDeviceWaitIdle(d.device);
    d.vkDestroyPipelineLayout(d.device, layout, nullptr);
    d.vkDestroyShaderModule(d.device, vs, nullptr);
    d.vkDestroyShaderModule(d.device, fs, nullptr);
    x.vkDestroyQueryPool(d.device, queries, nullptr);
    d.vkDestroyCommandPool(d.device, d.pool, nullptr);
    d.vkDestroyDevice(d.device, nullptr);
    printf("fill done\n");
    return 0;
}
#pragma clang diagnostic pop

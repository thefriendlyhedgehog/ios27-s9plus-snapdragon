#include "XnuMemoryFixture.h"
#include "NativeAdrenoPool.h"
#include "NativeAdrenoMemory.h"
extern "C" int PE_parse_boot_argn(const char *,void *,int){return 0;}
extern "C" __attribute__((weak)) volatile uint32_t native_adreno_table_switches[8]={};
extern "C" unsigned int native_pmap_user_mappings(unsigned,void **,uint64_t *,char *){return 0;}
extern "C" int proc_selfpid(void){return 1;}
extern "C" void native_gpu_trace_record(...){}
IOReturn NativeAdrenoPoolAllocate(size_t,uint64_t,bool,NativeAdrenoPoolGrant **){return kIOReturnNoMemory;}
void NativeAdrenoPoolRelease(NativeAdrenoPoolGrant *){}
bool NativeAdrenoPoolContains(uint64_t,uint64_t){return false;}
bool NativeAdrenoPagesUncached(const NativeAdrenoPhysicalSpan *,size_t){return false;}
__attribute__((weak)) void NativeAdrenoNotePhase(unsigned,size_t){}
extern "C" volatile uint32_t native_gpu_dcvs[15]={};

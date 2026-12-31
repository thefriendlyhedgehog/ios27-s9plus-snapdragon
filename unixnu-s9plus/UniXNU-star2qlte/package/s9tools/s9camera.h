/*
 * sysctl debug.s9cam: the camera driver's frames (package/Sdm845Camera.cpp, s9cam=3 and up) for s9cam (s9cam.m).
 *
 * Only a program with the entitlement S9CAM_ENTITLEMENT may use it, root or not: apps get pictures from iOS's own camera service, with its
 * permission question and its green dot. The kernel has the same constants in Sdm845Camera.cpp; keep the two alike.
 *
 * Write an s9cam_control to start, change or stop the camera. Read an s9cam_header and the raw frame behind it: each read waits up to
 * half a second for a frame that wasn't given out yet. Without a read for two seconds the camera switches off.
 */
#ifndef S9CAMERA_H
#define S9CAMERA_H
#include <stdint.h>

#define S9CAM_ENTITLEMENT "org.unixnu.s9cam.frames"
#define S9CAM_VERSION 3
#define S9CAM_SLOWEST 2
#define S9CAM_RECORDING 2
#define S9CAM_QUICK 3
#define S9CAM_TELE_LINES 1609	/* the telephoto's max_exposure, to start it with; the header has it for each camera */
#define S9CAM_MAX_BYTES (3328 * 2048)	/* room to have behind the header, whatever the camera */

struct s9cam_control {
	uint32_t version;
	uint32_t on;		/* 0 off, 1 on, S9CAM_RECORDING: on, and a video is being recorded, so the clocks may go higher (Sdm845Thermal.cpp);
				 * S9CAM_QUICK: on, and iOS is busy opening Camera or changing its mode: no limit on the processors for that moment */
	uint32_t exposure;	/* lines: up to the header's max_exposure at 30 pictures a second, up to S9CAM_SLOWEST times that at fewer */
	uint32_t gain;		/* the sensor's code: the picture is 1024 / (1024 - code) times as bright; up to 960 */
	uint32_t bars;		/* the sensor's own colour bars instead of a picture */
	uint32_t camera;	/* 0 front, 1 main rear, 2 telephoto (EINVAL from a driver without it) */
	uint32_t focus;		/* the lens: 88 (far) to 511 (near); 0 leaves it where it is. The front one: 269 far (Lineage) */
	uint32_t light;		/* the light by the rear cameras: 0 off, 1 lamp (8 s at most), 2 flash (0.4 s at most, then 2 s of rest) */
};
struct s9cam_header {
	uint32_t version, bytes;	/* bytes of raw data behind this header */
	uint32_t width, height, line;	/* RAW10: four pixels in five bytes; line = bytes from one row to the next */
	uint32_t exposure, gain, max_exposure;
	uint32_t camera;
	uint32_t focus;			/* where the lens was as the frame ended; 0: no focus motor */
	uint64_t frame, uptime_ns;	/* a count since the camera came on; when the frame was complete */
};
#endif

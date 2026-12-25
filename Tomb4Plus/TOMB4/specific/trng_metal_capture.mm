#include "trng_metal_capture.h"

#import <Metal/Metal.h>
#import <Foundation/Foundation.h>

#include <cstdio>

extern "C" void T4PTryCaptureGPUFrames(const char* output_path, int32_t frame_count) {
	static bool attempted = false;
	static bool active = false;
	static int32_t frames_remaining = 0;

	if (active) {
		frames_remaining--;
		if (frames_remaining <= 0) {
			[[MTLCaptureManager sharedCaptureManager] stopCapture];
			active = false;
			fprintf(stderr, "T4P_GPU_CAPTURE: capture finished, saved to %s\n", output_path);
			fflush(stderr);
		}
		return;
	}

	if (attempted) {
		return;
	}
	attempted = true;

	MTLCaptureManager* manager = [MTLCaptureManager sharedCaptureManager];
	if (![manager supportsDestination:MTLCaptureDestinationGPUTraceDocument]) {
		fprintf(stderr, "T4P_GPU_CAPTURE: capture-to-file not supported - is MTL_CAPTURE_ENABLED=1 set in the environment?\n");
		fflush(stderr);
		return;
	}

	id<MTLDevice> device = MTLCreateSystemDefaultDevice();
	if (!device) {
		fprintf(stderr, "T4P_GPU_CAPTURE: no default Metal device found\n");
		fflush(stderr);
		return;
	}

	MTLCaptureDescriptor* descriptor = [[MTLCaptureDescriptor alloc] init];
	descriptor.captureObject = device;
	descriptor.destination = MTLCaptureDestinationGPUTraceDocument;
	descriptor.outputURL = [NSURL fileURLWithPath:[NSString stringWithUTF8String:output_path]];

	NSError* error = nil;
	if (![manager startCaptureWithDescriptor:descriptor error:&error]) {
		fprintf(stderr, "T4P_GPU_CAPTURE: failed to start capture: %s\n", error ? error.localizedDescription.UTF8String : "unknown error");
		fflush(stderr);
		return;
	}

	frames_remaining = frame_count;
	active = true;
	fprintf(stderr, "T4P_GPU_CAPTURE: capture started, will save %d frame(s) to %s\n", frame_count, output_path);
	fflush(stderr);
}

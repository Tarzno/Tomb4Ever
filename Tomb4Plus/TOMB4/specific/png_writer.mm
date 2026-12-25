// A PNG written with macOS's own ImageIO: the player's screenshot (log 1286). No library is added for it.
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <ImageIO/ImageIO.h>
#include <cstdint>
#include <cstring>
#include <vector>
#include "png_writer.h"

// `data`: rows of BGRA as the back buffer has them, `pitch` bytes apart; `yflip`: the first row is the bottom one.
// The alpha is not what the player saw (the window ignores it, and some levels leave it near 0, log 675): the
// picture is written opaque. The file is written beside its place and renamed, so a half-written picture never
// carries the name.
bool T4PWritePng(const char* path, uint32_t width, uint32_t height, uint32_t pitch, const void* data, bool yflip) {
	if (!path || !data || !width || !height)
		return false;
	@autoreleasepool {
		std::vector<uint8_t> pixels((size_t)width * height * 4);
		const uint8_t* src = (const uint8_t*)data;
		for (uint32_t y = 0; y < height; y++) {
			const uint32_t row = yflip ? (height - 1 - y) : y;
			memcpy(&pixels[(size_t)y * width * 4], src + (size_t)row * pitch, (size_t)width * 4);
		}
		CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
		CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, pixels.data(), pixels.size(), nullptr);
		CGImageRef image = CGImageCreate(width, height, 8, 32, (size_t)width * 4, space,
		                                 (CGBitmapInfo)kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little,
		                                 provider, nullptr, false, kCGRenderingIntentDefault);
		bool written = false;
		NSString* final_path = [NSString stringWithUTF8String:path];
		NSString* temporary = [final_path stringByAppendingString:@".tmp"];
		if (image && final_path) {
			CGImageDestinationRef destination = CGImageDestinationCreateWithURL(
				(__bridge CFURLRef)[NSURL fileURLWithPath:temporary], CFSTR("public.png"), 1, nullptr);
			if (destination) {
				CGImageDestinationAddImage(destination, image, nullptr);
				written = CGImageDestinationFinalize(destination);
				CFRelease(destination);
			}
			if (written) {
				written = rename(temporary.fileSystemRepresentation, final_path.fileSystemRepresentation) == 0;
			}
			if (!written) {
				[[NSFileManager defaultManager] removeItemAtPath:temporary error:nil];
			}
		}
		if (image) CGImageRelease(image);
		if (provider) CGDataProviderRelease(provider);
		if (space) CGColorSpaceRelease(space);
		return written;
	}
}

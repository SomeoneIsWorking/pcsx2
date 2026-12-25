// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#include "TestWindow.h"

#include <Cocoa/Cocoa.h>

#include <atomic>
#include <dlfcn.h>

static NSWindow* s_window;
static NSView* s_view; // of its own, in no window
static WindowInfo s_info;
static std::atomic_bool s_seen;
static CGWindowID s_number;

bool TestWindow::Open()
{
	[NSApplication sharedApplication];
	[NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
	[NSApp finishLaunching];
	s_window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 960, 672)
	                                       styleMask:NSWindowStyleMaskTitled
	                                         backing:NSBackingStoreBuffered
	                                           defer:NO];
	if (!s_window)
		return false;
	[s_window setReleasedWhenClosed:NO];
	[s_window setRestorable:NO];
	[s_window setTitle:@"AVPE, a test of a few minutes"];
	[s_window center];
	[s_window orderFrontRegardless];

	NSView* const view = [s_window contentView];
	s_number = static_cast<CGWindowID>([s_window windowNumber]);
	const NSSize size = [view convertSizeToBacking:[view bounds].size];
	s_info.type = WindowInfo::Type::MacOS;
	s_info.window_handle = (__bridge void*)view;
	s_info.surface_width = static_cast<u32>(size.width);
	s_info.surface_height = static_cast<u32>(size.height);
	s_info.surface_scale = static_cast<float>([s_window backingScaleFactor]);
	return true;
}

void TestWindow::OpenUnseen(const u32 width, const u32 height)
{
	// As on the Macs of today, two pixels to a point where there are many.
	const u32 scale = height > 1000 ? 2 : 1;
	s_view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, width / scale, height / scale)];
	s_info.type = WindowInfo::Type::MacOS;
	s_info.window_handle = (__bridge void*)s_view;
	s_info.surface_width = width;
	s_info.surface_height = height;
	s_info.surface_scale = static_cast<float>(scale);
	s_seen = true;
}

std::optional<WindowInfo> TestWindow::Get()
{
	return s_window || s_view ? std::optional(s_info) : std::nullopt;
}

void TestWindow::Pump(const double seconds)
{
	if (!s_window)
	{
		CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, false);
		return;
	}
	@autoreleasepool
	{
		NSDate* const until = [NSDate dateWithTimeIntervalSinceNow:seconds];
		while (NSEvent* const event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:until inMode:NSDefaultRunLoopMode dequeue:YES])
			[NSApp sendEvent:event];
		s_seen = ([s_window occlusionState] & NSWindowOcclusionStateVisible) != 0;
	}
}

bool TestWindow::IsSeen()
{
	return s_seen;
}

std::optional<TestWindow::Picture> TestWindow::Look()
{
	// Newer SDKs leave it out in favour of one that asks for a permission, which a program's own window does not need.
	using Take = CGImageRef (*)(CGRect, CGWindowListOption, CGWindowID, CGWindowImageOption);
	static const Take take = reinterpret_cast<Take>(dlsym(RTLD_DEFAULT, "CGWindowListCreateImage"));
	const CGImageRef image = take ? take(CGRectNull, kCGWindowListOptionIncludingWindow, s_number,
	                                    kCGWindowImageBoundsIgnoreFraming | kCGWindowImageBestResolution) :
	                                nullptr;
	if (!image)
		return std::nullopt;
	std::optional<Picture> picture;
	const size_t height = CGImageGetHeight(image);
	if (CGImageGetWidth(image) == s_info.surface_width && height >= s_info.surface_height)
	{
		picture = Picture{s_info.surface_width, s_info.surface_height, std::vector<u32>(size_t{s_info.surface_width} * s_info.surface_height)};
		const CGColorSpaceRef colours = CGImageGetColorSpace(image);
		const CGContextRef context = CGBitmapContextCreate(picture->pixels.data(), picture->width, picture->height, 8, size_t{picture->width} * 4,
			colours, static_cast<uint32_t>(kCGImageAlphaPremultipliedFirst) | static_cast<uint32_t>(kCGBitmapByteOrder32Little));
		// Its origin is at the bottom, so what is too high is the title.
		CGContextDrawImage(context, CGRectMake(0, 0, picture->width, height), image);
		CGContextRelease(context);
	}
	CGImageRelease(image);
	return picture;
}

void TestWindow::Close()
{
	[s_window close];
	s_window = nil;
	s_view = nil;
}

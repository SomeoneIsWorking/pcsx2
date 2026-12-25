// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#include "TestWindow.h"

#include <Cocoa/Cocoa.h>

#include <atomic>

static NSWindow* s_window;
static WindowInfo s_info;
static std::atomic_bool s_seen;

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
	const NSSize size = [view convertSizeToBacking:[view bounds].size];
	s_info.type = WindowInfo::Type::MacOS;
	s_info.window_handle = (__bridge void*)view;
	s_info.surface_width = static_cast<u32>(size.width);
	s_info.surface_height = static_cast<u32>(size.height);
	s_info.surface_scale = static_cast<float>([s_window backingScaleFactor]);
	return true;
}

std::optional<WindowInfo> TestWindow::Get()
{
	return s_window ? std::optional(s_info) : std::nullopt;
}

void TestWindow::Pump(const double seconds)
{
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

void TestWindow::Close()
{
	[s_window close];
	s_window = nil;
}

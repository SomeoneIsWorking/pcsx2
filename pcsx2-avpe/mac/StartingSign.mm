#include "pcsx2-avpe/mac/StartingSign.h"

#include "pcsx2/Config.h"

#include "common/Path.h"

#include <Cocoa/Cocoa.h>
#include <CoreText/CoreText.h>

#include <cmath>

static NSTextField* s_sign;

// The overlay's own font, so that its sign takes the place of this one unseen.
static NSFont* SignFont(const CGFloat height)
{
	NSString* const file = [NSString stringWithUTF8String:Path::Combine(EmuFolders::Resources, "fonts/Roboto-Regular.ttf").c_str()];
	NSArray* const fonts = CFBridgingRelease(CTFontManagerCreateFontDescriptorsFromURL((__bridge CFURLRef)[NSURL fileURLWithPath:file]));
	NSFont* const font = [fonts count] > 0 ? [NSFont fontWithDescriptor:[fonts firstObject] size:height] : nil;
	if (!font)
		return [NSFont systemFontOfSize:height];
	// The overlay goes by the height of a line, a font here by that of its square.
	return [NSFont fontWithDescriptor:[font fontDescriptor] size:height * height / ([font ascender] - [font descender])];
}

void AVPE::StartingSign::Show(const WId window)
{
	Hide();
	NSView* const picture = (__bridge NSView*)reinterpret_cast<void*>(window);
	NSView* const all = [[picture window] contentView];
	if (!all)
		return;
	const CGFloat size = std::round(NSHeight([all bounds]) / 30.0);
	s_sign = [NSTextField labelWithString:@"Loading"];
	[s_sign setFont:SignFont(size)];
	[s_sign setTextColor:[NSColor colorWithSRGBRed:200 / 255.0 green:205 / 255.0 blue:210 / 255.0 alpha:1.0]];
	[s_sign sizeToFit];
	const NSSize extent = [s_sign frame].size;
	const CGFloat bottom = [all isFlipped] ? NSHeight([all bounds]) - extent.height - size : size;
	[s_sign setFrameOrigin:NSMakePoint(NSWidth([all bounds]) - extent.width - size, bottom)];
	[s_sign setAutoresizingMask:NSViewMinXMargin | ([all isFlipped] ? NSViewMinYMargin : NSViewMaxYMargin)];
	[all addSubview:s_sign positioned:NSWindowAbove relativeTo:nil];
}

void AVPE::StartingSign::Hide()
{
	[s_sign removeFromSuperview];
	s_sign = nil;
}

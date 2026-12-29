#include "pcsx2-avpe/mac/StartingSign.h"

#include "pcsx2/Config.h"

#include "common/Path.h"

#include <Cocoa/Cocoa.h>
#include <CoreText/CoreText.h>
#include <QuartzCore/QuartzCore.h>

#include <cmath>

static NSView* s_sign;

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

// The picture fills the view as the graphics fill the window with it.
static NSView* PictureView(const AVPE::StartScene::Picture& scene, const NSRect place)
{
	const size_t row = scene.width * sizeof(u32);
	const CGDataProviderRef bytes = CGDataProviderCreateWithCFData((__bridge CFDataRef)[NSData dataWithBytes:scene.pixels.data() length:row * scene.height]);
	const CGColorSpaceRef colours = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
	const CGImageRef image = CGImageCreate(scene.width, scene.height, 8, 32, row, colours,
		static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipLast), bytes, nullptr, true, kCGRenderingIntentDefault);
	NSView* const view = [[NSView alloc] initWithFrame:place];
	[view setLayer:[CALayer layer]];
	[view setWantsLayer:YES];
	[[view layer] setContents:(__bridge id)image];
	[[view layer] setContentsGravity:kCAGravityResizeAspectFill];
	[[view layer] setMasksToBounds:YES];
	[view setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
	CGImageRelease(image);
	CGColorSpaceRelease(colours);
	CGDataProviderRelease(bytes);
	return view;
}

void AVPE::StartingSign::Show(const WId window, const StartScene::Picture* const scene)
{
	Hide();
	NSView* const picture = (__bridge NSView*)reinterpret_cast<void*>(window);
	NSView* const all = [[picture window] contentView];
	if (!all)
		return;
	if (scene && !scene->IsEmpty())
	{
		s_sign = PictureView(*scene, [all bounds]);
		[all addSubview:s_sign positioned:NSWindowAbove relativeTo:nil];
		return;
	}
	const CGFloat size = std::round(NSHeight([all bounds]) / 30.0);
	NSTextField* const word = [NSTextField labelWithString:@"Loading"];
	[word setFont:SignFont(size)];
	[word setTextColor:[NSColor colorWithSRGBRed:200 / 255.0 green:205 / 255.0 blue:210 / 255.0 alpha:1.0]];
	[word sizeToFit];
	s_sign = word;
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

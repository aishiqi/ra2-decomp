// SPDX-License-Identifier: MIT
// The scene iOS requires every app to adopt: SDL2 makes windows without one, so the game's window is
// attached to the application scene once iOS connects it.

#include <TargetConditionals.h>
#include "media/sdl_ios_scene.h"

#if TARGET_OS_IOS

#import <QuartzCore/CADisplayLink.h>
#import <UIKit/UIKit.h>
#include <SDL.h>
#include <SDL_syswm.h>

static UIWindowScene * AppScene = nil;

@interface RA2SceneDelegate : UIResponder <UIWindowSceneDelegate>
@end

@implementation RA2SceneDelegate
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options
{
	if ([scene isKindOfClass:[UIWindowScene class]]) AppScene = (UIWindowScene *)scene;
}
@end

static int RefreshRate = 0;

// Asks for the display's full rate and notes the one iOS grants, which low power mode and heat lower.
@interface RA2RefreshWatcher : NSObject
@end

@implementation RA2RefreshWatcher
- (void)tick:(CADisplayLink *)link
{
	CFTimeInterval interval = link.targetTimestamp - link.timestamp;
	if (interval > 0) RefreshRate = (int)(1.0 / interval + 0.5);
}
@end

static void Watch_Refresh_Rate(void)
{
	static CADisplayLink * link = nil;
	if (link != nil) return;
	float fastest = (float)AppScene.screen.maximumFramesPerSecond;
	link = [CADisplayLink displayLinkWithTarget:[[RA2RefreshWatcher alloc] init] selector:@selector(tick:)];
	link.preferredFrameRateRange = CAFrameRateRangeMake(fastest < 80 ? fastest : 80, fastest, fastest);
	[link addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];
}

int RA2_iOS_Refresh_Rate(void)
{
	return RefreshRate;
}

void RA2_iOS_Attach_Window(SDL_Window * window)
{
	// The scene connects through the run loop, which SDL turns while the game starts.
	for (int i = 0; AppScene == nil && i < 300; i++) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if (AppScene == nil || window == NULL || !SDL_GetWindowWMInfo(window, &info)) return;
	UIWindow * ui = info.info.uikit.window;
	ui.windowScene = AppScene;
	ui.frame = AppScene.coordinateSpace.bounds;
	[ui makeKeyAndVisible];
	Watch_Refresh_Rate();
}

#else

void RA2_iOS_Attach_Window(SDL_Window *) {}
int RA2_iOS_Refresh_Rate(void) { return 0; }

#endif

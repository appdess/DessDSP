#import <Cocoa/Cocoa.h>
#include <string>
#include <iostream>
static void settle(double seconds) {
  const auto endTime = CFAbsoluteTimeGetCurrent() + seconds;
  while (CFAbsoluteTimeGetCurrent() < endTime)
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, .012, true);
}
// Render for window-specific capture without covering the musician’s desktop.
// Programmatic Cocoa events still go straight to this window.
static void placeQAWindow(NSWindow* window) {
  [window center];
  [window setLevel:CGWindowLevelForKey(kCGDesktopWindowLevelKey)-1];
  [window setCollectionBehavior:NSWindowCollectionBehaviorTransient | NSWindowCollectionBehaviorIgnoresCycle];
  [window orderBack:nil];
}
static void shot(NSWindow *win, NSString *name, double wait = 1.15) {
  settle(wait);
  NSString *path = [NSString stringWithFormat:@"%s/proof/%@.png", getenv("DESSAMP_TEST_REPORT"), name];
  NSTask *task = [NSTask new];
  task.launchPath = @"/usr/sbin/screencapture";
  task.arguments = @[ @"-x", @"-o", @"-l", [NSString stringWithFormat:@"%ld", (long)win.windowNumber], path ];
  [task launch];
  [task waitUntilExit];
  std::cerr << "shot " << name.UTF8String << " " << task.terminationStatus << " window=" << win.windowNumber
            << std::endl;
  if (task.terminationStatus != 0)
    throw std::runtime_error("screencapture failed");
}
static void event(NSWindow *win, NSEventType type, CGFloat x, CGFloat y, int clicks = 1) {
  const auto size = win.contentView.bounds.size;
  auto *e =
      [NSEvent mouseEventWithType:type
                         location:NSMakePoint(x * size.width / 1280, size.height - y * size.height / 800)
                    modifierFlags:0
                        timestamp:NSProcessInfo.processInfo.systemUptime
                     windowNumber:win.windowNumber
                          context:nil
                      eventNumber:0
                       clickCount:clicks
                         pressure:1];
  [win sendEvent:e];
}
static void pointClick(NSWindow *win, CGFloat x, CGFloat y, double duration = .13, int clicks = 1) {
  event(win, NSEventTypeLeftMouseDown, x, y, clicks);
  event(win, NSEventTypeLeftMouseUp, x, y, clicks);
  if (duration)
    settle(duration);
}
static void drag(NSWindow *win, CGFloat x, CGFloat y, CGFloat dy = -35) {
  event(win, NSEventTypeLeftMouseDown, x, y);
  for (int i = 1; i <= 5; i++)
    event(win, NSEventTypeLeftMouseDragged, x, y + i * dy / 5);
  event(win, NSEventTypeLeftMouseUp, x, y + dy);
  settle(.065);
}

// Test-only URL sink. Intercept opens solely in this isolated Cocoa test process.
// It records the request without launching Mail, Finder or a public browser.
#import <objc/runtime.h>
static std::string requestedURL;
static BOOL recordRequest(id, SEL, NSURL *url) {
  requestedURL = url.absoluteString.UTF8String;
  return YES;
}

static void testFeedback(NSWindow *win, NSString *picture, const char *format) {
  auto method = class_getInstanceMethod([NSWorkspace class], @selector(openURL:));
  if (!method)
    throw std::runtime_error("No workspace URL handler");
  struct Restore {
    Method method;
    IMP saved;
    ~Restore() { method_setImplementation(method, saved); }
  } restore{method, method_setImplementation(method, reinterpret_cast<IMP>(recordRequest))};
  auto show = [&]() {
    requestedURL.clear();
    pointClick(win, 1149, 30);
    if (!requestedURL.empty())
      throw std::runtime_error("Opening feedback must stay local");
  };
  show();
  shot(win, picture);
  pointClick(win, 854, 302); // cancel without a URL
  if (!requestedURL.empty())
    throw std::runtime_error("Close opened a URL");
  show();
  pointClick(win, 786, 429);
  NSURLComponents *parts =
      [NSURLComponents componentsWithString:[NSString stringWithUTF8String:requestedURL.c_str()]];
  if (![parts.scheme isEqual:@"mailto"] || ![parts.path isEqual:@"info@dessmetal.com"] ||
      parts.queryItems.count != 2)
    throw std::runtime_error("Wrong contact address");
  if (![parts.queryItems[0].name isEqual:@"subject"] ||
      ![parts.queryItems[0].value containsString:@"DessAmp Beta"] ||
      ![parts.queryItems[0].value containsString:[NSString stringWithUTF8String:format]] ||
      ![parts.queryItems[1].name isEqual:@"body"] || [parts.queryItems[1].value containsString:@"/Users/"])
    throw std::runtime_error("Wrong beta subject or body");
  show();
  pointClick(win, 640, 429);
  if (requestedURL != "https://github.com/appdess/DessDSP/issues")
    throw std::runtime_error("Wrong feedback link");
  show();
  pointClick(win, 831, 497);
  NSURL *folder = [NSURL URLWithString:[NSString stringWithUTF8String:requestedURL.c_str()]];
  if (!folder.fileURL || ![folder.lastPathComponent isEqual:@"THIRD_PARTY_LICENSES"] ||
      ![[NSFileManager defaultManager]
          fileExistsAtPath:[folder.path stringByAppendingPathComponent:@"THIRD_PARTY_NOTICES.md"]])
    throw std::runtime_error("Credits folder missing");
  std::cerr << format
            << " feedback passed. Email draft, public issues and local credits were captured offline."
            << std::endl;
}

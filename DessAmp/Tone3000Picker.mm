#import <AuthenticationServices/AuthenticationServices.h>
#import <TargetConditionals.h>
#if TARGET_OS_OSX
#import <AppKit/AppKit.h>
using EditorView = NSView;
#else
#import <UIKit/UIKit.h>
using EditorView = UIView;
#endif
#include "Tone3000Picker.h"
#include "Tone3000Snapshot.h"

#define DESS_STRING_INNER(value) #value
#define DESS_STRING(value) DESS_STRING_INNER(value)
#ifndef DESSAMP_TONE3000_CLIENT_ID
#define DESSAMP_TONE3000_CLIENT_ID t3k_pub_1szHnl-MjAqumUj9JtMHGKsBT9o2tyxk
#endif

namespace {
NSString* const site = @"https://www.tone3000.com";
NSString* const callback = @"dessamp-tone3000://callback";
NSString* const clientID = @DESS_STRING(DESSAMP_TONE3000_CLIENT_ID);
using Result = std::function<void(std::filesystem::path, std::string)>;
using DataHandler = void (^)(NSData*);
NSString* textField(id obj) { return [obj isKindOfClass:NSString.class] ? obj : @""; }
NSString* numberID(id obj) {
  NSString* s = [obj isKindOfClass:NSNumber.class] ? [obj stringValue] : textField(obj);
  return s.length && s.length <= 18 && [s rangeOfCharacterFromSet:
    [[NSCharacterSet characterSetWithCharactersInString:@"0123456789"] invertedSet]].location == NSNotFound ? s : nil;
}
NSString* query(NSDictionary<NSString*,NSString*>* values) {
  NSMutableArray* pairs = [NSMutableArray array];
  NSCharacterSet* safe = [NSCharacterSet characterSetWithCharactersInString:
    @"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~"];
  for (NSString* key in values)
    [pairs addObject:[NSString stringWithFormat:@"%@=%@", key,
      [values[key] stringByAddingPercentEncodingWithAllowedCharacters:safe]]];
  return [pairs componentsJoinedByString:@"&"];
}
bool apiOrigin(NSURL* url) {
  return [url.scheme.lowercaseString isEqual:@"https"] && [url.host.lowercaseString isEqual:@"www.tone3000.com"]
    && (!url.port || url.port.intValue == 443) && !url.user && !url.password;
}
}

// Each editor owns its browser, verifier, token and cancellable HTTP session.
@interface DessAmpTone3000Flow : NSObject <ASWebAuthenticationPresentationContextProviding, NSURLSessionDataDelegate> {
@public
  Result result;
  NSString* initialTone;
  std::filesystem::path library;
  __weak EditorView* view;
@private
  ASWebAuthenticationSession* browser;
  NSURLSession* http;
  NSMutableData* buffer;
  NSUInteger limit;
  DataHandler received;
  NSString *state, *verifier, *token, *toneID, *creator, *title, *license, *sourceURL;
#if TARGET_OS_OSX
  NSAlert* chooser;
#else
  UIAlertController* chooser;
#endif
}
- (void)start;
- (void)cancel;
@end

@implementation DessAmpTone3000Flow
- (ASPresentationAnchor)presentationAnchorForWebAuthenticationSession:(ASWebAuthenticationSession*)session {
  return view.window;
}
- (void)cancel {
  result = {};
  [browser cancel]; browser = nil;
  [http invalidateAndCancel]; http = nil;
  received = nil; buffer = nil; token = nil; verifier = nil;
#if TARGET_OS_OSX
  if (chooser.window.sheetParent) [chooser.window.sheetParent endSheet:chooser.window returnCode:NSModalResponseCancel];
#else
  [chooser dismissViewControllerAnimated:NO completion:nil];
#endif
  chooser = nil;
}
- (void)finish:(std::filesystem::path)path error:(NSString*)message {
  auto done = std::move(result);
  [self cancel];
  if (done) done(std::move(path), textField(message).UTF8String);
}
- (void)start {
  state = NSUUID.UUID.UUIDString;
  verifier = [[NSUUID.UUID.UUIDString stringByAppendingString:NSUUID.UUID.UUIDString]
    stringByReplacingOccurrencesOfString:@"-" withString:@""];
  NSData* raw = [verifier dataUsingEncoding:NSASCIIStringEncoding];
  auto hash = nam::sha256::Sha256Bytes(static_cast<const uint8_t*>(raw.bytes), raw.length);
  NSString* challenge = [[NSData dataWithBytes:hash.data() length:hash.size()] base64EncodedStringWithOptions:0];
  challenge = [[[challenge stringByReplacingOccurrencesOfString:@"/" withString:@"_"]
    stringByReplacingOccurrencesOfString:@"+" withString:@"-"] stringByReplacingOccurrencesOfString:@"=" withString:@""];
  NSMutableDictionary* options = [@{@"response_type":@"code", @"client_id":clientID, @"redirect_uri":callback,
    @"state":state, @"code_challenge":challenge, @"code_challenge_method":@"S256",
    @"prompt":initialTone ? @"load_tone" : @"select_tone", @"gears":@"amp_amp-cab", @"format":@"nam", @"menubar":@"true", @"preview":@"true"} mutableCopy];
  if (initialTone) options[@"tone_id"] = initialTone;
  NSString* params = query(options);
  NSURL* url = [NSURL URLWithString:[NSString stringWithFormat:@"%@/api/v1/oauth/authorize?%@",site,params]];
  __weak DessAmpTone3000Flow* weakSelf = self;
  browser = [[ASWebAuthenticationSession alloc] initWithURL:url callbackURLScheme:@"dessamp-tone3000"
    completionHandler:^(NSURL* redirect, NSError* error) {
      dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf handleCallback:redirect error:error]; });
    }];
  browser.presentationContextProvider = self;
  if (!view.window || ![browser start]) [self finish:{} error:@"Could not open the TONE3000 picker in this window."];
}
- (NSURLSessionConfiguration*)requestConfiguration {
  return NSURLSessionConfiguration.ephemeralSessionConfiguration;
}
- (void)handleCallback:(NSURL*)url error:(NSError*)error {
  if (!result) return;
  browser = nil;
  if (error) {
    [self finish:{} error:([error.domain isEqual:ASWebAuthenticationSessionErrorDomain] &&
      error.code == ASWebAuthenticationSessionErrorCodeCanceledLogin) ? nil : @"TONE3000 sign-in failed."];
    return;
  }
  NSURLComponents* parts = [NSURLComponents componentsWithURL:url resolvingAgainstBaseURL:NO];
  NSMutableDictionary* fields = [NSMutableDictionary dictionary];
  for (NSURLQueryItem* item in parts.queryItems) {
    if (fields[item.name]) { [self finish:{} error:@"Duplicate field in the TONE3000 callback."]; return; }
    fields[item.name] = item.value ?: @"";
  }
  parts.query = nil;
  if (![parts.string isEqual:callback] || ![fields[@"state"] isEqual:state]) {
    [self finish:{} error:@"The TONE3000 reply did not match this picker."]; return;
  }
  state = nil;
  if ([fields[@"canceled"] isEqual:@"true"] || [fields[@"error"] isEqual:@"access_denied"]) {
    [self finish:{} error:nil]; return;
  }
  toneID = numberID(fields[@"tone_id"]);
  if (!toneID || ![fields[@"code"] length] || fields[@"error"]) {
    [self finish:{} error:@"TONE3000 did not return a selected tone."]; return;
  }
  NSURLSessionConfiguration* config = [self requestConfiguration];
  config.timeoutIntervalForResource = 120;
  http = [NSURLSession sessionWithConfiguration:config delegate:self delegateQueue:NSOperationQueue.mainQueue];
  NSMutableURLRequest* post = [self apiRequest:@"/api/v1/oauth/token"];
  post.HTTPMethod = @"POST";
  [post setValue:@"application/x-www-form-urlencoded" forHTTPHeaderField:@"Content-Type"];
  post.HTTPBody = [query(@{@"client_id":clientID, @"grant_type":@"authorization_code", @"code":fields[@"code"],
    @"redirect_uri":callback, @"code_verifier":verifier}) dataUsingEncoding:NSUTF8StringEncoding];
  verifier = nil;
  [self json:post then:^(NSDictionary* session) {
    self->token = textField(session[@"access_token"]);
    if (!self->token.length) { [self finish:{} error:@"TONE3000 sign-in expired. Open the picker again."]; return; }
    [self loadTone];
  }];
}
- (NSMutableURLRequest*)apiRequest:(NSString*)path {
  NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:[site stringByAppendingString:path]]];
  if (token) [req setValue:[@"Bearer " stringByAppendingString:token] forHTTPHeaderField:@"Authorization"];
  return req;
}
- (void)read:(NSURLRequest*)request limit:(NSUInteger)maximum then:(DataHandler)block {
  limit = maximum; buffer = [NSMutableData data]; received = [block copy];
  [[http dataTaskWithRequest:request] resume];
}
- (void)json:(NSURLRequest*)request then:(void (^)(NSDictionary*))next {
  [self read:request limit:2*1024*1024 then:^(NSData* bytes) {
    id item = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil];
    if ([item isKindOfClass:NSDictionary.class]) next(item);
    else [self finish:{} error:@"TONE3000 returned unreadable metadata."];
  }];
}
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task willPerformHTTPRedirection:(NSHTTPURLResponse*)response
  newRequest:(NSURLRequest*)request completionHandler:(void (^)(NSURLRequest*))follow {
  if (![request.URL.scheme.lowercaseString isEqual:@"https"] || ![task.originalRequest.HTTPMethod isEqual:@"GET"]) {
    follow(nil); return;
  }
  NSMutableURLRequest* next = [request mutableCopy];
  if (!apiOrigin(next.URL)) [next setValue:nil forHTTPHeaderField:@"Authorization"];
  follow(next);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveResponse:(NSURLResponse*)response
  completionHandler:(void (^)(NSURLSessionResponseDisposition))reply {
  NSInteger code = [(NSHTTPURLResponse*)response statusCode];
  if (code < 200 || code >= 300 || response.expectedContentLength > (int64_t)limit) {
    reply(NSURLSessionResponseCancel);
    [self finish:{} error:[NSString stringWithFormat:@"TONE3000 request failed (HTTP %ld) or exceeded the size limit.",(long)code]];
  } else reply(NSURLSessionResponseAllow);
}
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)data {
  if (data.length > limit - buffer.length) { [self finish:{} error:@"TONE3000 download exceeded the size limit."]; return; }
  [buffer appendData:data];
}
- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error {
  if (!result) return;
  if (error) { [self finish:{} error:error.localizedDescription]; return; }
  auto next = received; auto bytes = buffer;
  received = nil; buffer = nil;
  if (next) next(bytes);
}
- (void)loadTone {
  [self json:[self apiRequest:[@"/api/v1/tones/" stringByAppendingString:toneID]] then:^(NSDictionary* tone) {
    if (![numberID(tone[@"id"]) isEqual:self->toneID] || ![tone[@"format"] isEqual:@"nam"]) {
      [self finish:{} error:@"The selected tone is unavailable as a NAM capture."]; return;
    }
    self->title = textField(tone[@"title"]); self->license = textField(tone[@"license"]);
    NSDictionary* user = [tone[@"user"] isKindOfClass:NSDictionary.class] ? tone[@"user"] : nil;
    self->creator = textField(user[@"display_name"]);
    if (!self->creator.length) self->creator = textField(user[@"username"]);
    NSURLComponents* url = [NSURLComponents componentsWithString:textField(tone[@"url"])];
    url.query = nil; url.fragment = nil; // Private share tokens must not enter saved rigs.
    self->sourceURL = apiOrigin(url.URL) ? url.string : site;
    [self loadPage:1];
  }];
}
- (void)loadPage:(NSInteger)page {
  NSString* path = [NSString stringWithFormat:@"/api/v1/models?tone_id=%@&page=%ld&page_size=12",toneID,(long)page];
  [self json:[self apiRequest:path] then:^(NSDictionary* response) {
    NSMutableArray* models = [NSMutableArray array];
    id rows = response[@"data"];
    if ([rows isKindOfClass:NSArray.class]) for (id model in rows) {
      if ([model isKindOfClass:NSDictionary.class] && numberID(model[@"id"]) && [numberID(model[@"tone_id"]) isEqual:self->toneID]
          && apiOrigin([NSURL URLWithString:textField(model[@"model_url"])])) [models addObject:model];
    }
    const BOOL more = numberID(response[@"total_pages"]).integerValue > page;
    if (!models.count && !more) { [self finish:{} error:@"No compatible captures on this page."]; return; }
    NSMutableArray* names = [NSMutableArray array];
    for (NSDictionary* model in models)
      [names addObject:textField(model[@"name"]).length ? model[@"name"] : numberID(model[@"id"])];
    if (more) [names addObject:@"Next page"];
    if (page > 1) [names addObject:@"Previous page"];
    [self choose:names action:^(NSInteger index) {
      if (index < 0) { [self finish:{} error:nil]; return; }
      if ((NSUInteger)index < models.count) [self download:models[index]];
      else [self loadPage:(more && (NSUInteger)index == models.count) ? page+1 : page-1];
    }];
  }];
}
- (void)choose:(NSArray<NSString*>*)names action:(void (^)(NSInteger))select {
  if (!view.window) { [self finish:{} error:nil]; return; }
  NSString* credit = [NSString stringWithFormat:@"%@ · %@\n%@", creator, license, sourceURL];
#if TARGET_OS_OSX
  NSAlert* alert = [[NSAlert alloc] init]; chooser = alert;
  alert.messageText = title; alert.informativeText = credit;
  NSPopUpButton* menu = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0,0,320,28) pullsDown:NO];
  for (NSString* name in names) [menu.menu addItemWithTitle:name action:nil keyEquivalent:@""];
  [menu selectItemAtIndex:0]; alert.accessoryView = menu;
  [alert addButtonWithTitle:@"Select"]; [alert addButtonWithTitle:@"Cancel"];
  [alert beginSheetModalForWindow:view.window completionHandler:^(NSModalResponse response) {
    self->chooser = nil;
    if (self->result) select(response == NSAlertFirstButtonReturn ? menu.indexOfSelectedItem : -1);
  }];
#else
  UIViewController* presenter = nil;
  for (UIResponder* r = view; r; r = r.nextResponder)
    if ([r isKindOfClass:UIViewController.class]) { presenter = (UIViewController*)r; break; }
  while (presenter.presentedViewController) presenter = presenter.presentedViewController;
  if (!presenter) { [self finish:{} error:@"Could not open the capture list in this host."]; return; }
  chooser = [UIAlertController alertControllerWithTitle:title message:credit preferredStyle:UIAlertControllerStyleAlert];
  [names enumerateObjectsUsingBlock:^(NSString* name, NSUInteger i, BOOL*) {
    [self->chooser addAction:[UIAlertAction actionWithTitle:name style:UIAlertActionStyleDefault handler:^(UIAlertAction*) {
      self->chooser = nil; if (self->result) select(i);
    }]];
  }];
  [chooser addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:^(UIAlertAction*) {
    self->chooser = nil; if (self->result) select(-1);
  }]];
  [presenter presentViewController:chooser animated:YES completion:nil];
#endif
}
- (void)download:(NSDictionary*)model {
  NSURL* url = [NSURL URLWithString:model[@"model_url"]];
  NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:url];
  [req setValue:[@"Bearer " stringByAppendingString:token] forHTTPHeaderField:@"Authorization"];
  NSString* modelID = numberID(model[@"id"]); NSString* name = textField(model[@"name"]);
  NSString* display = name.length ? name : title;
  while ([display lengthOfBytesUsingEncoding:NSUTF8StringEncoding] > 256)
    display = [display substringToIndex:[display rangeOfComposedCharacterSequenceAtIndex:display.length-1].location];
  std::string label = display.UTF8String;
  std::string identity = std::string("tone3000-") + toneID.UTF8String + "-" + modelID.UTF8String;
  nlohmann::json credit = {{"tone_id",toneID.UTF8String},{"model_id",modelID.UTF8String},{"title",title.UTF8String},
    {"creator",creator.UTF8String},{"license",license.UTF8String},{"url",sourceURL.UTF8String}};
  auto destination = library;
  [self read:req limit:nam::player::kMaxDessArtifactBytes then:^(NSData* data) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
      std::filesystem::path local;
      NSString* message = nil;
      try {
        if (!data.length) throw std::invalid_argument("TONE3000 returned an empty capture.");
        const auto* start = static_cast<const uint8_t*>(data.bytes);
        local = dessamp::StoreTone3000Snapshot(destination,{start,start + data.length},identity,label,credit);
      } catch (const std::exception& e) { message = [NSString stringWithUTF8String:e.what()]; }
      dispatch_async(dispatch_get_main_queue(), ^{ [self finish:local error:message]; });
    });
  }];
}
@end

std::function<void()> dessamp::OpenTone3000Picker(void* editorView, const std::filesystem::path& library, const std::string& toneID, Result done)
{
  DessAmpTone3000Flow* flow = [[DessAmpTone3000Flow alloc] init];
  flow->view = (__bridge EditorView*)editorView; flow->library = library; flow->result = std::move(done);
  if (!toneID.empty()) flow->initialTone = [NSString stringWithUTF8String:toneID.c_str()];
  [flow start];
  return [flow]{ [flow cancel]; };
}

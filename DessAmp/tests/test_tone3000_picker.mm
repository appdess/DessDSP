// Exercise the native callback, HTTP pagination, model choice and offline package with no account.
#include "../Tone3000Picker.mm"
#include "../Tone3000Library.h"
#include <cassert>
#include <iostream>

static NSString* fixture;
static int requestedPage;
static bool corrupt;

@interface DessAmpToneFixtureProtocol : NSURLProtocol
@end
@implementation DessAmpToneFixtureProtocol
+ (BOOL)canInitWithRequest:(NSURLRequest*)request { return YES; }
+ (NSURLRequest*)canonicalRequestForRequest:(NSURLRequest*)request { return request; }
- (void)stopLoading {}
- (void)startLoading {
  auto req = self.request;
  NSString* path = req.URL.path;
  assert(apiOrigin(req.URL));
  NSDictionary* json = nil;
  NSData* data = nil;
  if ([path hasSuffix:@"/oauth/token"]) {
    assert([req.HTTPMethod isEqual:@"POST"]);
    json = @{@"access_token":@"fixture-token"};
  } else {
    assert([[req valueForHTTPHeaderField:@"Authorization"] isEqual:@"Bearer fixture-token"]);
    if ([path hasSuffix:@"/tones/17"])
      json = @{@"id":@17,@"format":@"nam",@"title":@"Test Tone",@"license":@"cc-by",
        @"user":@{@"username":@"Fixture Creator"},@"url":@"https://www.tone3000.com/tones/test-17?token=private"};
    else if ([path hasSuffix:@"/models"]) {
      requestedPage++;
      assert(([req.URL.query containsString:[NSString stringWithFormat:@"page=%d&",requestedPage]]));
      NSString* modelID = requestedPage == 1 ? @"30" : @"31";
      json = @{@"total_pages":@2, @"data":@[@{@"id":modelID,@"tone_id":@17,@"name":modelID,
        @"model_url":[NSString stringWithFormat:@"%@/download/%@",site,modelID]}]};
    } else {
      assert([path isEqual:@"/download/31"]);
      data = corrupt ? [@"invalid NAM" dataUsingEncoding:NSUTF8StringEncoding] : [NSData dataWithContentsOfFile:fixture];
    }
  }
  if (json) data = [NSJSONSerialization dataWithJSONObject:json options:0 error:nil];
  assert(data.length);
  [self.client URLProtocol:self didReceiveResponse:[[NSHTTPURLResponse alloc] initWithURL:req.URL
    statusCode:200 HTTPVersion:@"HTTP/1.1" headerFields:@{}] cacheStoragePolicy:NSURLCacheStorageNotAllowed];
  [self.client URLProtocol:self didLoadData:data];
  [self.client URLProtocolDidFinishLoading:self];
}
@end

@interface DessAmpToneFixtureFlow : DessAmpTone3000Flow
@end
@implementation DessAmpToneFixtureFlow
- (NSURLSessionConfiguration*)requestConfiguration {
  auto config = [super requestConfiguration]; config.protocolClasses = @[DessAmpToneFixtureProtocol.class]; return config;
}
- (void)choose:(NSArray<NSString*>*)names action:(void (^)(NSInteger))select {
  assert([names.firstObject isEqual:requestedPage == 1 ? @"30" : @"31"]);
  if (requestedPage == 1) assert([names.lastObject isEqual:@"Next page"]);
  select(requestedPage == 1 ? 1 : 0);
}
@end

int main(int argc, char** argv) {
  @autoreleasepool {
    assert(argc == 3);
    fixture = [NSString stringWithUTF8String:argv[1]];
    const std::filesystem::path root(argv[2]);
    for (NSString* mode in @[@"cancel",@"mismatch",@"corrupt",@"success"]) {
      auto flow = [[DessAmpToneFixtureFlow alloc] init];
      requestedPage = 0;
      corrupt = [mode isEqual:@"corrupt"];
      flow->library = root;
      [flow setValue:@"expected" forKey:@"state"];
      [flow setValue:@"fixture-verifier" forKey:@"verifier"];
      bool done = false;
      flow->result = [&](std::filesystem::path path, std::string error) {
        if ([mode isEqual:@"success"]) {
          assert(error.empty() && std::filesystem::is_regular_file(path));
          const auto entry = dessamp::ReadTone3000Entry(path);
          assert(entry.title == "Test Tone" && entry.capture == "31" && entry.creator == "Fixture Creator");
          assert(entry.toneID == "17" && !dessamp::ListTone3000Entries(root).empty());
          auto imported = nam::player::ImportDessPackage(path, root);
          assert(imported.manifest.artifact_id == "tone3000-17-31" && imported.manifest.name == "31");
          auto bytes = nam::player::ReadDessPackageBytes(path);
          auto offsets = nam::player::detail::SplitAndVerifyDessPackage(bytes);
          auto metadata = nlohmann::json::parse(bytes.data() + offsets.manifest_offset,
            bytes.data() + offsets.manifest_offset + offsets.manifest_size);
          assert(metadata.at("tone3000").at("creator") == "Fixture Creator");
          assert(metadata.at("tone3000").at("url") == "https://www.tone3000.com/tones/test-17");
          std::cout << path.string() << '\n';
        } else {
          assert(path.empty());
          assert(error.empty() == [mode isEqual:@"cancel"]);
          if (!corrupt) assert(requestedPage == 0);
        }
        done = true;
      };
      NSString* params = @"state=expected&code=test&tone_id=17";
      if ([mode isEqual:@"cancel"]) params = @"state=expected&canceled=true";
      if ([mode isEqual:@"mismatch"]) params = @"state=other&code=test&tone_id=17";
      [flow handleCallback:[NSURL URLWithString:[NSString stringWithFormat:@"%@?%@",callback,params]] error:nil];
      NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:20];
      while (!done && deadline.timeIntervalSinceNow > 0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
      assert(done);
    }
  }
}

#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#import <CommonCrypto/CommonDigest.h>

static NSString *JSONString(id value){NSData *d=[NSJSONSerialization dataWithJSONObject:value options:NSJSONWritingFragmentsAllowed error:nil];return d?[[NSString alloc]initWithData:d encoding:NSUTF8StringEncoding]:@"null";}
static BOOL BiliURL(NSURL *url){return [url.scheme isEqualToString:@"https"]&&[@[@"www.bilibili.com",@"search.bilibili.com",@"space.bilibili.com",@"t.bilibili.com",@"passport.bilibili.com",@"account.bilibili.com",@"live.bilibili.com",@"message.bilibili.com",@"manga.bilibili.com"] containsObject:url.host.lowercaseString];}

@interface BiliApp : NSObject<NSApplicationDelegate,NSWindowDelegate,WKNavigationDelegate,WKUIDelegate,NSURLSessionTaskDelegate,WKScriptMessageHandler,WKURLSchemeHandler>
@property(nonatomic,strong) NSWindow *window;
@property(nonatomic,strong) WKWebView *web;
@property(nonatomic,strong) NSMutableArray<NSWindow *> *popups;
@property(nonatomic,strong) NSMutableDictionary *state;
@property(nonatomic,strong) NSURL *resources;
@property(nonatomic,strong) NSURL *dataDirectory;
@property(nonatomic,copy) NSString *renderer;
@property(nonatomic) BOOL selfTest;
@property(nonatomic) BOOL headerBrandShown;
@property(nonatomic) NSUInteger navigationVisible;
@property(nonatomic) BOOL categoryVisible;
@property(nonatomic,copy) NSString *headerRoute;
@property(nonatomic,copy) NSString *pendingEvent;
@property(nonatomic) NSInteger clipboardChange;
@property(nonatomic,strong) NSURLSession *cacheSession;
@property(nonatomic,copy) NSString *cachedLoadingURL;
@property(nonatomic,strong) NSDictionary *webManifest;
@property(nonatomic,strong) NSMutableSet *schemeTasks;
@property(nonatomic,strong) NSMutableDictionary *update;
@end

@implementation BiliApp
- (NSDictionary *)readJSON:(NSURL *)url {NSData *d=[NSData dataWithContentsOfURL:url];id j=d?[NSJSONSerialization JSONObjectWithData:d options:NSJSONReadingMutableContainers error:nil]:nil;return [j isKindOfClass:NSDictionary.class]?j:@{};}
// New pages read their settings from the injected script, so it follows every saved change
// (otherwise each page started from the launch-time snapshot: onboarding came back, the theme reverted).
- (WKUserScript *)userScript {
 NSMutableDictionary *media=NSMutableDictionary.dictionary;if(self.selfTest)for(NSString *name in @[@"avc-aac.mp4",@"avc-mse.mp4"]){NSData *bytes=[NSData dataWithContentsOfURL:[self.resources URLByAppendingPathComponent:[@"assets/media-probe/" stringByAppendingString:name]]];if(bytes)media[name]=[bytes base64EncodedStringWithOptions:0];}
 NSDictionary *payload=@{@"appInfo":[self readJSON:[self.resources URLByAppendingPathComponent:@"assets/app-info.json"]],@"config":self.state[@"config"],@"gm":self.state[@"gm"],@"runtime":@{@"platform":@"macos",@"testing":@(self.selfTest),@"running":@NO,@"mediaFixtures":media}};
 NSString *bridge=[NSString stringWithFormat:@"(()=>{if(window.top!==window)return;window.__BILI_NATIVE__=%@;window.chrome=window.chrome||{};window.chrome.webview={postMessage:m=>window.webkit.messageHandlers.native.postMessage(m)};})();\n",JSONString(payload)];
 return [[WKUserScript alloc]initWithSource:[bridge stringByAppendingString:self.renderer] injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES];
}
- (void)refreshScript {WKUserContentController *c=self.web.configuration.userContentController;if(!c||!self.renderer)return;[c removeAllUserScripts];[c addUserScript:[self userScript]];}
- (void)save {[self refreshScript];if(self.selfTest)return;[JSONString(self.state) writeToURL:[self.dataDirectory URLByAppendingPathComponent:@"state.json"] atomically:YES encoding:NSUTF8StringEncoding error:nil];}
- (void)runJS:(NSString *)s {[self.web evaluateJavaScript:s completionHandler:nil];}
- (void)send:(NSString *)method value:(id)value {[self runJS:[NSString stringWithFormat:@"window.BiliSpace?.%@(%@)",method,JSONString(value)]];}
- (NSMutableDictionary *)currentProfile {for(NSMutableDictionary *p in self.state[@"profiles"])if([p[@"id"] isEqual:self.state[@"activeID"]])return p;return nil;}
- (void)navigationState {[self runJS:[NSString stringWithFormat:@"window.__bsAcceptNavigationState?.(%@)",JSONString(@{@"back":@(self.web.canGoBack),@"forward":@(self.web.canGoForward),@"visible":@(self.navigationVisible),@"categoryVisible":@(self.categoryVisible),@"route":self.headerRoute?:@""})]];}
- (void)accountState:(NSString *)event message:(NSString *)message {NSMutableArray *items=NSMutableArray.array;for(NSDictionary *p in self.state[@"profiles"])if([p[@"mid"] length])[items addObject:@{@"mid":p[@"mid"],@"uname":p[@"uname"]?:@"B站账号",@"face":p[@"face"]?:@""}];[self send:@"acceptAccountState" value:@{@"items":items,@"active":[self currentProfile][@"mid"]?:@"",@"busy":@NO,@"event":event?:@"",@"message":message?:@""}];}
- (void)appearance {NSString *theme=self.state[@"config"][@"theme"];self.window.appearance=[theme isEqualToString:@"dark"]?[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]:[theme isEqualToString:@"light"]?[NSAppearance appearanceNamed:NSAppearanceNameAqua]:nil;}
- (void)openProfile:(NSString *)identifier event:(NSString *)event {
 if(!identifier.length)identifier=NSUUID.UUID.UUIDString;
 NSMutableDictionary *profile=nil;for(NSMutableDictionary *p in self.state[@"profiles"])if([p[@"id"] isEqual:identifier])profile=p;
 if(!profile){profile=[@{@"id":identifier} mutableCopy];[self.state[@"profiles"] addObject:profile];}
 self.state[@"activeID"]=identifier;self.pendingEvent=event;[self save];
 WKWebViewConfiguration *configuration=[WKWebViewConfiguration new];configuration.mediaTypesRequiringUserActionForPlayback=WKAudiovisualMediaTypeNone;configuration.preferences.elementFullscreenEnabled=YES;configuration.applicationNameForUserAgent=@"Version/17.0 Safari/605.1.15 BiliSpace/0.99.1";
 configuration.websiteDataStore=self.selfTest?WKWebsiteDataStore.nonPersistentDataStore:[WKWebsiteDataStore dataStoreForIdentifier:[[NSUUID alloc]initWithUUIDString:identifier]];
 [configuration setURLSchemeHandler:self forURLScheme:@"bili-space"];
 [configuration.userContentController addScriptMessageHandler:self name:@"native"];
 [configuration.userContentController addUserScript:[self userScript]];
 [self.web.configuration.userContentController removeScriptMessageHandlerForName:@"native"];
 [self.web removeFromSuperview];self.web=[[WKWebView alloc]initWithFrame:self.window.contentView.bounds configuration:configuration];self.web.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;self.web.navigationDelegate=self;self.web.UIDelegate=self;self.web.underPageBackgroundColor=[NSColor colorWithWhite:.09 alpha:1];self.web.allowsBackForwardNavigationGestures=YES;
 self.web.customUserAgent=@"Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36 BiliSpace/0.99.1";[self.window.contentView addSubview:self.web];if(self.selfTest){NSString *fixture=[NSString stringWithContentsOfURL:[self.resources URLByAppendingPathComponent:@"assets/fixture.html"] encoding:NSUTF8StringEncoding error:nil];NSData *css=[NSData dataWithContentsOfURL:[self.resources URLByAppendingPathComponent:@"assets/cache-probe.css"]],*js=[NSData dataWithContentsOfURL:[self.resources URLByAppendingPathComponent:@"assets/cache-probe.js"]];NSString *tags=[NSString stringWithFormat:@"<link rel=\"stylesheet\" href=\"data:text/css;base64,%@\"><script src=\"data:application/javascript;base64,%@\"></script></head>",[css base64EncodedStringWithOptions:0],[js base64EncodedStringWithOptions:0]];fixture=[fixture stringByReplacingOccurrencesOfString:@"</head>" withString:tags];[self.web loadHTMLString:fixture baseURL:[NSURL URLWithString:@"https://www.bilibili.com/"]];}else [self.web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:@"https://www.bilibili.com/"]]];
}
- (void)applicationDidFinishLaunching:(NSNotification *)notification {
 self.selfTest=[NSProcessInfo.processInfo.arguments containsObject:@"--self-test"];self.resources=NSBundle.mainBundle.resourceURL;self.popups=NSMutableArray.array;self.schemeTasks=NSMutableSet.set;
 self.dataDirectory=[[[NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask] firstObject] URLByAppendingPathComponent:@"Bili-Space" isDirectory:YES];
 [NSFileManager.defaultManager createDirectoryAtURL:self.dataDirectory withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions:@0700} error:nil];
 self.state=[[self readJSON:[self.dataDirectory URLByAppendingPathComponent:@"state.json"]] mutableCopy];if(self.selfTest)self.state=NSMutableDictionary.dictionary;
 NSMutableDictionary *defaults=[[self readJSON:[self.resources URLByAppendingPathComponent:@"defaults.json"]] mutableCopy];[defaults addEntriesFromDictionary:self.state[@"config"]?:@{}];self.state[@"config"]=defaults;if(self.state[@"pendingAccountID"]){self.state[@"activeID"]=self.state[@"pendingAccountID"];[self.state removeObjectForKey:@"pendingAccountID"];}if(![self.state[@"gm"] isKindOfClass:NSDictionary.class])self.state[@"gm"]=NSMutableDictionary.dictionary;if(![self.state[@"profiles"] isKindOfClass:NSArray.class])self.state[@"profiles"]=NSMutableArray.array;
 self.webManifest=[self readJSON:[self.resources URLByAppendingPathComponent:@"assets/web-copy/manifest.json"]];
 self.renderer=[NSString stringWithContentsOfURL:[self.resources URLByAppendingPathComponent:@"renderer.js"] encoding:NSUTF8StringEncoding error:nil];
 self.window=[[NSWindow alloc]initWithContentRect:NSMakeRect(0,0,1440,940) styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable|NSWindowStyleMaskFullSizeContentView backing:NSBackingStoreBuffered defer:NO];
 self.window.title=@"Bili-Space";self.window.titleVisibility=NSWindowTitleHidden;self.window.titlebarAppearsTransparent=YES;self.window.minSize=NSMakeSize(520,420);self.window.delegate=self;[self.window center];[self appearance];
 NSMenu *menu=[NSMenu new],*appMenu=[NSMenu new];NSMenuItem *root=[NSMenuItem new];[menu addItem:root];root.submenu=appMenu;NSMenuItem *settings=[[NSMenuItem alloc]initWithTitle:@"设置…" action:@selector(showSettings:) keyEquivalent:@","];settings.target=self;[appMenu addItem:settings];[appMenu addItem:NSMenuItem.separatorItem];[appMenu addItemWithTitle:@"退出 Bili-Space" action:@selector(terminate:) keyEquivalent:@"q"];NSMenuItem *editRoot=[NSMenuItem new];editRoot.title=@"编辑";[menu addItem:editRoot];NSMenu *edit=[NSMenu new];editRoot.submenu=edit;[edit addItemWithTitle:@"撤销" action:@selector(undo:) keyEquivalent:@"z"];[edit addItemWithTitle:@"剪切" action:@selector(cut:) keyEquivalent:@"x"];[edit addItemWithTitle:@"复制" action:@selector(copy:) keyEquivalent:@"c"];[edit addItemWithTitle:@"粘贴" action:@selector(paste:) keyEquivalent:@"v"];[edit addItemWithTitle:@"全选" action:@selector(selectAll:) keyEquivalent:@"a"];NSApp.mainMenu=menu;
 [self openProfile:self.state[@"activeID"] event:nil];if(self.selfTest)[self.window orderFront:nil];if(!self.selfTest){[self.window makeKeyAndOrderFront:nil];[NSApp activateIgnoringOtherApps:YES];}
 if(self.selfTest)dispatch_after(dispatch_time(DISPATCH_TIME_NOW,25*NSEC_PER_SEC),dispatch_get_main_queue(),^{fprintf(stderr,"macOS renderer self-test timed out\n");exit(2);});
}
- (void)applicationDidBecomeActive:(NSNotification *)notification {
 if(self.selfTest||self.web.loading||![self.state[@"config"][@"clipboardAutoOpen"] boolValue])return;
 NSPasteboard *board=NSPasteboard.generalPasteboard;if(board.changeCount==self.clipboardChange)return;self.clipboardChange=board.changeCount;
 NSString *text=[board stringForType:NSPasteboardTypeString];if(!text.length||text.length>16384)return;
 NSRegularExpression *pattern=[NSRegularExpression regularExpressionWithPattern:@"BV[A-Za-z0-9]{10}|b23\\.tv/" options:NSRegularExpressionCaseInsensitive error:nil];
 if([pattern firstMatchInString:text options:0 range:NSMakeRange(0,text.length)])[self send:@"offerClipboardVideo" value:text];
}
- (void)showSettings:(id)sender {[self runJS:@"window.BiliSpace?.openSettings()"];}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {return YES;}
- (void)applicationWillTerminate:(NSNotification *)notification {[self save];}
- (void)userContentController:(WKUserContentController *)controller didReceiveScriptMessage:(WKScriptMessage *)message {
 if(message.webView!=self.web||!message.frameInfo.mainFrame||!([message.body isKindOfClass:NSDictionary.class]))return;
 NSURL *source=message.frameInfo.request.URL;if(!BiliURL(source)&&!(self.selfTest&&[source.scheme isEqualToString:@"bili-space"]))return;
 NSDictionary *m=message.body;NSString *type=m[@"type"],*action=m[@"action"];
 if(self.selfTest&&[type isEqualToString:@"media-probe-result"]){fprintf(stdout,"macOS media decode self-test: %s\n",[JSONString(m) UTF8String]);exit([m[@"ok"] boolValue]?0:1);}
 if([type isEqualToString:@"config"]&&[m[@"value"] isKindOfClass:NSDictionary.class]){[self.state[@"config"] addEntriesFromDictionary:m[@"value"]];[self save];[self appearance];}
 else if([type isEqualToString:@"community"]&&[action isEqualToString:@"load"]){[self runJS:[NSString stringWithFormat:@"window.BiliCommunity44?.acceptState(%@)",JSONString([self.state[@"community"] isKindOfClass:NSDictionary.class]?self.state[@"community"]:@{})]];}
 else if([type isEqualToString:@"community"]&&[action isEqualToString:@"save"]&&[m[@"state"] isKindOfClass:NSDictionary.class]){self.state[@"community"]=m[@"state"];[self save];}
 else if([type isEqualToString:@"navigation-state"]){if([action isEqualToString:@"visibility"])self.navigationVisible=[m[@"visible"] unsignedIntegerValue]&3;else if([action isEqualToString:@"category-visibility"])self.categoryVisible=[m[@"visible"] boolValue];else if([action isEqualToString:@"route"]&&[@[@"home",@"dynamic",@"history",@"video",@"other"] containsObject:m[@"route"]])self.headerRoute=m[@"route"];else [self navigationState];}
 else if([type isEqualToString:@"page-warm"]&&[m[@"urls"] isKindOfClass:NSArray.class]){for(id value in [m[@"urls"] subarrayWithRange:NSMakeRange(0,MIN((NSUInteger)8,[m[@"urls"] count]))]){NSURL *url=[value isKindOfClass:NSString.class]?[NSURL URLWithString:value]:nil;if(url&&!self.selfTest)[self storePage:url];}}
 else if([type isEqualToString:@"header-brand"]){if([action isEqualToString:@"read"])[self runJS:[NSString stringWithFormat:@"window.__bsAcceptBrandState?.(%@)",self.headerBrandShown?@"true":@"false"]];else if([action isEqualToString:@"write"]&&[m[@"shown"] isKindOfClass:NSNumber.class])self.headerBrandShown=[m[@"shown"] boolValue];}
 else if([type isEqualToString:@"gm-set"]&&[m[@"key"] isKindOfClass:NSString.class]){self.state[@"gm"][m[@"key"]]=m[@"value"]?:NSNull.null;[self save];}
 else if([type isEqualToString:@"navigate"]){NSURL *url=[NSURL URLWithString:m[@"url"]];if(BiliURL(url))[self.web loadRequest:[NSURLRequest requestWithURL:url]];}
 else if([type isEqualToString:@"open-external"]){NSURL *url=[NSURL URLWithString:m[@"url"]];if([url.scheme isEqualToString:@"https"])[NSWorkspace.sharedWorkspace openURL:url];}
 else if([type isEqualToString:@"copy-video-link"]){NSString *text=m[@"url"];[NSPasteboard.generalPasteboard clearContents];BOOL ok=[NSPasteboard.generalPasteboard setString:text?:@"" forType:NSPasteboardTypeString];[self send:@"videoLinkCopied" value:@{@"ok":@(ok),@"url":text?:@""}];}
 else if([type isEqualToString:@"save-text"])[self saveText:m];
 else if([type isEqualToString:@"window"]){if([action isEqualToString:@"back"])[self.web goBack];else if([action isEqualToString:@"forward"])[self.web goForward];else if([action isEqualToString:@"reload"])[self.web reload];else if([action isEqualToString:@"minimize"])[self.window miniaturize:nil];else if([action isEqualToString:@"maximize"])[self.window zoom:nil];else if([action isEqualToString:@"fullscreen"])[self.window toggleFullScreen:nil];else if([action isEqualToString:@"close"])[self.window close];else if([action isEqualToString:@"drag"]&&NSApp.currentEvent.type==NSEventTypeLeftMouseDown)[self.window performWindowDragWithEvent:NSApp.currentEvent];}
 else if([type isEqualToString:@"accounts"])[self accounts:m];
 else if([type isEqualToString:@"updates"])[self updates:action];
}
// 字幕之类的一小段文字：弹系统的保存窗口，默认放在「下载」
- (void)saveText:(NSDictionary *)m {
 NSString *identifier=[m[@"id"] isKindOfClass:NSString.class]?m[@"id"]:@"",*text=[m[@"text"] isKindOfClass:NSString.class]?m[@"text"]:nil,*name=[m[@"name"] isKindOfClass:NSString.class]?[m[@"name"] lastPathComponent]:@"";
 if(!text||!name.length){[self send:@"textSaved" value:@{@"id":identifier,@"ok":@NO}];return;}
 NSSavePanel *panel=NSSavePanel.savePanel;panel.nameFieldStringValue=name;panel.canCreateDirectories=YES;panel.directoryURL=[NSFileManager.defaultManager URLsForDirectory:NSDownloadsDirectory inDomains:NSUserDomainMask].firstObject;
 [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
  if(response!=NSModalResponseOK){[self send:@"textSaved" value:@{@"id":identifier,@"ok":@NO,@"cancelled":@YES}];return;}
  NSError *error=nil;BOOL ok=[[text dataUsingEncoding:NSUTF8StringEncoding] writeToURL:panel.URL options:NSDataWritingAtomic error:&error];
  [self send:@"textSaved" value:@{@"id":identifier,@"ok":@(ok),@"message":error.localizedDescription?:@""}];}];
}
// In-app updates: the latest GitHub release's macOS zip, checked against the digest GitHub records for it.
// A small shell script waits for the app to quit, swaps the .app bundle in place and opens the new one.
static BOOL NewerVersion(NSString *a,NSString *b){NSArray *x=[a componentsSeparatedByString:@"."],*y=[b componentsSeparatedByString:@"."];
 for(NSUInteger i=0;i<MAX(x.count,y.count);i++){NSInteger p=i<x.count?[x[i] integerValue]:0,q=i<y.count?[y[i] integerValue]:0;if(p!=q)return p>q;}return NO;}
- (NSString *)appVersion {return [self readJSON:[self.resources URLByAppendingPathComponent:@"assets/app-info.json"]][@"version"]?:@"0";}
- (void)updateStatus:(NSString *)message {NSMutableDictionary *u=self.update;BOOL available=[u[@"version"] length]&&NewerVersion(u[@"version"],[self appVersion]);
 [self send:@"acceptUpdateStatus" value:@{@"available":@(available),@"version":u[@"version"]?:@"",@"changelog":u[@"notes"]?:@"",@"busy":@([u[@"busy"] boolValue]),@"ready":@(available&&[u[@"file"] length]>0),@"message":message?:@""}];}
- (void)updates:(NSString *)action {
 if(!self.update)self.update=NSMutableDictionary.dictionary;NSMutableDictionary *u=self.update;
 if([u[@"busy"] boolValue]){[self updateStatus:@"正在处理更新…"];return;}
 if([action isEqualToString:@"install"]&&[u[@"file"] length]){[self installUpdate];return;}
 if([action isEqualToString:@"download"]&&[u[@"url"] length]){[self downloadUpdate];return;}
 if([action isEqualToString:@"ignore"]||[action isEqualToString:@"notice-shown"])return;
 u[@"busy"]=@YES;[self updateStatus:@"正在检查更新…"];
 NSMutableURLRequest *r=[NSMutableURLRequest requestWithURL:[NSURL URLWithString:@"https://api.github.com/repos/GuqiGG/Bili-Space/releases/latest"]];[r setValue:@"application/vnd.github+json" forHTTPHeaderField:@"Accept"];r.timeoutInterval=15;
 [[NSURLSession.sharedSession dataTaskWithRequest:r completionHandler:^(NSData *data,NSURLResponse *response,NSError *error){
  NSString *message=@"";id release=data?[NSJSONSerialization JSONObjectWithData:data options:0 error:nil]:nil;
  if(![release isKindOfClass:NSDictionary.class]||error)message=@"检查更新失败，请检查网络";
  else{NSString *version=[release[@"tag_name"] description];if([version hasPrefix:@"v"])version=[version substringFromIndex:1];NSDictionary *asset=nil;
   for(NSDictionary *a in release[@"assets"])if([a isKindOfClass:NSDictionary.class]&&[[a[@"name"] description] hasSuffix:@"-macos-universal.zip"])asset=a;
   if(!asset)message=[NSString stringWithFormat:@"最新版本 %@ 还没有 macOS 安装包",version];
   else{NSString *digest=[asset[@"digest"] isKindOfClass:NSString.class]?asset[@"digest"]:@"";if([digest hasPrefix:@"sha256:"])digest=[digest substringFromIndex:7];
    dispatch_async(dispatch_get_main_queue(),^{u[@"version"]=version;u[@"url"]=asset[@"browser_download_url"];u[@"digest"]=digest;u[@"notes"]=[release[@"body"] isKindOfClass:NSString.class]?release[@"body"]:@"";u[@"file"]=@"";});
    if(!NewerVersion(version,[self appVersion]))message=@"已是最新版本";}}
  dispatch_async(dispatch_get_main_queue(),^{u[@"busy"]=@NO;[self updateStatus:message];});
 }] resume];
}
- (void)downloadUpdate {NSMutableDictionary *u=self.update;u[@"busy"]=@YES;[self updateStatus:@"正在下载更新…"];
 [[NSURLSession.sharedSession downloadTaskWithURL:[NSURL URLWithString:u[@"url"]] completionHandler:^(NSURL *location,NSURLResponse *response,NSError *error){
  NSString *message=@"下载失败或校验不通过，请重试",*path=nil;NSData *data=location?[NSData dataWithContentsOfURL:location]:nil;
  if(data&&!error){unsigned char sum[CC_SHA256_DIGEST_LENGTH];CC_SHA256(data.bytes,(CC_LONG)data.length,sum);NSMutableString *hex=NSMutableString.string;for(int i=0;i<CC_SHA256_DIGEST_LENGTH;i++)[hex appendFormat:@"%02x",sum[i]];
   if([u[@"digest"] length]&&[hex isEqualToString:u[@"digest"]]){NSURL *dir=[NSFileManager.defaultManager.temporaryDirectory URLByAppendingPathComponent:@"bili-space-update"];[NSFileManager.defaultManager createDirectoryAtURL:dir withIntermediateDirectories:YES attributes:nil error:nil];
    NSURL *target=[dir URLByAppendingPathComponent:@"Bili-Space-macos-universal.zip"];if([data writeToURL:target atomically:YES]){path=target.path;message=@"";}}}
  dispatch_async(dispatch_get_main_queue(),^{u[@"busy"]=@NO;u[@"file"]=path?:@"";[self updateStatus:message];if(path)[self installUpdate];});
 }] resume];
}
- (void)installUpdate {NSString *app=NSBundle.mainBundle.bundlePath;
 if(![NSFileManager.defaultManager isWritableFileAtPath:app.stringByDeletingLastPathComponent]){[self updateStatus:@"没有权限替换当前的 App，请从 GitHub Release 手动更新"];return;}
 [self save];
 NSString *script=@"while kill -0 \"$1\" 2>/dev/null; do sleep 0.2; done; tmp=$(mktemp -d) && ditto -x -k \"$2\" \"$tmp\" && [ -d \"$tmp/Bili-Space.app\" ] && rm -rf \"$3\" && mv \"$tmp/Bili-Space.app\" \"$3\" && xattr -dr com.apple.quarantine \"$3\"; open \"$3\"";
 NSTask *task=[NSTask new];task.executableURL=[NSURL fileURLWithPath:@"/bin/sh"];task.arguments=@[@"-c",script,@"sh",[NSString stringWithFormat:@"%d",NSProcessInfo.processInfo.processIdentifier],self.update[@"file"],app];
 NSError *error=nil;if(![task launchAndReturnError:&error]){[self updateStatus:@"无法启动更新程序，请从 GitHub Release 手动更新"];return;}
 [NSApp terminate:nil];
}
- (void)accounts:(NSDictionary *)m {NSString *action=m[@"action"];
 if([action isEqualToString:@"list"]){NSString *event=self.pendingEvent;self.pendingEvent=nil;[self accountState:event message:nil];return;}
 if([action isEqualToString:@"remember"]){NSDictionary *p=m[@"profile"];NSMutableDictionary *savedProfile=[self currentProfile];[self.web.configuration.websiteDataStore.httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *cookies){BOOL verified=NO;for(NSHTTPCookie *c in cookies)if([c.name isEqualToString:@"DedeUserID"]&&[c.value isEqualToString:[p[@"mid"] description]]&&([c.domain isEqualToString:@".bilibili.com"]||[c.domain isEqualToString:@"bilibili.com"]))verified=YES;if(verified){NSMutableDictionary *profile=savedProfile;for(NSString *key in @[@"mid",@"uname",@"face"])if([p[key] isKindOfClass:NSString.class])profile[key]=p[key];[self save];NSString *previous=self.state[@"pendingAccountID"];if(previous){[self.state removeObjectForKey:@"pendingAccountID"];[self openProfile:previous event:@"added"];}else [self accountState:@"saved" message:nil];}}];return;}
 if([action isEqualToString:@"add"]){self.state[@"pendingAccountID"]=self.state[@"activeID"]?:@"";[self save];[self openProfile:nil event:@"login-add"];return;}if([action isEqualToString:@"cancel-add"]){NSString *previous=self.state[@"pendingAccountID"];[self.state removeObjectForKey:@"pendingAccountID"];if(previous.length)[self openProfile:previous event:@"add-restored"];return;}
 if([action isEqualToString:@"switch"]){for(NSDictionary *p in [self.state[@"profiles"] copy])if([p[@"mid"] isEqual:m[@"mid"]]){[self openProfile:p[@"id"] event:@"switched"];return;}[self accountState:@"error" message:@"账号不存在，请重新登录"];return;}
 if([action isEqualToString:@"logout"]){WKHTTPCookieStore *store=self.web.configuration.websiteDataStore.httpCookieStore;NSString *old=self.state[@"activeID"];[store getAllCookies:^(NSArray<NSHTTPCookie *> *cookies){dispatch_group_t group=dispatch_group_create();for(NSHTTPCookie *c in cookies){NSString *d=c.domain;if([d isEqualToString:@"bilibili.com"]||[d hasSuffix:@".bilibili.com"]){dispatch_group_enter(group);[store deleteCookie:c completionHandler:^{dispatch_group_leave(group);}];}}dispatch_group_notify(group,dispatch_get_main_queue(),^{NSMutableArray *list=self.state[@"profiles"];for(NSDictionary *p in [list copy])if([p[@"id"] isEqual:old])[list removeObject:p];[self openProfile:nil event:@"signed-out"];});}];}
}
- (void)webView:(WKWebView *)webView decidePolicyForNavigationAction:(WKNavigationAction *)navigationAction decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler {NSURL *url=navigationAction.request.URL;if(webView==self.web&&navigationAction.targetFrame.mainFrame&&navigationAction.navigationType!=WKNavigationTypeBackForward&&navigationAction.navigationType!=WKNavigationTypeReload&&![self.cachedLoadingURL isEqual:url.absoluteString]){// 页面脚本换成了 bili-space:// 的本地副本，WebKit 把它们当成不安全内容拦掉：首页出得来、但不会往下加载，看起来就是滚不动。先一律走网络，只在自检里验证缓存。
 NSString *html=self.selfTest?[self cachedHTML:url]:nil;if(html){decisionHandler(WKNavigationActionPolicyCancel);self.cachedLoadingURL=url.absoluteString;[self.web loadHTMLString:[self offlineHTML:html] baseURL:url];return;}}BOOL allowed=(navigationAction.targetFrame&&!navigationAction.targetFrame.mainFrame)||BiliURL(url)||([url.scheme isEqualToString:@"https"]&&[url.host isEqualToString:@"b23.tv"])||(self.selfTest&&[url.scheme isEqualToString:@"bili-space"])||[url.absoluteString isEqualToString:@"about:blank"]||webView!=self.web;if(allowed&&[@[@"https",@"about",@"bili-space"] containsObject:url.scheme])decisionHandler(WKNavigationActionPolicyAllow);else{decisionHandler(WKNavigationActionPolicyCancel);if([url.scheme isEqualToString:@"https"])[NSWorkspace.sharedWorkspace openURL:url];}}
- (BOOL)cacheable:(NSURL *)url {if(![url.scheme isEqual:@"https"])return NO;NSString *p=url.path;return ([url.host isEqual:@"www.bilibili.com"]&&[@[@"/",@"",@"/zh-Hans",@"/history",@"/account/history",@"/zh-Hans/history"] containsObject:p])||([url.host isEqual:@"t.bilibili.com"]&&[@[@"/",@"",@"/zh-Hans"] containsObject:p])||([url.host isEqual:@"message.bilibili.com"]&&[@[@"/",@""] containsObject:p])||([url.host isEqual:@"space.bilibili.com"]&&[self spaceIdentifier:p]);}
- (BOOL)spaceIdentifier:(NSString *)path {NSString *id=[path stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"/"]];if([id hasPrefix:@"zh-Hans/"])id=[id substringFromIndex:8];return id.length>0&&id.length<=20&&[id rangeOfCharacterFromSet:[NSCharacterSet decimalDigitCharacterSet].invertedSet].location==NSNotFound;}
- (NSURL *)pageCachePath:(NSURL *)url profile:(NSString *)profile {NSData *data=[url.absoluteString dataUsingEncoding:NSUTF8StringEncoding];unsigned char digest[CC_SHA256_DIGEST_LENGTH];CC_SHA256(data.bytes,(CC_LONG)data.length,digest);NSMutableString *name=NSMutableString.string;for(int i=0;i<CC_SHA256_DIGEST_LENGTH;i++)[name appendFormat:@"%02x",digest[i]];NSURL *folder=[[self.dataDirectory URLByAppendingPathComponent:@"web-pages"] URLByAppendingPathComponent:profile?:@"guest"];[NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions:@0700} error:nil];return [folder URLByAppendingPathComponent:[name stringByAppendingString:@".html"]];}
- (NSString *)cachedHTML:(NSURL *)url {if(![self cacheable:url])return nil;NSURL *path=[self pageCachePath:url profile:self.state[@"activeID"]];NSDictionary *attributes=[NSFileManager.defaultManager attributesOfItemAtPath:path.path error:nil];NSDate *date=attributes[NSFileModificationDate];if(!date||-[date timeIntervalSinceNow]>30*86400)return nil;return [NSString stringWithContentsOfURL:path encoding:NSUTF8StringEncoding error:nil];}
- (NSString *)offlineHTML:(NSString *)html {for(NSString *uri in self.webManifest[@"resources"]){NSDictionary *item=self.webManifest[@"resources"][uri];NSString *kind=item[@"type"];if(![@[@"Script",@"Stylesheet"] containsObject:kind])continue;NSString *relative=[kind isEqual:@"Stylesheet"]?(item[@"portableFile"]?:item[@"file"]):item[@"file"];NSData *data=[NSData dataWithContentsOfURL:[self.resources URLByAppendingPathComponent:[@"assets/web-copy/" stringByAppendingString:relative]]];if(!data)continue;if([kind isEqual:@"Script"]){NSString *source=[[NSString alloc]initWithData:data encoding:NSUTF8StringEncoding];source=[source stringByReplacingOccurrencesOfString:@"import.meta.url" withString:JSONString(uri)];if(source){source=[NSString stringWithFormat:@"if(document.currentScript){try{Object.defineProperty(document.currentScript,\"src\",{value:%@,configurable:true});}catch(e){}}\n%@",JSONString(uri),source];data=[source dataUsingEncoding:NSUTF8StringEncoding];}}NSString *local=[NSString stringWithFormat:@"data:%@;base64,%@",item[@"mime"],[data base64EncodedStringWithOptions:0]];html=[html stringByReplacingOccurrencesOfString:uri withString:local];html=[html stringByReplacingOccurrencesOfString:[uri stringByReplacingOccurrencesOfString:@"https:" withString:@""] withString:local];}return html;}
- (void)URLSession:(NSURLSession *)session task:(NSURLSessionTask *)task willPerformHTTPRedirection:(NSHTTPURLResponse *)response newRequest:(NSURLRequest *)request completionHandler:(void (^)(NSURLRequest *))handler {handler([request.URL.scheme isEqual:@"https"]&&[request.URL.host isEqual:task.originalRequest.URL.host]?request:nil);}
- (void)storePage:(NSURL *)url {if(![self cacheable:url])return;NSURL *destination=[self pageCachePath:url profile:self.state[@"activeID"]];if([NSFileManager.defaultManager fileExistsAtPath:destination.path]){NSDate *date=[NSFileManager.defaultManager attributesOfItemAtPath:destination.path error:nil][NSFileModificationDate];if(-[date timeIntervalSinceNow]<600)return;}WKWebView *view=self.web;[view.configuration.websiteDataStore.httpCookieStore getAllCookies:^(NSArray<NSHTTPCookie *> *all){NSMutableArray *cookies=NSMutableArray.array;for(NSHTTPCookie *cookie in all)if([cookie.domain isEqual:@".bilibili.com"]||[cookie.domain isEqual:@"bilibili.com"])[cookies addObject:cookie];NSMutableURLRequest *request=[NSMutableURLRequest requestWithURL:url cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:12];[request setAllHTTPHeaderFields:[NSHTTPCookie requestHeaderFieldsWithCookies:cookies]];[request setValue:view.customUserAgent forHTTPHeaderField:@"User-Agent"];if(!self.cacheSession)self.cacheSession=[NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.ephemeralSessionConfiguration delegate:self delegateQueue:nil];[[self.cacheSession dataTaskWithRequest:request completionHandler:^(NSData *data,NSURLResponse *response,NSError *error){if(!error&&[(NSHTTPURLResponse *)response statusCode]==200&&data.length<8*1024*1024){[data writeToURL:destination atomically:YES];[NSFileManager.defaultManager setAttributes:@{NSFilePosixPermissions:@0600} ofItemAtPath:destination.path error:nil];}}] resume];}];}
- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation {if(webView!=self.web)return;if(!self.selfTest)[self storePage:webView.URL];self.cachedLoadingURL=nil;[self navigationState];[self runJS:@"window.BiliSpace?.surfaceRevealed?.();window.BiliSpace?.setLoading(false)"];if(NSApp.active)[self applicationDidBecomeActive:nil];if(self.selfTest)[self.web evaluateJavaScript:@"(()=>{const s=document.querySelector('#bili-space-root')?.shadowRoot;return window.__biliCachedScriptLoaded&&getComputedStyle(document.documentElement).getPropertyValue('--bili-cached-style-loaded').trim()==='yes'&&location.origin==='https://www.bilibili.com'&&!!window.BiliSpace&&!!s?.querySelector('.account-switch')&&s.querySelector('.lights').hidden&&s.querySelector('.window-actions').hidden})()" completionHandler:^(id value,NSError *error){BOOL ok=!error&&[value boolValue];fprintf(ok?stdout:stderr,"macOS WebKit renderer self-test: %s\n",ok?"passed":"failed");if(!ok)exit(1);[self runJS:@"window.BiliMediaProbe.run().then(x=>chrome.webview.postMessage({type:'media-probe-result',ok:true,result:x})).catch(e=>chrome.webview.postMessage({type:'media-probe-result',ok:false,error:e.message}))"];}];}
- (WKWebView *)webView:(WKWebView *)webView createWebViewWithConfiguration:(WKWebViewConfiguration *)configuration forNavigationAction:(WKNavigationAction *)action windowFeatures:(WKWindowFeatures *)features {NSURL *url=action.request.URL;if(BiliURL(url)&&![url.host isEqualToString:@"passport.bilibili.com"]){[self.web loadRequest:action.request];return nil;}configuration.userContentController=[WKUserContentController new];NSWindow *window=[[NSWindow alloc]initWithContentRect:NSMakeRect(0,0,760,720) styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];window.title=[NSString stringWithFormat:@"登录 · %@",url.host?:@"B站"];window.releasedWhenClosed=NO;WKWebView *child=[[WKWebView alloc]initWithFrame:window.contentView.bounds configuration:configuration];child.UIDelegate=self;child.navigationDelegate=self;child.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;[window.contentView addSubview:child];[self.popups addObject:window];[window center];[window makeKeyAndOrderFront:nil];return child;}
- (void)webViewDidClose:(WKWebView *)webView {if(webView!=self.web)[webView.window close];}
- (void)webView:(WKWebView *)webView runJavaScriptAlertPanelWithMessage:(NSString *)message initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(void))completionHandler {NSAlert *alert=[NSAlert new];alert.messageText=message;[alert beginSheetModalForWindow:webView.window completionHandler:^(NSModalResponse response){completionHandler();}];}
- (void)finishScheme:(id<WKURLSchemeTask>)task data:(NSData *)data mime:(NSString *)mime {NSHTTPURLResponse *response=[[NSHTTPURLResponse alloc]initWithURL:task.request.URL statusCode:200 HTTPVersion:@"HTTP/1.1" headerFields:@{@"Content-Type":mime,@"Access-Control-Allow-Origin":@"*"}];[task didReceiveResponse:response];[task didReceiveData:data];[task didFinish];}
- (void)webView:(WKWebView *)webView startURLSchemeTask:(id<WKURLSchemeTask>)task {
 NSString *path=[task.request.URL.path.stringByRemovingPercentEncoding stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"/"]];NSURL *assets=[self.resources URLByAppendingPathComponent:@"assets" isDirectory:YES];NSURL *file=[[[assets URLByAppendingPathComponent:path] URLByStandardizingPath] URLByResolvingSymlinksInPath];if(![file.path hasPrefix:[assets.path stringByAppendingString:@"/"]]){[task didFailWithError:[NSError errorWithDomain:NSCocoaErrorDomain code:NSFileReadNoPermissionError userInfo:nil]];return;}
 NSDictionary *types=@{@"js":@"application/javascript",@"mjs":@"application/javascript",@"html":@"text/html",@"css":@"text/css",@"svg":@"image/svg+xml",@"png":@"image/png",@"ttf":@"font/ttf",@"woff":@"font/woff",@"woff2":@"font/woff2",@"json":@"application/json",@"mp4":@"video/mp4",@"wasm":@"application/wasm"};NSString *mime=types[file.pathExtension]?:([path containsString:@".js."]?@"application/javascript":@"application/octet-stream");NSData *data=[NSData dataWithContentsOfURL:file];if(data){[self finishScheme:task data:data mime:mime];return;}
 if([path hasPrefix:@"web-copy/"]){NSString *relative=[path substringFromIndex:9];NSURL *url=[NSURL URLWithString:[@"https://" stringByAppendingString:relative]];if([url.host hasSuffix:@".hdslb.com"]&&types[url.pathExtension]){[self.schemeTasks addObject:task];NSURL *cache=[self pageCachePath:url profile:@"public-static"];NSData *cached=[NSData dataWithContentsOfURL:cache];if(cached){[self.schemeTasks removeObject:task];[self finishScheme:task data:cached mime:mime];return;}NSMutableURLRequest *request=[NSMutableURLRequest requestWithURL:url cachePolicy:NSURLRequestUseProtocolCachePolicy timeoutInterval:12];request.HTTPShouldHandleCookies=NO;[[NSURLSession.sharedSession dataTaskWithRequest:request completionHandler:^(NSData *bytes,NSURLResponse *response,NSError *error){dispatch_async(dispatch_get_main_queue(),^{if(![self.schemeTasks containsObject:task])return;[self.schemeTasks removeObject:task];if(!error&&bytes.length<8*1024*1024&&[response.URL.host hasSuffix:@".hdslb.com"]){[bytes writeToURL:cache atomically:YES];[self finishScheme:task data:bytes mime:mime];}else [task didFailWithError:error?:[NSError errorWithDomain:NSCocoaErrorDomain code:NSFileReadNoSuchFileError userInfo:nil]];});}] resume];return;}}
 [task didFailWithError:[NSError errorWithDomain:NSCocoaErrorDomain code:NSFileReadNoSuchFileError userInfo:nil]];
}
- (void)webView:(WKWebView *)webView stopURLSchemeTask:(id<WKURLSchemeTask>)task {[self.schemeTasks removeObject:task];}

@end

int main(int argc,const char *argv[]){@autoreleasepool{NSApplication *app=NSApplication.sharedApplication;BiliApp *delegate=[BiliApp new];app.delegate=delegate;[app setActivationPolicy:NSApplicationActivationPolicyRegular];[app run];}return 0;}

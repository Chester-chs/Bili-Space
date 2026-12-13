#pragma once
#include "composition56.hpp"
#include <optional>
// Video pages open as their own native WebView next to the single home view. Only the active view is
// visible; a background view pauses its media and suspends unless it owns the native PiP window.
struct Tab{ICoreWebView2Controller* controller{};ICoreWebView2* view{};Tab* opener{};bool video=false,closed=false,pendingShow=false,spare=false,warm=false,webFullscreen=false,nativePip=false;std::wstring url,key,injectionId,prewarmKey;std::string title,cover;unsigned long long used=0,order=0;
    std::optional<UINT64> prewarmNavigation;
    bool prewarmReady=false;
};
std::vector<Tab*> tabs;Tab* homeTab{};Tab* activeTab{};unsigned long long tabClock=0;bool viewScopeActive=true;
constexpr size_t maxVideoTabs=9;
void fit();void applyZoom();extern double zoomApplied;std::string script();void wireView(ICoreWebView2Controller*,ICoreWebView2*,ICoreWebView2Environment*,bool pageCache);
void dockSync();void dockLayout();
Tab* tabForView(ICoreWebView2* view){for(auto t:tabs)if(t->view==view)return t;return nullptr;}
Tab* tabForController(ICoreWebView2Controller* c){for(auto t:tabs)if(t->controller==c)return t;return nullptr;}
// Event handlers run against the view that raised them, so replies and navigation reach that page.
// A video or spare view loads at the zoom the visible page uses. Set when it becomes visible, the zoom change re-laid
// out and re-rasterized the whole video page around its first frame (and the page resized its player once more).
void matchZoom(ICoreWebView2Controller* c){if(c&&zoomApplied>0)c->put_ZoomFactor(zoomApplied);}
struct ViewScope{
    ICoreWebView2* previousView;ICoreWebView2Controller* previousController;bool previousActive,active=true;
    void enter(Tab* t){if(t&&t->view){webview=t->view;controller=t->controller;active=t==activeTab;}viewScopeActive=active;}
    explicit ViewScope(ICoreWebView2* sender):previousView(webview),previousController(controller),previousActive(viewScopeActive){enter(tabForView(sender));}
    explicit ViewScope(ICoreWebView2Controller* sender):previousView(webview),previousController(controller),previousActive(viewScopeActive){enter(tabForController(sender));}
    ~ViewScope(){if(activeTab&&activeTab->view){webview=activeTab->view;controller=activeTab->controller;}else{webview=previousView;controller=previousController;}viewScopeActive=previousActive;}
};
std::vector<Tab*> videoTabs(){std::vector<Tab*> v;for(auto t:tabs)if(t->video&&!t->closed)v.push_back(t);std::sort(v.begin(),v.end(),[](Tab* a,Tab* b){return a->order<b->order;});return v;}
std::wstring videoTabKey(const std::wstring& uri){
    static const std::wregex pattern(LR"(^https://www\.bilibili\.com/(?:zh-Hans/)?(?:video/(BV[A-Za-z0-9]{10})|bangumi/play/((?:ep|ss)[0-9]{1,12}))(?:[/?#].*)?$)");
    std::wsmatch m;if(uri.size()>4096)return {};if(std::regex_match(uri,m,pattern))return m[1].matched?m[1].str():m[2].str();
    // 直播间也单独开一个标签放进视频坞，可以同时开好几个直播（反馈建议）
    static const std::wregex live(LR"(^https://live\.bilibili\.com/(?:blanc/|h5/)?([0-9]{1,12})(?:[/?#].*)?$)");
    if(std::regex_match(uri,m,live))return L"live"+m[1].str();
    return {};
}
// 普通 BV 地址缺少尾斜杠时，桌面站会先返回 301。只在导航前补齐，不重写查询串或片段。
std::wstring videoNavigationUrl(std::wstring uri,const std::wstring& key){
    if(!key.starts_with(L"BV")||uri.size()>=4096)return uri;
    const auto path=L"https://www.bilibili.com/video/"+key;
    if(uri.compare(0,uri.find_first_of(L"?#"),path)==0)uri.insert(path.size(),1,L'/');
    return uri;
}
bool homeDestination(const std::wstring& uri){
    for(auto host:{L"www.bilibili.com",L"t.bilibili.com",L"space.bilibili.com",L"search.bilibili.com",L"message.bilibili.com",L"live.bilibili.com"})if(uri.rfind(std::wstring(L"https://")+host+L"/",0)==0)return true;
    return false;
}
void tabMemoryHint(Tab* t,bool low){
    ICoreWebView2_19* view{};
    if(SUCCEEDED(t->view->QueryInterface(__uuidof(ICoreWebView2_19),reinterpret_cast<void**>(&view)))){
        view->put_MemoryUsageTargetLevel(low?COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_LOW:COREWEBVIEW2_MEMORY_USAGE_TARGET_LEVEL_NORMAL);
        view->Release();
    }
}
void tabMemory(Tab* t,bool low){
    if(!t||!t->view)return;
    tabMemoryHint(t,low);
    ICoreWebView2_3* view{};
    if(SUCCEEDED(t->view->QueryInterface(__uuidof(ICoreWebView2_3),reinterpret_cast<void**>(&view)))){
        BOOL suspended{};
        if(SUCCEEDED(view->get_IsSuspended(&suspended))){
            if(low&&!suspended){
                auto done=callback<ICoreWebView2TrySuspendCompletedHandler,HRESULT,BOOL>([](HRESULT,BOOL){return S_OK;});
                view->TrySuspend(done);
                done->Release();
            }else if(!low&&suspended)view->Resume();
        }
        view->Release();
    }
}
void syncTabMemoryPressure(Tab* t){
    if(t&&!t->closed&&!t->spare&&t->view)
        t->view->ExecuteScript(memoryPressure?L"window.BiliSpace?.setMemoryPressure?.(true)":L"window.BiliSpace?.setMemoryPressure?.(false)",nullptr);
}
void cancelNavigationFeedback(ICoreWebView2* view){if(view)view->ExecuteScript(L"window.BiliSpace?.setLoading?.(false);window.BiliSpace?.cancelVideoLoading?.()",nullptr);}
// A hidden WebView may throttle the player until document load. Keep the previous tab on screen
// and clip the incoming visual while it loads. Do not change sound or visibility for preloads.
void stageVideoLoad(Tab* t){
    // Only a video opened from the visible tab loads staged; one opened from a background tab keeps loading hidden.
    if(!t||!t->view||!t->controller||!t->video||t->closed||t==activeTab||t->opener!=activeTab||
       !IsWindowVisible(windowHandle)||IsIconic(windowHandle))return;
    auto it=comp::views.find(t->controller);
    if(it==comp::views.end()||!it->second.visual||it->second.staged)return;
    ICoreWebView2_8* audio{};
    if(FAILED(t->view->QueryInterface(__uuidof(ICoreWebView2_8),reinterpret_cast<void**>(&audio)))||!audio)return;
    BOOL muted=FALSE;
    auto& v=it->second;
    if(SUCCEEDED(audio->get_IsMuted(&muted))&&(muted||SUCCEEDED(audio->put_IsMuted(TRUE)))){
        D2D_RECT_F empty{};
        if(SUCCEEDED(v.visual->SetClip(empty))&&SUCCEEDED(comp::device->Commit())&&SUCCEEDED(t->controller->put_IsVisible(TRUE))){
            v.staged=true;v.restoreSound=!muted;
        }else{
            v.visual->SetClip(static_cast<IDCompositionClip*>(nullptr));comp::device->Commit();
            if(!muted)audio->put_IsMuted(FALSE);
        }
    }
    audio->Release();
}
void finishStaging(Tab* t){
    auto it=comp::views.find(t->controller);
    if(it==comp::views.end()||!it->second.staged)return;
    auto& v=it->second;
    v.staged=false;
    v.visual->SetClip(static_cast<IDCompositionClip*>(nullptr));comp::device->Commit();
    ICoreWebView2_8* audio{};
    if(v.restoreSound&&SUCCEEDED(t->view->QueryInterface(__uuidof(ICoreWebView2_8),reinterpret_cast<void**>(&audio)))&&audio){
        audio->put_IsMuted(FALSE);audio->Release();
    }
    v.restoreSound=false;
}
void activateTab(Tab* t){
    if(!t||t->closed||!t->controller||t==activeTab)return;
    Tab* old=activeTab;activeTab=t;t->used=++tabClock;webview=t->view;controller=t->controller;viewScopeActive=true;
    tabMemory(t,false);fit();finishStaging(t);t->controller->put_IsVisible(TRUE);syncTabMemoryPressure(t);
    if(old&&old->controller&&!old->closed){
        // The page remembers what was playing so switching back resumes it.
        old->view->ExecuteScript(L"window.BiliSpace?.tabHidden?window.BiliSpace.tabHidden():document.querySelectorAll('video,audio').forEach(m=>{try{m.pause()}catch{}})",nullptr);
        old->controller->put_IsVisible(FALSE);if(!old->nativePip)tabMemory(old,true);
    }
    comp::focusTarget=t->controller;pushNavigationState();chromePush();execute("window.BiliSpace?.tabShown?.()");
    if(GetForegroundWindow()==windowHandle)t->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    chromeExecute(t->webFullscreen?L"window.BiliSpace?.setWebFullscreen?.(true)":L"window.BiliSpace?.setWebFullscreen?.(false)");
    dockSync();
}
void clearNativePip(Tab* t,bool pauseBackground){
    if(!t||!t->nativePip)return;
    t->nativePip=false;
    if(t==activeTab||!pauseBackground||!t->view)return;
    // WebView2 uses the same leave event for Return and Close. Keep the current tab and apply
    // the ordinary background playback policy, which remembers playing media for a manual return.
    t->view->ExecuteScript(L"window.BiliSpace?.tabHidden?.()",nullptr);
    tabMemory(t,true);
}
void closeNativePipForTray(){
    for(auto t:tabs)if(t!=activeTab&&t->nativePip&&t->view)t->view->ExecuteScript(L"window.BiliSpace?.pauseForTray?.()",nullptr);
}
void closeTab(Tab* t){
    if(!t||!t->video||t->closed)return;t->closed=true;
    // Closing the visible video returns to the video watched before it; home only when no other video is open.
    if(t==activeTab){Tab* next=nullptr;for(auto o:videoTabs())if(o!=t&&o->controller&&(!next||o->used>next->used))next=o;activateTab(next?next:homeTab);}
    if(t->controller){comp::forget(t->controller);t->controller->Close();t->controller->Release();t->controller=nullptr;}
    if(t->view){t->view->Release();t->view=nullptr;}
    tabs.erase(std::remove(tabs.begin(),tabs.end(),t),tabs.end());delete t;dockSync();
}
constexpr UINT_PTR pendingRevealTimer=7755;
// A new video view loads hidden while the page that opened it keeps its loading animation, then takes over once ready.
void revealPendingTab(Tab* t){
    if(!t||!t->pendingShow||t->closed||!t->controller)return;
    // A prepared view reports its blank first page as loaded once its video starts loading; that is not the video yet.
    {LPWSTR source{};t->view->get_Source(&source);const bool blank=!source||wcsncmp(source,L"about:",6)==0;CoTaskMemFree(source);if(blank)return;}
    t->pendingShow=false;Tab* from=activeTab;
    if(from&&from!=t->opener&&from!=t){
        t->controller->put_IsVisible(FALSE);
        // The page may still be before DOMContentLoaded (its player can start earlier), when BiliSpace does not exist yet:
        // the media paused here are remembered and resumed by tabShown once the tab is shown.
        t->view->ExecuteScript(L"window.BiliSpace?.tabHidden?window.BiliSpace.tabHidden():document.querySelectorAll('video,audio').forEach(m=>{try{if(!m.paused&&!m.ended){m.pause();(window.__bsEarlyPaused=window.__bsEarlyPaused||[]).push(m)}}catch{}})",nullptr);
        // The page that opened it keeps no "opening video" cover for a video that stays in the background.
        if(t->opener&&t->opener!=t)cancelNavigationFeedback(t->opener->view);
        if(memoryPressure)tabMemoryHint(t,true);
        return;
    }
    auto shown=callback<ICoreWebView2ExecuteScriptCompletedHandler,HRESULT,LPCWSTR>([t,from](HRESULT,LPCWSTR){if(std::find(tabs.begin(),tabs.end(),t)==tabs.end()||t->closed)return S_OK;activateTab(t);if(testing)log("video tab revealed @"+std::to_string(GetTickCount64()));t->view->ExecuteScript(L"window.BiliSpace?.surfaceRevealed?.()",nullptr);if(from&&from->view&&std::find(tabs.begin(),tabs.end(),from)!=tabs.end())cancelNavigationFeedback(from->view);return S_OK;});
    t->view->ExecuteScript(L"window.BiliSpace?.revealFade?.()",shown);shown->Release();
}
void revealPendingTabs(){for(auto t:videoTabs())revealPendingTab(t);}
// A spare view waits hidden on its blank first page with the page script already registered. The first registration on a
// new view waits about half a second or more for WebView2 itself, whatever the script's size; a video opened into the
// spare starts loading at once. It is not a video tab (the dock and the tab list skip it) until it is used.
Tab* spareTab{};
unsigned long long spareGeneration{};
constexpr UINT_PTR spareTimer=7757,prewarmDropTimer=7791;
// 省内存模式：不备空白页、不预加载，同时最多留 3 个视频
bool memorySaver(){return config.value("memorySaver",false);}
void scheduleSpare(UINT ms){if(!memoryPressure&&!memorySaver()&&!spareTab&&windowHandle)SetTimer(windowHandle,spareTimer,ms,nullptr);}
void notifyPrewarm(const std::wstring& key,const char* state);
void dropSpare(){
    if(!spareTab)return;
    Tab* t=spareTab;
    spareTab=nullptr;
    ++spareGeneration;
    KillTimer(windowHandle,prewarmDropTimer);
    notifyPrewarm(t->prewarmKey,"none");
    tabs.erase(std::remove(tabs.begin(),tabs.end(),t),tabs.end());
    if(t->controller){comp::forget(t->controller);t->controller->Close();t->controller->Release();}
    if(t->view)t->view->Release();
    delete t;
}
void warmSpareTab(){
    if(memoryPressure||memorySaver()||spareTab||!authEnvironment50||updateRequired)return;
    for(auto o:videoTabs())if(o->pendingShow){scheduleSpare(3000);return;} // a video is still loading: stay out of its way
    auto t=new Tab;t->spare=true;spareTab=t;tabs.push_back(t);auto env=authEnvironment50;
    const auto generation=++spareGeneration;
    auto created=callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,HRESULT,ICoreWebView2Controller*>([t,env,generation](HRESULT hr,ICoreWebView2Controller* c){
        if(generation!=spareGeneration){if(c){comp::forget(c);c->Close();}return S_OK;}
        if(FAILED(hr)||!c){log("spare view creation failed: "+std::to_string(hr));spareTab=nullptr;tabs.erase(std::remove(tabs.begin(),tabs.end(),t),tabs.end());delete t;return S_OK;}
        t->controller=c;c->AddRef();c->get_CoreWebView2(&t->view);c->put_IsVisible(FALSE);
        wireView(c,t->view,env,false);
        auto injected=callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,HRESULT,LPCWSTR>([t,generation](HRESULT hr,LPCWSTR id){if(generation!=spareGeneration)return S_OK;if(SUCCEEDED(hr)&&id){t->injectionId=id;t->warm=true;if(testing)log("spare tab warm");}return S_OK;});
        t->view->AddScriptToExecuteOnDocumentCreated(wide(script()).c_str(),injected);injected->Release();
        RECT rc{};GetClientRect(windowHandle,&rc);c->put_Bounds(rc);matchZoom(c);return S_OK;
    });
    comp::createController(env,created);created->Release();
}

// 首页预加载：鼠标停在视频卡片上，后台备用页先把这个视频打开（页面那边看到 #bs-prewarm 就不自动播放）
// 告诉首页某个视频的预加载状态（loading / ready / none），首页在封面右上角显示转圈或绿色勾
void notifyPrewarm(const std::wstring& key,const char* state){if(key.empty()||!homeTab||!homeTab->view)return;homeTab->view->ExecuteScript(wide("window.BiliSpace?.prewarmState?.("+json(utf8(key)).dump()+","+json(state).dump()+")").c_str(),nullptr);}
void clearPrewarm(Tab* t){
    notifyPrewarm(t->prewarmKey,"none");
    t->prewarmKey.clear();
    t->prewarmNavigation.reset();
    t->prewarmReady=false;
}
void checkPrewarmSource(Tab* t,const std::wstring& source){
    // 已缓存的页面后来跳到了登录页或其他视频，原来的绿勾就失效了。
    if(t->prewarmReady&&videoTabKey(source)!=t->prewarmKey)clearPrewarm(t);
}
// 重定向沿用原来的导航编号。快速换卡片时，旧导航可能比新导航更晚完成。
void startPrewarmNavigation(Tab* t,UINT64 id,const std::wstring& uri,bool redirected){
    if(!redirected&&!t->prewarmKey.empty()&&videoTabKey(uri)==t->prewarmKey)t->prewarmNavigation=id;
}
bool finishPrewarmNavigation(Tab* t,UINT64 id,bool success,int httpStatus,const std::wstring& source){
    if(!t->prewarmNavigation||*t->prewarmNavigation!=id)return false;
    t->prewarmNavigation.reset();
    if(!success||httpStatus>=400||videoTabKey(source)!=t->prewarmKey){
        clearPrewarm(t);
        return false;
    }
    t->prewarmReady=true;
    notifyPrewarm(t->prewarmKey,"ready");
    return true;
}
// 预加载失败时也保留原来的 45 秒回收期限，避免在 WebView 回调里销毁视图。
void dropPrewarm(){if(!spareTab)return;dropSpare();scheduleSpare(4000);if(testing)log("spare prewarm dropped");}
// 重试的视频正是备用页停着的页面（比如上次拿到 HTTP 错误页）时，导航过去只差 # 后面，只会跳锚点：
// 不载入新页面，也没有 NavigationStarting，永远等不到完成。这时改成重新加载；页面已不带 #bs-prewarm 就不重试，
// 否则重新加载出来的视频会在后台自己播放。
enum class PrewarmLoad{navigate,reload,none};
PrewarmLoad prewarmLoad(const std::wstring& source,const std::wstring& target){
    const auto page=[](const std::wstring& u){return u.substr(0,u.find(L'#'));};
    if(page(source)!=page(target))return PrewarmLoad::navigate;
    return source==target?PrewarmLoad::reload:PrewarmLoad::none;
}
std::wstring currentSource(Tab* t);
void prewarmVideo(const std::wstring& uri){
    if(memoryPressure||uri.size()>4096||!trusted(uri)||!spareTab||!spareTab->warm||!spareTab->view)return;auto key=videoTabKey(uri);if(key.empty())return;
    if(spareTab->prewarmKey==key){
        // 首页重新载入后不知道备用页的状态，再次悬停时直接告诉它；这次悬停也重新计 45 秒。
        notifyPrewarm(key,spareTab->prewarmReady?"ready":"loading");
        SetTimer(windowHandle,prewarmDropTimer,45000,nullptr);
        return;
    }
    for(auto t:videoTabs())if(t->key==key)return;
    {RECT rc{};GetClientRect(windowHandle,&rc);spareTab->controller->put_Bounds(rc);matchZoom(spareTab->controller);} // the window may have changed since the spare was made
    const auto target=videoNavigationUrl(uri.substr(0,uri.find(L'#'))+L"#bs-prewarm",key);
    if(target.size()>4096)return; // 带预加载标记的地址也要能被 videoTabKey 识别
    const auto load=prewarmLoad(currentSource(spareTab),target);
    if(load==PrewarmLoad::none)return;
    clearPrewarm(spareTab);
    spareTab->prewarmKey=key;notifyPrewarm(key,"loading");
    SetTimer(windowHandle,prewarmDropTimer,45000,nullptr);
    if(FAILED(load==PrewarmLoad::reload?spareTab->view->Reload():spareTab->view->Navigate(target.c_str()))){clearPrewarm(spareTab);return;}
    if(testing)log("spare prewarm "+utf8(key));
}
// Windows computes the low-memory threshold. Sample its notification on the UI thread so WebView calls stay in their apartment.
constexpr UINT_PTR memoryPressureTimer=7792;
HANDLE lowMemoryNotification{};
ULONGLONG memoryRecoveryStarted{};
bool lowCommitMemory=false;
void pollMemoryPressure(){
    BOOL lowPhysical{};
    if(lowMemoryNotification&&!QueryMemoryResourceNotification(lowMemoryNotification,&lowPhysical))lowPhysical=memoryPressure;
    using GetPerformanceInfoFn=BOOL(WINAPI*)(PPERFORMANCE_INFORMATION,DWORD);
    static const auto getPerformanceInfo=reinterpret_cast<GetPerformanceInfoFn>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"K32GetPerformanceInfo"));
    PERFORMANCE_INFORMATION perf{};
    if(getPerformanceInfo&&getPerformanceInfo(&perf,sizeof(perf))&&perf.PageSize){
        constexpr SIZE_T commitEnter=512*1024*1024,commitExit=768*1024*1024;
        const auto available=perf.CommitLimit-std::min(perf.CommitTotal,perf.CommitLimit);
        lowCommitMemory=lowCommitMemory?available<commitExit/perf.PageSize:available<=commitEnter/perf.PageSize;
    }
    if(lowPhysical||lowCommitMemory){
        memoryRecoveryStarted=0;
        if(memoryPressure)return;
        memoryPressure=true;
        KillTimer(windowHandle,spareTimer);
        dropSpare();
        log(std::string("system memory pressure: ")+(lowPhysical?"low physical memory":"low commit headroom"));
    }else{
        if(!memoryPressure)return;
        const auto now=GetTickCount64();
        if(!memoryRecoveryStarted)memoryRecoveryStarted=now;
        if(now-memoryRecoveryStarted<6000)return;
        memoryPressure=false;
        scheduleSpare(6000);
        log("system memory pressure cleared");
    }
    for(auto t:tabs){
        if(t->closed||t->spare||!t->view)continue;
        // The foreground and any video still loading to become visible keep their normal target.
        if(memoryPressure&&t!=activeTab&&!t->pendingShow&&!t->nativePip)tabMemoryHint(t,true);
        syncTabMemoryPressure(t);
    }
}
void startMemoryPressureMonitor(){
    lowMemoryNotification=CreateMemoryResourceNotification(LowMemoryResourceNotification);
    if(!SetTimer(windowHandle,memoryPressureTimer,2000,nullptr)){
        if(lowMemoryNotification)CloseHandle(lowMemoryNotification);
        lowMemoryNotification=nullptr;
        return;
    }
    pollMemoryPressure();
}
void stopMemoryPressureMonitor(){
    KillTimer(windowHandle,memoryPressureTimer);
    if(lowMemoryNotification)CloseHandle(lowMemoryNotification);
    lowMemoryNotification=nullptr;
}
// A BV identifies a dock tab, while an explicit p selects an episode within that tab.
std::wstring videoPart(const std::wstring& uri,const std::wstring& key){
    if(key.rfind(L"BV",0)!=0)return {};
    const auto end=uri.find(L'#'),query=uri.find(L'?');
    if(query==std::wstring::npos||query>=end)return {};
    static const std::wregex part(LR"((?:^|&)p=0*([1-9][0-9]{0,8})(?:&|$))");
    const auto params=uri.substr(query+1,end-query-1);std::wsmatch m;
    return std::regex_search(params,m,part)?m[1].str():std::wstring{};
}
bool differentVideoPart(const std::wstring& target,const std::wstring& current,const std::wstring& key){
    const auto part=videoPart(target,key),previous=videoPart(current,key);
    return !part.empty()&&part!=(previous.empty()?L"1":previous);
}
bool prewarmedFor(const std::wstring& uri,const std::wstring& key){
    if(!spareTab||!spareTab->warm||!spareTab->controller||!spareTab->view||spareTab->prewarmKey!=key)return false;
    // 只有跟踪到的导航（正在加载或已确认 ready）才算数，否则点开会直接显示备用页里留下的错误页。
    if(!spareTab->prewarmReady&&!spareTab->prewarmNavigation)return false;
    const auto source=currentSource(spareTab);
    return videoTabKey(source)==key&&!differentVideoPart(uri,source,key)&&!differentVideoPart(source,uri,key);
}
void openVideoTab(const std::wstring& requested,const std::wstring& key,Tab* opener=nullptr){
    if(testing)log("video tab requested @"+std::to_string(GetTickCount64()));
    const auto uri=videoNavigationUrl(requested,key);
    auto list=videoTabs();
    // An in-page recommendation can leave two tabs with the same BV. Prefer the requested part, then the visible tab.
    Tab* existing=nullptr;const auto part=videoPart(uri,key);
    for(auto t:list)if(t->key==key){
        if(!part.empty()&&!differentVideoPart(uri,t->url,key)){existing=t;break;}
        if(!existing||t==activeTab)existing=t;
    }
    if(existing){
        if(opener)cancelNavigationFeedback(opener->view);
        if(differentVideoPart(uri,existing->url,key)){
            existing->url=uri;
            if(existing->view&&(!existing->pendingShow||!existing->injectionId.empty()))existing->view->Navigate(uri.c_str());
        }
        if(existing->pendingShow&&existing->opener!=opener&&opener==activeTab)existing->opener=opener;
        if(existing->controller&&!existing->pendingShow)activateTab(existing);
        return;
    }
    for(const size_t limit=memorySaver()?3:maxVideoTabs;list.size()>=limit;list=videoTabs()){Tab* oldest{};for(auto t:list)if(t!=activeTab&&(!oldest||t->used<oldest->used))oldest=t;if(!oldest)break;closeTab(oldest);}
    if(spareTab&&spareTab->warm&&spareTab->controller&&spareTab->view){
        const bool hit=prewarmedFor(uri,key);
        KillTimer(windowHandle,prewarmDropTimer);
        auto t=spareTab;spareTab=nullptr;clearPrewarm(t);t->spare=t->warm=false;t->video=true;t->url=uri;t->key=key;t->opener=opener;t->order=++tabClock;t->used=t->order;dockSync();tabMemory(t,false);
        if(hit){
            RECT rc{};GetClientRect(windowHandle,&rc);t->controller->put_Bounds(rc);t->pendingShow=true;log("video view opened (prewarmed)");
            t->view->ExecuteScript(L"window.BiliSpace?.prewarmShown?.()",nullptr);revealPendingTab(t);if(t->pendingShow)SetTimer(windowHandle,pendingRevealTimer,300,nullptr); // 已经准备好了，直接显示
            scheduleSpare(6000);return;
        }
        ICoreWebView2Controller2* c2{};if(SUCCEEDED(t->controller->QueryInterface(__uuidof(ICoreWebView2Controller2),reinterpret_cast<void**>(&c2)))){COREWEBVIEW2_COLOR color{255,BYTE(surfaceDark?22:250),BYTE(surfaceDark?22:250),BYTE(surfaceDark?24:250)};c2->put_DefaultBackgroundColor(color);c2->Release();}
        RECT rc{};GetClientRect(windowHandle,&rc);t->controller->put_Bounds(rc);matchZoom(t->controller);t->pendingShow=true;SetTimer(windowHandle,pendingRevealTimer,8000,nullptr);
        stageVideoLoad(t);
        t->view->Navigate(uri.c_str());log("video view opened (prepared)");if(testing)log("video navigate started @"+std::to_string(GetTickCount64()));
        scheduleSpare(6000);return;
    }
    auto t=new Tab;t->video=true;t->url=uri;t->key=key;t->opener=opener;t->order=++tabClock;t->used=t->order;tabs.push_back(t);dockSync();
    if(!authEnvironment50){closeTab(t);return;}
    auto env=authEnvironment50;
    auto created=callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,HRESULT,ICoreWebView2Controller*>([t,env](HRESULT hr,ICoreWebView2Controller* c){
        if(std::find(tabs.begin(),tabs.end(),t)==tabs.end()){if(SUCCEEDED(hr)&&c)c->Close();return S_OK;}
        if(FAILED(hr)||!c){log("video view creation failed: "+std::to_string(hr));t->closed=false;closeTab(t);return S_OK;}
        t->controller=c;c->AddRef();c->get_CoreWebView2(&t->view);c->put_IsVisible(FALSE);
        ICoreWebView2Controller2* c2{};if(SUCCEEDED(c->QueryInterface(__uuidof(ICoreWebView2Controller2),reinterpret_cast<void**>(&c2)))){COREWEBVIEW2_COLOR color{255,BYTE(surfaceDark?22:250),BYTE(surfaceDark?22:250),BYTE(surfaceDark?24:250)};c2->put_DefaultBackgroundColor(color);c2->Release();}
        wireView(c,t->view,env,false);
        stageVideoLoad(t);
        auto injected=callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,HRESULT,LPCWSTR>([t](HRESULT hr,LPCWSTR id){if(std::find(tabs.begin(),tabs.end(),t)==tabs.end()||!t->view)return S_OK;if(SUCCEEDED(hr)&&id)t->injectionId=id;t->view->Navigate(t->url.c_str());return S_OK;});
        t->view->AddScriptToExecuteOnDocumentCreated(wide(script()).c_str(),injected);injected->Release();
        RECT rc{};GetClientRect(windowHandle,&rc);c->put_Bounds(rc);matchZoom(c);t->pendingShow=true;SetTimer(windowHandle,pendingRevealTimer,8000,nullptr);log("video view opened");if(testing)log("video navigate started @"+std::to_string(GetTickCount64()));return S_OK;
    });
    comp::createController(env,created);created->Release();scheduleSpare(6000);
}
std::wstring currentSource(Tab* t){if(!t||!t->view)return {};LPWSTR source{};t->view->get_Source(&source);std::wstring s=source?source:L"";CoTaskMemFree(source);return s;}
// Bilibili switches videos inside a page (related videos, parts) without a navigation; the tab must follow, or a later
// link to the video it was opened with would just bring this tab forward, still showing the other video.
void syncTabSource(ICoreWebView2* view){
    Tab* t=tabForView(view);if(!t||!t->video||t->closed)return;
    const auto source=currentSource(t),key=videoTabKey(source);if(key.empty())return;
    t->url=source;if(key!=t->key){t->key=key;dockSync();}
}
// Compares pages by host and path, ignoring the locale prefix, a trailing slash, the query and the fragment.
// Same page for "just switch back" purposes: path-equal, and a search must also have the same query, or a new search would show old results.
std::wstring normalisedPage(std::wstring uri);
bool samePage(const std::wstring& a,const std::wstring& b){if(normalisedPage(a)!=normalisedPage(b))return false;if(a.rfind(L"https://search.bilibili.com/",0)!=0)return true;
    auto query=[](const std::wstring& u){auto q=u.find(L"keyword=");return q==std::wstring::npos?std::wstring{}:u.substr(q,u.find_first_of(L"&#",q)-q);};return query(a)==query(b);}
std::wstring normalisedPage(std::wstring uri){uri=uri.substr(0,uri.find_first_of(L"?#"));auto scheme=uri.find(L"://");if(scheme==std::wstring::npos)return uri;auto slash=uri.find(L'/',scheme+3);std::wstring host=uri.substr(0,slash),path=slash==std::wstring::npos?L"/":uri.substr(slash);if(path.rfind(L"/zh-Hans",0)==0)path=path.substr(8);if(path.empty())path=L"/";if(path.size()>1&&path.back()==L'/')path.pop_back();return host+path;}
// Overseas accounts are sent from www/t.bilibili.com pages to their /zh-Hans copies, costing a round trip (or a
// whole extra page load) on every switch. Once a host and first path segment are seen doing that, they open there
// directly. Learned routes are kept in settings ("localeRoutes": ["www.bilibili.com/", "www.bilibili.com/video", ...]).
std::map<ICoreWebView2*,std::wstring> navigationStarts;
std::wstring localeRouteKey(const std::wstring& uri,bool* localized=nullptr){
    const std::wstring scheme=L"https://";if(uri.rfind(scheme,0)!=0)return L"";auto slash=uri.find(L'/',scheme.size());if(slash==std::wstring::npos)return L"";
    auto host=uri.substr(scheme.size(),slash-scheme.size());if(host!=L"www.bilibili.com"&&host!=L"t.bilibili.com")return L"";
    auto path=uri.substr(slash,uri.find_first_of(L"?#",slash)-slash);bool zh=path==L"/zh-Hans"||path.rfind(L"/zh-Hans/",0)==0;if(localized)*localized=zh;if(zh)path=path.size()>8?path.substr(8):L"/";
    auto end=path.find(L'/',1);return host+L"/"+(path.size()>1?path.substr(1,end==std::wstring::npos?std::wstring::npos:end-1):L"");
}
bool localeKnown(const std::wstring& key){for(auto& v:localeRoutes)if(v.is_string()&&wide(v.get<std::string>())==key)return true;return false;}
// Called for each top-level navigation start; returns the address to open instead, or an empty string.
std::wstring localeRedirect(ICoreWebView2* view,const std::wstring& uri,bool redirected,bool history){
    // Not applied: opening the /zh-Hans copy directly gets the overseas home (no 换一换) even where the site itself would
    // serve the regular one; the site redirects on its own when it wants to.
    return L"";
    bool zh=false;auto key=localeRouteKey(uri,&zh);auto& previous=navigationStarts[view];
    if(!key.empty()&&zh){bool fromPlain=false;auto before=localeRouteKey(previous,&fromPlain);
        // Learn only from the site moving a plain address to its own /zh-Hans copy (server redirect or page script).
        if(!fromPlain&&before==key&&!localeKnown(key)&&localeRoutes.size()<32){localeRoutes.push_back(utf8(key));save();}}
    if(!redirected)previous=uri;
    if(key.empty()||zh||redirected||history||!localeKnown(key))return L"";
    auto slash=uri.find(L'/',8);auto rest=uri.substr(slash);return uri.substr(0,slash)+L"/zh-Hans"+(rest==L"/"?L"":rest);
}
bool sameHistoryPage(const std::wstring& a,const std::wstring& b){
    if(!samePage(a,b))return false;
    const auto key=videoTabKey(a);
    return !differentVideoPart(a,b,key)&&!differentVideoPart(b,a,key);
}
// Back and forward skip history entries of the same page: Bilibili adds a /zh-Hans copy of the page it opens, and a
// plain GoBack lands on the original address, which forwards to the copy again and the button seems to do nothing.
void historyStep(ICoreWebView2* view,int direction){
    if(!view)return;view->AddRef();
    auto done=callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler,HRESULT,LPCWSTR>([view,direction](HRESULT hr,LPCWSTR result){
        int steps=0;std::wstring target;
        if(SUCCEEDED(hr)&&result){auto history=json::parse(utf8(result),nullptr,false);
            if(history.is_object()&&history["entries"].is_array()){auto& entries=history["entries"];int current=history.value("currentIndex",-1),count=int(entries.size());
                if(current>=0&&current<count){auto here=wide(entries[current].value("url",std::string{}));int i=current+direction;
                    while(i>=0&&i<count&&(sameHistoryPage(wide(entries[i].value("url",std::string{})),here)||entries[i].value("url",std::string{}).rfind("http",0)!=0))i+=direction;
                    if(i>=0&&i<count){steps=i-current;target=wide(entries[i].value("url",std::string{}));}}}}
        // The page's own history.go is a normal history load; Page.navigateToHistoryEntry left the next page idle for about 2s.
        // A history load of the home page sits idle about 2s before it starts parsing, while a fresh load takes ~0.4s;
        // home never offers forward, so going back to it opens it fresh.
        if(steps<0&&normalisedPage(target)==L"https://www.bilibili.com/")view->Navigate(target.c_str());
        else if(steps)view->ExecuteScript((L"history.go("+std::to_wstring(steps)+L")").c_str(),nullptr);
        else if(FAILED(hr)){if(direction<0)view->GoBack();else view->GoForward();}
        // A video tab starts with no page of its own to go back to (it was opened from home or from another video):
        // back then returns to the tab it came from instead of doing nothing or jumping to home.
        else if(direction<0){Tab* t=tabForView(view);if(t&&t->video&&!t->closed){Tab* to=t->opener;
            if(!to||to->closed||std::find(tabs.begin(),tabs.end(),to)==tabs.end())to=homeTab;if(to&&to!=t)activateTab(to);}}
        view->Release();return S_OK;});
    if(FAILED(view->CallDevToolsProtocolMethod(L"Page.getNavigationHistory",L"{}",done))){view->Release();if(direction<0)view->GoBack();else view->GoForward();}
    done->Release();
}
// Videos opened from home (or from another video) get their own view; site pages opened from a video return to home.
// 「视频坞」关掉（或老版本的「官方视频播放样式」开着）：视频直接在当前页面播放，没有视频坞和多视频切换
bool officialVideoStyle(){return config.value("officialVideoStyle",false)||!config.value("videoDock",true);}
// With 稍后再看 set to open as an ordinary video, its player addresses (/list/watchlater?bvid=… and
// /medialist/play/watchlater/BV…) are that video; the home view never goes there, so returning home never bounces back.
std::wstring watchlaterVideo(const std::wstring& uri){
    if(config.value("watchlaterOpen",std::string("list"))!="video"||uri.size()>4096)return {};
    static const std::wregex pattern(LR"(^https://www\.bilibili\.com/(?:list/watchlater/?\?(?:[^#]*&)?bvid=(BV[A-Za-z0-9]{10})|medialist/play/watchlater/(BV[A-Za-z0-9]{10}))(?:[/?&#].*)?$)");
    std::wsmatch m;if(!std::regex_match(uri,m,pattern))return {};return L"https://www.bilibili.com/video/"+(m[1].matched?m[1].str():m[2].str())+L"/";
}
bool routeTabNavigation(ICoreWebView2* sender,const std::wstring& requested){
    if(updateRequired||pip||!homeTab||!homeTab->view)return false;
    Tab* from=tabForView(sender);if(!from)return false;
    // 备用页自己在预先打开视频（首页预加载），不当成点了链接
    if(from->spare)return false;
    const auto watchlater=watchlaterVideo(requested);const std::wstring& uri=watchlater.empty()?requested:watchlater;
    auto key=videoTabKey(uri);
    // The official style plays a video as an ordinary page in the view it was clicked in, with no video dock.
    if(!key.empty()&&officialVideoStyle())return false;
    if(!key.empty()){
        if(from->video&&(from->key==key||videoTabKey(currentSource(from))==key))return false;
        if(from==homeTab){LPWSTR source{};homeTab->view->get_Source(&source);std::wstring current=source?source:L"";CoTaskMemFree(source);if(current.rfind(L"https://",0)!=0)return false;
            // Already on a 稍后再看 player (an in-page switch got it there): the video moves to its tab and home goes back to the list.
            if(!watchlaterVideo(current).empty()){openVideoTab(uri,key,from);homeTab->view->Navigate(L"https://www.bilibili.com/watchlater/#/list");return true;}}
        // 首页预加载已打开同一分 P 时，直接显示。
        if(!prewarmedFor(uri,key))sender->ExecuteScript(wide("window.BiliSpace?.beginVideoLoading?.("+json(utf8(uri)).dump()+")").c_str(),nullptr);openVideoTab(uri,key,from);return true;
    }
    if(from->video&&homeDestination(uri)){cancelNavigationFeedback(sender);if(!samePage(uri,currentSource(homeTab)))homeTab->view->Navigate(uri.c_str());activateTab(homeTab);return true;}
    return false;
}
void chromeStep(int direction);
// Back/forward from anywhere (header buttons, mouse side buttons, Alt+arrows) take the same route: the header learns the
// direction first so it moves once, then the page steps past duplicate entries.
void stepActive(int direction){if(!activeTab||!activeTab->view)return;chromeStep(direction);historyStep(activeTab->view,direction);}
bool tabAccelerator(UINT key,COREWEBVIEW2_KEY_EVENT_KIND kind){
    if((key==VK_LEFT||key==VK_RIGHT)&&(GetKeyState(VK_MENU)&0x8000)&&!(GetKeyState(VK_CONTROL)&0x8000)&&!(GetKeyState(VK_SHIFT)&0x8000)){if(kind==COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN||kind==COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN)stepActive(key==VK_LEFT?-1:1);return true;}
    if(key==VK_BROWSER_BACK||key==VK_BROWSER_FORWARD){if(kind==COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN)stepActive(key==VK_BROWSER_BACK?-1:1);return true;}
    if(!(GetKeyState(VK_CONTROL)&0x8000)||(GetKeyState(VK_MENU)&0x8000)||(GetKeyState(VK_SHIFT)&0x8000))return false;
    if(kind!=COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN&&kind!=COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN)return false;
    // Ctrl+1-9 are the videos in dock order; Ctrl+T returns home.
    if(key=='T'){if(!homeTab)return true;if(activeTab==homeTab&&homeTab->view)homeTab->view->ExecuteScript(L"window.BiliSpace?.ctrlHome?.()",nullptr);else activateTab(homeTab);return true;}
    if(key>='1'&&key<='9'){auto list=videoTabs();size_t i=key-'1';if(i<list.size()&&list[i]->controller)activateTab(list[i]);return true;}
    if(key=='W'&&activeTab&&activeTab->video){closeTab(activeTab);return true;}
    return false;
}
void refreshTabInjections(){
    // The spare's script is replaced by building a new spare once the settings have settled; a video must never open into a
    // view whose old script was removed before the new one is registered.
    if(spareTab){dropSpare();scheduleSpare(4000);}
    for(auto t:tabs){if(t==homeTab||!t->view)continue;if(!t->injectionId.empty())t->view->RemoveScriptToExecuteOnDocumentCreated(t->injectionId.c_str());t->injectionId.clear();
        auto h=callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,HRESULT,LPCWSTR>([t](HRESULT hr,LPCWSTR id){if(std::find(tabs.begin(),tabs.end(),t)!=tabs.end()&&SUCCEEDED(hr)&&id)t->injectionId=id;return S_OK;});
        t->view->AddScriptToExecuteOnDocumentCreated(wide(script()).c_str(),h);h->Release();}
}
void acceptTabInfo(const json& m){
    Tab* t=tabForView(webview);if(!t||!t->video)return;
    auto title=m.value("title",std::string{});if(title.size()>600)title.resize(600);
    auto cover=m.value("cover",std::string{});if(cover.size()>2048)cover.clear();
    if(title!=t->title||cover!=t->cover){t->title=title;t->cover=cover;dockSync();}
}
void closeAllTabs(){dropSpare();if(windowHandle)KillTimer(windowHandle,spareTimer);if(homeTab){webview=homeTab->view;controller=homeTab->controller;}activeTab=homeTab;auto list=videoTabs();for(auto t:list){t->closed=true;if(t->controller){comp::forget(t->controller);t->controller->Close();t->controller->Release();}if(t->view)t->view->Release();delete t;}for(auto t:tabs)if(!t->video)delete t;tabs.clear();homeTab=activeTab=nullptr;}
#include "dock55.hpp"

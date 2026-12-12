#pragma once
// 让任务管理器把 WebView2 算进 Bili-Space 里（实验性设置 taskGroup，默认关）。
// Windows 11 的任务管理器按父进程归组，但有个例外（TaskManagerDataLayer.dll 的 AggregateEntitiesByAncestry）：子进程的程序名
// 和父进程不同、又有任何一个可见的顶层窗口，就单独成一组。我们用合成方式嵌入网页，WebView2 为每个网页建一个可见的顶层
// 分层窗口，正好踩中，于是内存全跑到「WebView2 Manager」名下。把它们挂到我们自己的容器窗口下面就不再是顶层窗口。
// 我们看到的画面就取自这些分层窗口，会被容器裁剪：容器必须盖住整个屏幕，并用 DWM 的 cloak 隐藏。做成 1×1 或整体透明时
// 画面全黑（0.99.0 发布前差点带出去），而网页自己的截图照样正常，所以改这里一定要拍真实窗口来验证（scripts/window_shot.ps1）。
namespace taskGroup {
HWND host{};
// 试用：先应用、不写进设置，确认画面正常才保存。没确认就到点自动撤销；黑屏时直接结束进程，下次启动也是正常的。
ULONGLONG trialUntil{};
bool enabled(){
#ifdef BILI_LEGACY_WIN7
    return false;
#else
    return config.value("taskGroup",false)||GetTickCount64()<trialUntil;
#endif
}
HWND ensureHost(){
#ifdef BILI_LEGACY_WIN7
    return nullptr;
#else
    // 容器原点放在屏幕原点，子窗口坐标就等于屏幕坐标，下拉菜单和输入法的位置不变
    const int width=GetSystemMetrics(SM_XVIRTUALSCREEN)+GetSystemMetrics(SM_CXVIRTUALSCREEN),height=GetSystemMetrics(SM_YVIRTUALSCREEN)+GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if(!host||!IsWindow(host)){
        static bool registered=false;if(!registered){WNDCLASSW c{};c.lpfnWndProc=DefWindowProcW;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=L"BiliSpaceWebHost";registered=RegisterClassW(&c)!=0;}
        host=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_NOREDIRECTIONBITMAP,L"BiliSpaceWebHost",L"",WS_POPUP,0,0,width,height,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!host)return nullptr;
        BOOL on=TRUE;constexpr DWORD cloak=13; // DWMWA_CLOAK
        if(FAILED(DwmSetWindowAttribute(host,cloak,&on,sizeof(on)))){DestroyWindow(host);host=nullptr;return nullptr;}
        SetWindowPos(host,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
    }
    RECT r{};GetWindowRect(host,&r);if(r.right!=width||r.bottom!=height)SetWindowPos(host,nullptr,0,0,width,height,SWP_NOZORDER|SWP_NOACTIVATE);
    return host;
#endif
}
// 主屏左边或上边还有屏幕时，那里的坐标是负的，容器盖不到：窗口在那边就不归组，保证画面
bool reachable(const RECT& client){return client.left>=0||GetSystemMetrics(SM_XVIRTUALSCREEN)>=0?(client.top>=0||GetSystemMetrics(SM_YVIRTUALSCREEN)>=0):false;}
struct Search{DWORD pid;RECT client;std::vector<HWND> found;};
// 只认铺满客户区、没有主人的网页宿主窗口；下拉菜单、提示气泡也是同一个窗口类，但大小不同，不动它们。
BOOL CALLBACK inspect(HWND hwnd,LPARAM p){
    auto& search=*reinterpret_cast<Search*>(p);DWORD pid{};GetWindowThreadProcessId(hwnd,&pid);if(pid!=search.pid||GetWindow(hwnd,GW_OWNER))return TRUE;
    wchar_t name[32]{};GetClassNameW(hwnd,name,32);if(wcscmp(name,L"Chrome_WidgetWin_1")!=0)return TRUE;
    const LONG ex=GetWindowLongW(hwnd,GWL_EXSTYLE),need=WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_LAYERED;if((ex&need)!=need)return TRUE;
    RECT r{};GetWindowRect(hwnd,&r);const int dw=abs((r.right-r.left)-(search.client.right-search.client.left)),dh=abs((r.bottom-r.top)-(search.client.bottom-search.client.top));
    if(dw<=4&&dh<=4)search.found.push_back(hwnd);return TRUE;
}
void release(){
    if(!host||!IsWindow(host))return;int count=0;
    for(HWND child=GetWindow(host,GW_CHILD);child&&count<64;child=GetWindow(host,GW_CHILD),count++)if(!SetParent(child,nullptr))break;
    DestroyWindow(host);host=nullptr;if(testing)log("web windows released: "+std::to_string(count));
}
void sync(){
    if(!windowHandle)return;RECT client{};GetClientRect(windowHandle,&client);MapWindowPoints(windowHandle,nullptr,reinterpret_cast<POINT*>(&client),2);
    if(!enabled()||(!IsIconic(windowHandle)&&!reachable(client))){release();return;}
    if(!homeTab||!homeTab->view||IsIconic(windowHandle))return;
    UINT32 pid{};if(FAILED(homeTab->view->get_BrowserProcessId(&pid))||!pid)return;
    Search search{pid,client,{}};EnumWindows(inspect,reinterpret_cast<LPARAM>(&search));
    if(host&&search.found.empty()){ensureHost();return;}if(search.found.empty())return;
    const HWND parent=ensureHost();if(!parent)return;int done=0;for(HWND hwnd:search.found)if(SetParent(hwnd,parent))done++;
    if(testing)log("web windows moved under the client: "+std::to_string(done)+"/"+std::to_string(search.found.size()));
}
// 拖到左边或上边的屏幕时要马上放手，不能等下一次检查，否则会黑一下
void moved(){if(!host)return;RECT client{};GetClientRect(windowHandle,&client);MapWindowPoints(windowHandle,nullptr,reinterpret_cast<POINT*>(&client),2);if(!IsIconic(windowHandle)&&!reachable(client))release();}
}

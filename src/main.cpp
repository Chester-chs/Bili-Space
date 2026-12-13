#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <commdlg.h>
#include <winhttp.h>
#include <bcrypt.h>
#include "app_info.hpp"
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <rpcndr.h>
#ifdef __uuidof
#undef __uuidof
#endif
#if defined(__MINGW32__)
#undef MIDL_INTERFACE
#define MIDL_INTERFACE(x) struct __declspec(uuid(x))
#endif
#include <WebView2.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <future>
#include <mutex>
#include <atomic>
#include <algorithm>
#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002 // Windows 8.1+; absent from Windows 7 target headers
#endif
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <regex>
#include <set>
#include <array>
#include <map>
#include <cmath>
#include <string>
#include <sstream>
#include <cstring>
#include <thread>
#include <vector>
#include "json.hpp"

using json = nlohmann::json;
namespace fs = std::filesystem;
HWND windowHandle{};
ICoreWebView2Controller* controller{};
ICoreWebView2* webview{};
fs::path root, dataPath;
bool testing=false, pip=false, full=false,immersiveView=false,sizeFitPending=false,sizeHeld=false,lifecyclePreview=false,firstRun=true;
// While the user drags a window edge the page is re-laid out at most every 50 ms (each relayout of a long feed is costly);
// the header follows every step and the page catches up to the final size when the drag ends.
bool sizeMoving=false;ULONGLONG lastSizeFit=0;
// Test builds note how a drag felt: how often the size changed, the longest wait between changes, time spent fitting.
struct DragStats{int sizes=0,fits=0;double maxGap=0,fitTotal=0,fitMax=0;LARGE_INTEGER last{};}dragStats;
double perfMs(){static LARGE_INTEGER f{};if(!f.QuadPart)QueryPerformanceFrequency(&f);LARGE_INTEGER n{};QueryPerformanceCounter(&n);return n.QuadPart*1000.0/f.QuadPart;}
std::wstring lastClipboardVideo,startupTarget;bool closePending=false,trayExitRequested=false;
bool headerBrandShown=false,categoryVisible=false;int navigationVisible=0;std::string headerRoute;
bool surfaceWaiting=false,surfaceCommitted=false,surfaceDark=true;ULONGLONG surfaceStart{};
bool memoryPressure=false;
RECT savedRect{},closeRect{};
// The window's restored size and position (workspace coordinates, as GetWindowPlacement reports them) and whether it was maximized.
json windowState=json::object(),localeRoutes=json::array(),pluginData=json::object();bool windowRemembered=false;
constexpr UINT trayMessage=WM_APP+71;
NOTIFYICONDATAW trayIcon{};bool trayReady=false,bossHotkeyHidden=false;
UINT taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
void execute(const std::string&);
// Results the client's own interface waits for (settings, account menu) go to the header layer as well as the page.
void executeEverywhere(const std::string&);
void lightenSettings(ICoreWebView2Settings* settings);
// 开发者模式：设置里连点版本号打开；开发者工具、F12 和日志查看只在它开着（或测试模式）时可用
bool devMode();void applyDevTools();
void trayMemory(bool hidden);
void restoreFromTray(){trayMemory(false);if(closePending)SetWindowPos(windowHandle,nullptr,closeRect.left,closeRect.top,closeRect.right-closeRect.left,closeRect.bottom-closeRect.top,SWP_NOZORDER|SWP_NOACTIVATE);closePending=false;trayExitRequested=false;execute("window.BiliSpace?.restoreFromTray()");ShowWindow(windowHandle,IsIconic(windowHandle)?SW_RESTORE:SW_SHOW);if(bossHotkeyHidden){bossHotkeyHidden=false;ShowOwnedPopups(windowHandle,TRUE);}SetForegroundWindow(windowHandle);}
void installTray(){
    trayIcon={};trayIcon.cbSize=sizeof(trayIcon);trayIcon.hWnd=windowHandle;trayIcon.uID=1;
    trayIcon.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;trayIcon.uCallbackMessage=trayMessage;
    trayIcon.hIcon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1));
    lstrcpynW(trayIcon.szTip,L"Bili-Space · 双击打开",128);
    trayReady=Shell_NotifyIconW(NIM_ADD,&trayIcon)!=FALSE;
}

std::wstring injectionId;
bool injectionPending=false, injectionDirty=false;
json config, gm, searchHistory=json::array();
bool save();
void copyVideoLink(const std::string& value);void copyShareText();void fetchNews();void offerLastCrash();
bool externalWebUrl(const std::wstring& uri);
HANDLE proxyProcess{},proxyJob{};int proxyPort{},proxyControlPort{};std::string proxyStatus="代理已关闭",proxySecret;
bool proxyEnabled=false,proxyRunning=false;

std::wstring wide(const std::string& value) {
    if(value.empty()) return {};
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),nullptr,0);
    std::wstring s(n,0); if(n) MultiByteToWideChar(CP_UTF8,0,value.data(),int(value.size()),s.data(),n); return s;
}
std::string utf8(const std::wstring& s) {
    int n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);
    std::string v(n,0); if(n) WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),v.data(),n,nullptr,nullptr); return v;
}
std::string read(const fs::path& path) {std::ifstream f(path,std::ios::binary); return {std::istreambuf_iterator<char>(f),{}};}
// Lines in the first minute carry the time since launch, which is what startup work is measured by.
const ULONGLONG launched=GetTickCount64();
std::atomic<const char*> crashMilestone{"process entry"},headerCrashMilestone{"not created"};
void markCrashMilestone(const char* stage){crashMilestone.store(stage,std::memory_order_relaxed);}
void log(const std::string& line) {const auto since=GetTickCount64()-launched;static bool trimmed=false;if(!trimmed){trimmed=true;try{const auto file=dataPath/L"runtime.log";std::error_code ec;if(fs::exists(file,ec)&&fs::file_size(file,ec)>1024*1024){auto text=read(file);text=text.substr(text.size()-256*1024);auto at=text.find('\n');if(at!=std::string::npos)text=text.substr(at+1);std::ofstream(file,std::ios::binary|std::ios::trunc)<<"(older lines trimmed)\n"<<text;}}catch(...){}}SYSTEMTIME st{};GetLocalTime(&st);char stamp[32];snprintf(stamp,sizeof stamp,"%02u-%02u %02u:%02u:%02u ",st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond);std::ofstream f(dataPath/L"runtime.log",std::ios::app);if(f)f<<stamp<<(since<60000?"[+"+std::to_string(since)+"ms] ":std::string{})<<line<<'\n';else{std::ofstream fallback(root/L"runtime-fallback.log",std::ios::app);fallback<<line<<'\n';} }

// Chromium PartitionAlloc raises this exception with the requested allocation size and, when available,
// the Windows commit limit and available commit at the point of failure.
constexpr DWORD chromiumOutOfMemory=0xE0000008;
std::wstring crashLogPath;
std::string windowsDescription();
void writeCrash(const char* what) noexcept{
    const auto* stage=crashMilestone.load(std::memory_order_relaxed);
    const auto elapsed=GetTickCount64()-launched;
    char line[1024]{};
    const int length=snprintf(line,sizeof line,"CRASH %.650s stage=%s header_stage=%s version=%s uptime_ms=%llu pid=%lu tid=%lu\n",what,stage,headerCrashMilestone.load(std::memory_order_relaxed),appVersion,elapsed,
        static_cast<unsigned long>(GetCurrentProcessId()),static_cast<unsigned long>(GetCurrentThreadId()));
    // Write the primary record without allocating on the CRT heap, even if JSON serialization later fails.
    if(length>0&&!crashLogPath.empty()){
        HANDLE file=CreateFileW(crashLogPath.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file!=INVALID_HANDLE_VALUE){DWORD written{};WriteFile(file,line,DWORD(std::min<size_t>(length,sizeof line-1)),&written,nullptr);CloseHandle(file);}
    }
    try{
        std::ofstream f(dataPath/L"last-crash.json",std::ios::trunc);
        if(f){
            char details[768]{};
            snprintf(details,sizeof details,"%.650s (header_stage=%s uptime_ms=%llu)",what,headerCrashMilestone.load(std::memory_order_relaxed),elapsed);
            f<<json{{"what",details},{"stage",stage},{"version",appVersion},{"os",windowsDescription()},{"time",(long long)time(nullptr)}}.dump(-1,' ',false,json::error_handler_t::replace);
        }
    }catch(...){}
}
LONG WINAPI crashFilter(EXCEPTION_POINTERS* e){
    const auto* record=e?e->ExceptionRecord:nullptr;
    const DWORD code=record?record->ExceptionCode:0;
    const void* at=record?record->ExceptionAddress:nullptr;
    HMODULE module{};wchar_t path[MAX_PATH]{};
    if(at) GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(at),&module);
    if(module)GetModuleFileNameW(module,path,MAX_PATH);
    path[MAX_PATH-1]=0;
    const wchar_t* name=path;
    for(auto p=path;*p;++p)if(*p==L'\\'||*p==L'/')name=p+1;
    char moduleName[4*MAX_PATH]{};
    WideCharToMultiByte(CP_UTF8,0,name,-1,moduleName,sizeof moduleName,nullptr,nullptr);
    char text[650]{};
    snprintf(text,sizeof text,"exception 0x%08lX at %.280s+0x%llX",static_cast<unsigned long>(code),moduleName[0]?moduleName:"?",
        static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(at)-reinterpret_cast<uintptr_t>(module)));
    if(record&&code==chromiumOutOfMemory){
        constexpr auto unavailable=ULONG_PTR(-1);
        const char* keys[]={"requested_bytes","commit_limit_bytes","commit_available_bytes"};
        for(DWORD i=0;i<std::min<DWORD>(record->NumberParameters,3);++i){
            if(record->ExceptionInformation[i]==unavailable)continue;
            const auto used=strlen(text);
            snprintf(text+used,sizeof text-used," %s=%llu",keys[i],static_cast<unsigned long long>(record->ExceptionInformation[i]));
        }
    }
    writeCrash(text);
    return EXCEPTION_CONTINUE_SEARCH;
}
void installCrashRecorder(){
    crashLogPath=(dataPath/L"runtime.log").wstring();
    SetUnhandledExceptionFilter(crashFilter);
    std::set_terminate([]{
        try{if(auto p=std::current_exception())std::rethrow_exception(p);}
        catch(const std::exception& x){char what[320]{};snprintf(what,sizeof what,"terminate: %.300s",x.what());writeCrash(what);std::abort();}
        catch(...){}
        writeCrash("terminate");std::abort();
    });
}
void execute(const std::string& s) {if(webview) webview->ExecuteScript(wide(s).c_str(),nullptr);}
void pushNavigationState(){if(!webview)return;BOOL back{},forward{};webview->get_CanGoBack(&back);webview->get_CanGoForward(&forward);execute("window.__bsAcceptNavigationState?.("+json{{"back",bool(back)},{"forward",bool(forward)},{"visible",navigationVisible},{"categoryVisible",categoryVisible},{"route",headerRoute}}.dump()+")");}

#include "windows_media.hpp"
int freePort(){SOCKET s=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);if(s==INVALID_SOCKET)return 0;sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);if(bind(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))){closesocket(s);return 0;}int size=sizeof(a);getsockname(s,reinterpret_cast<sockaddr*>(&a),&size);int p=ntohs(a.sin_port);closesocket(s);return p;}
void stopProxy(){proxyRunning=false;if(proxyJob){CloseHandle(proxyJob);proxyJob=nullptr;}if(proxyProcess){WaitForSingleObject(proxyProcess,3000);CloseHandle(proxyProcess);proxyProcess=nullptr;}}

/* Blocking loopback call to the bundled core; the control port is bound to 127.0.0.1 only. */
std::string coreApi(const std::wstring& verb,const std::wstring& path,const std::string& body={}){
    if(!proxyRunning||!proxyControlPort||proxySecret.empty())return {};
    auto session=WinHttpOpen(L"BetterBiliSpace/1",WINHTTP_ACCESS_TYPE_NO_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(!session)return {};
    WinHttpSetTimeouts(session,600,600,1500,1500);
    auto connection=WinHttpConnect(session,L"127.0.0.1",INTERNET_PORT(proxyControlPort),0);
    auto request=connection?WinHttpOpenRequest(connection,verb.c_str(),path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,0):nullptr;
    std::string out;
    if(request){
        auto headers=wide("Authorization: Bearer "+proxySecret+"\r\nContent-Type: application/json\r\n");
        void* payload=body.empty()?nullptr:(void*)body.data();
        if(WinHttpSendRequest(request,headers.c_str(),DWORD(-1),payload,DWORD(body.size()),DWORD(body.size()),0)&&WinHttpReceiveResponse(request,nullptr)){
            DWORD code{},size=sizeof(code);if(!WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&code,&size,nullptr)||code<200||code>=300){WinHttpCloseHandle(request);WinHttpCloseHandle(connection);WinHttpCloseHandle(session);return {}; }
            DWORD available=0;
            while(WinHttpQueryDataAvailable(request,&available)&&available){
                std::string chunk(available,0);DWORD got=0;
                if(!WinHttpReadData(request,chunk.data(),available,&got)||!got)break;
                out.append(chunk.data(),got);
            }
            if(out.empty())out="{}";
        }
    }
    if(request)WinHttpCloseHandle(request);if(connection)WinHttpCloseHandle(connection);WinHttpCloseHandle(session);
    return out;
}
json proxyState(){
    json nodes=json::array(),current=json();
    if(proxyRunning){
        try{auto info=json::parse(coreApi(L"GET",L"/proxies/CLIENT"));for(auto& name:info.value("all",json::array()))nodes.push_back(name);current=info.value("now",json());}catch(...){}
    }
    return {{"enabled",proxyEnabled},{"running",proxyRunning},{"message",proxyStatus},{"port",proxyPort},{"node",current},{"nodes",nodes}};
}
void pushProxy(){executeEverywhere("window.BiliSpace?.proxyState("+proxyState().dump()+")");}

json proxyConfig(){
    auto source=dataPath/L"mihomo/proxy-source.yaml";
    json rules=json::array({"DOMAIN-SUFFIX,bilibili.com,CLIENT","DOMAIN-SUFFIX,bilivideo.com,CLIENT","DOMAIN-SUFFIX,bilivideo.cn,CLIENT","DOMAIN-SUFFIX,hdslb.com,CLIENT","DOMAIN-SUFFIX,biliimg.com,CLIENT","DOMAIN-SUFFIX,biliapi.net,CLIENT","DOMAIN-SUFFIX,bilibili.tv,CLIENT"});
    rules.push_back(config.value("proxyAll",false)?"MATCH,CLIENT":"MATCH,DIRECT");
    return {{"mixed-port",proxyPort},{"allow-lan",false},{"bind-address","127.0.0.1"},{"mode","rule"},{"log-level","warning"},{"ipv6",false},{"external-controller","127.0.0.1:"+std::to_string(proxyControlPort)},{"secret",proxySecret},{"tun",{{"enable",false}}},{"dns",{{"enable",false}}},{"profile",{{"store-selected",true}}},{"proxy-providers",{{"Imported",{{"type","file"},{"path",utf8(source.wstring())},{"health-check",{{"enable",false}}}}}}},{"proxy-groups",json::array({{{"name","CLIENT"},{"type","select"},{"use",json::array({"Imported"})}}})},{"rules",rules}};
}
bool startProxy(){
    if(!proxyEnabled)return true;
    auto source=dataPath/L"mihomo/proxy-source.yaml";
    if(!fs::exists(source)){proxyStatus="节点配置缺失；未启用代理";return false;}
    proxyPort=freePort();proxyControlPort=freePort();
    if(!proxyPort||!proxyControlPort||proxyPort==proxyControlPort){proxyStatus="无法分配本地端口";return false;}
    GUID id{};wchar_t secret[40]{};if(FAILED(CoCreateGuid(&id))||!StringFromGUID2(id,secret,40)){proxyStatus="无法生成控制口令";return false;}proxySecret=utf8(secret);
    fs::create_directories(dataPath/L"mihomo");auto path=dataPath/L"mihomo/client.json";{std::ofstream f(path);f<<proxyConfig().dump(2);}
    std::wstring cmd=L"\""+(root/L"runtime/mihomo.exe").wstring()+L"\" -d \""+(dataPath/L"mihomo").wstring()+L"\" -f \""+path.wstring()+L"\"";
    STARTUPINFOW si{sizeof(si)};si.dwFlags=STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;PROCESS_INFORMATION pi{};
    if(!CreateProcessW(nullptr,cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW|CREATE_SUSPENDED,nullptr,root.c_str(),&si,&pi)){proxyStatus="代理内核启动失败";return false;}
    proxyProcess=pi.hProcess;proxyJob=CreateJobObjectW(nullptr,nullptr);JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};limit.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if(!proxyJob||!SetInformationJobObject(proxyJob,JobObjectExtendedLimitInformation,&limit,sizeof(limit))||!AssignProcessToJobObject(proxyJob,proxyProcess)){TerminateProcess(proxyProcess,1);CloseHandle(pi.hThread);stopProxy();proxyStatus="无法管理代理进程";return false;}
    ResumeThread(pi.hThread);CloseHandle(pi.hThread);
    auto session=WinHttpOpen(L"BetterBiliSpace/1",WINHTTP_ACCESS_TYPE_NO_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(session)WinHttpSetTimeouts(session,300,300,300,300);bool ready=false;
    for(int i=0;i<40&&!ready;i++){
        if(WaitForSingleObject(proxyProcess,0)==WAIT_OBJECT_0)break;
        auto connection=session?WinHttpConnect(session,L"127.0.0.1",INTERNET_PORT(proxyControlPort),0):nullptr;
        auto request=connection?WinHttpOpenRequest(connection,L"GET",L"/version",nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,0):nullptr;
        auto auth=wide("Authorization: Bearer "+proxySecret+"\r\n");DWORD code{},n=sizeof(code);
        if(request&&WinHttpSendRequest(request,auth.c_str(),DWORD(-1),nullptr,0,0,0)&&WinHttpReceiveResponse(request,nullptr)&&WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&code,&n,nullptr))ready=code==200;
        if(request)WinHttpCloseHandle(request);if(connection)WinHttpCloseHandle(connection);if(!ready)Sleep(100);
    }
    if(session)WinHttpCloseHandle(session);
    if(!ready){stopProxy();proxyStatus="代理内核未就绪（节点配置无效？）";return false;}
    proxyRunning=true;
    auto wanted=config.value("proxyNode",std::string{});
    if(!wanted.empty())coreApi(L"PUT",L"/proxies/CLIENT",json({{"name",wanted}}).dump());
    proxyStatus="代理运行中 · 仅本客户端 · 出口端口 "+std::to_string(proxyPort);log(proxyStatus);return true;
}
void relaunch(const std::string& resume){
    wchar_t exe[32768];GetModuleFileNameW(nullptr,exe,32768);
    std::wstring cmd=L"\""+std::wstring(exe)+L"\" "+(testing?L"--test ":L"");
    if(!resume.empty()&&resume.size()<=4096&&resume.find_first_of("\"\r\n")==std::string::npos&&resume.rfind("https://",0)==0)cmd+=L"--resume=\""+wide(resume)+L"\" ";
    cmd+=L"--wait-parent="+std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW si{sizeof(si)};si.dwFlags=STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;PROCESS_INFORMATION pi{};
    if(CreateProcessW(nullptr,cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,root.c_str(),&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);DestroyWindow(windowHandle);}
}
void proxyAction(const std::string& action,const std::string& value,const std::string& resume){
    auto source=dataPath/L"mihomo/proxy-source.yaml";fs::create_directories(dataPath/L"mihomo");
    if(action=="enable"||action=="disable"){
        fs::remove(dataPath/L"proxy-enabled");
        config["proxy"]=(action=="enable");
        if(action=="enable"&&!fs::exists(source)){
            auto bundled=root/L"runtime/free-candidates.yaml";
            if(fs::exists(bundled))fs::copy_file(bundled,source,fs::copy_options::overwrite_existing);
        }
        save();
        proxyStatus=action=="enable"?"正在重启客户端以启用代理…":"正在重启客户端以关闭代理…";
        pushProxy();relaunch(resume);return;
    }
    if(action=="import"){
        wchar_t file[32768]{};OPENFILENAMEW ofn{sizeof(ofn)};ofn.hwndOwner=windowHandle;ofn.lpstrFile=file;ofn.nMaxFile=32768;ofn.lpstrFilter=L"Clash 配置 (*.yaml;*.yml;*.json)\0*.yaml;*.yml;*.json\0";ofn.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST;
        if(!GetOpenFileNameW(&ofn))return;
        if(fs::file_size(file)>4*1024*1024){MessageBoxW(windowHandle,L"配置不得超过 4MB。",L"未导入",MB_OK);return;}
        fs::copy_file(file,source,fs::copy_options::overwrite_existing);
        config["proxy"]=true;save();proxyStatus="配置已导入，正在重启…";pushProxy();relaunch(resume);return;
    }
    if(action=="free"){
        auto bundled=root/L"runtime/free-candidates.yaml";
        if(!fs::exists(bundled)){proxyStatus="内置免费节点缺失";executeEverywhere("window.BiliSpace?.proxyToast("+json(proxyStatus).dump()+")");return;}
        fs::copy_file(bundled,source,fs::copy_options::overwrite_existing);
        config["proxy"]=true;config["proxyNode"]=std::string{};save();
        proxyStatus="已切换到内置免费节点，正在重启…";pushProxy();relaunch(resume);return;
    }
    if(action=="select"&&!value.empty()){
        auto reply=coreApi(L"PUT",L"/proxies/CLIENT",json({{"name",value}}).dump());
        if(!reply.empty()){config["proxyNode"]=value;save();}
        proxyStatus=reply.empty()?"切换节点失败：代理未运行":"已切换节点";
    }
    if(action=="reload"&&proxyRunning){
        auto path=dataPath/L"mihomo/client.json";{std::ofstream f(path);f<<proxyConfig().dump(2);}
        auto reply=coreApi(L"PUT",L"/configs?force=true",json({{"path",utf8(path.wstring())}}).dump());
        proxyStatus=reply.empty()?"分流方式将在下次启动生效":"分流方式已更新";
    }
    if(action=="nodes"){pushProxy();return;}
    if(action=="restart"){relaunch(resume);return;}
    pushProxy();
}

/* ---------- Built-in streaming downloader; no external process or user cookies ---------- */
constexpr UINT downloadReplyMessage=WM_APP+80;
struct DownloadReply{bool ok;std::string message;};
std::atomic<bool> downloadBusy{false},downloadCancelRequested{false},downloadPeerFailed{false};
std::mutex downloadCommitMutex;bool downloadCommitted=false;
void checkDownloadCancelled(){if(downloadCancelRequested.load())throw std::runtime_error("已取消下载");if(downloadPeerFailed.load())throw std::runtime_error("另一条媒体轨下载失败");}
void finishDownload(bool ok,const std::string& message){auto* reply=new DownloadReply{ok,message};if(!PostMessageW(windowHandle,downloadReplyMessage,0,reinterpret_cast<LPARAM>(reply)))delete reply;}
bool downloadMediaUrl(const std::wstring& url){
#ifdef BILI_DOWNLOAD_TEST
    if(url.rfind(L"http://127.0.0.1:",0)==0)return true;
#endif
    if(url.empty()||url.size()>8192||url.find_first_of(L"\r\n\t ")!=std::wstring::npos||url.find(L'\0')!=std::wstring::npos||url.find(L'#')!=std::wstring::npos)return false;
    URL_COMPONENTS parts{sizeof(parts)};parts.dwHostNameLength=DWORD(-1);parts.dwUserNameLength=DWORD(-1);parts.dwPasswordLength=DWORD(-1);
    if(!WinHttpCrackUrl(url.c_str(),DWORD(url.size()),0,&parts)||parts.nScheme!=INTERNET_SCHEME_HTTPS||parts.dwUserNameLength||parts.dwPasswordLength||!parts.nPort)return false;
    std::wstring host(parts.lpszHostName,parts.dwHostNameLength);std::transform(host.begin(),host.end(),host.begin(),::towlower);
    for(const std::wstring domain:{L"bilivideo.com",L"bilivideo.cn",L"hdslb.com"})if(host==domain||(host.size()>domain.size()&&host.ends_with(L"."+domain)))return true;
    return host==L"upos-hz-mirrorakam.akamaized.net";
}
struct TransferProgress{
    std::mutex reportMutex;
    std::atomic<unsigned long long> received[2]{},expected[2]{},resumed[2]{};std::atomic<ULONGLONG> last{};ULONGLONG started=GetTickCount64();int tracks=1;
    void report(bool force=false){
        std::lock_guard<std::mutex> lock(reportMutex);
        auto now=GetTickCount64(),previous=last.load();if(!force&&(now-previous<250||!last.compare_exchange_strong(previous,now)))return;if(force)last=now;
        unsigned long long bytes=0,total=0,reused=0;bool known=true;for(int i=0;i<tracks;i++){bytes+=received[i].load();reused+=resumed[i].load();auto size=expected[i].load();total+=size;known=known&&size>0;}
        double speed=(bytes>=reused?bytes-reused:0)*1000./std::max<ULONGLONG>(1,now-started);json data={{"bytes",bytes},{"total",known?json(total):json(nullptr)},{"bytesPerSecond",speed},{"percent",known?json(std::min(100.,bytes*100./total)):json(nullptr)},{"etaSeconds",known&&speed>0?json(std::max(0.,double(total)-double(bytes))/speed):json(nullptr)}};
        auto* reply=new DownloadReply{true,data.dump()};if(!PostMessageW(windowHandle,downloadReplyMessage,2,reinterpret_cast<LPARAM>(reply)))delete reply;
    }
};
struct DownloadIo{
    HANDLE done=CreateEventW(nullptr,FALSE,FALSE,nullptr),closed=CreateEventW(nullptr,TRUE,FALSE,nullptr);std::atomic<DWORD> status{},error{},bytes{};
    ~DownloadIo(){if(done)CloseHandle(done);if(closed)CloseHandle(closed);}
};
void CALLBACK downloadIoCallback(HINTERNET,DWORD_PTR context,DWORD status,void* info,DWORD length){
    if(!context)return;auto* io=reinterpret_cast<DownloadIo*>(context);
    if(status==WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING){SetEvent(io->closed);return;}
    if(status==WINHTTP_CALLBACK_STATUS_REQUEST_ERROR)io->error=static_cast<WINHTTP_ASYNC_RESULT*>(info)->dwError;
    else if(status==WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE)io->bytes=info&&length>=sizeof(DWORD)?*static_cast<DWORD*>(info):0;
    else if(status==WINHTTP_CALLBACK_STATUS_READ_COMPLETE)io->bytes=length;
    else if(status!=WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE&&status!=WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE)return;
    io->status=status;SetEvent(io->done);
}
#include "download_resume.hpp"

template<class T>struct MediaCom{T* p{};~MediaCom(){if(p)p->Release();}T** out(){return &p;}T* operator->(){return p;}};
void mediaCheck(HRESULT hr){if(FAILED(hr))throw std::runtime_error("本机 MP4 封装失败 (HRESULT "+std::to_string((unsigned long)hr)+")，未覆盖原文件");}
void muxDownloadTracks(const fs::path& video,const fs::path& audio,const fs::path& target){
    mediaCheck(CoInitializeEx(nullptr,COINIT_MULTITHREADED));HRESULT startup=MFStartup(MF_VERSION);if(FAILED(startup)){CoUninitialize();mediaCheck(startup);}
    try{
        MediaCom<IMFAttributes> attr;mediaCheck(MFCreateAttributes(attr.out(),2));mediaCheck(attr->SetUINT32(MF_READWRITE_DISABLE_CONVERTERS,TRUE));
        MediaCom<IMFSourceReader> vr,ar;mediaCheck(MFCreateSourceReaderFromURL(video.c_str(),attr.p,vr.out()));mediaCheck(MFCreateSourceReaderFromURL(audio.c_str(),attr.p,ar.out()));
        mediaCheck(vr->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS,FALSE));mediaCheck(ar->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS,FALSE));
        mediaCheck(vr->SetStreamSelection(MF_SOURCE_READER_FIRST_VIDEO_STREAM,TRUE));mediaCheck(ar->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM,TRUE));
        MediaCom<IMFMediaType> vt,at;mediaCheck(vr->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,0,vt.out()));mediaCheck(ar->GetNativeMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM,0,at.out()));
        GUID vs{},as{};mediaCheck(vt->GetGUID(MF_MT_SUBTYPE,&vs));mediaCheck(at->GetGUID(MF_MT_SUBTYPE,&as));if(vs!=MFVideoFormat_H264||as!=MFAudioFormat_AAC)throw std::runtime_error("当前内置封装仅支持 AVC + AAC，未覆盖原文件");
        mediaCheck(vr->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,nullptr,vt.p));mediaCheck(ar->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM,nullptr,at.p));
        MediaCom<IMFAttributes> options;mediaCheck(MFCreateAttributes(options.out(),1));mediaCheck(options->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING,TRUE));
        MediaCom<IMFSinkWriter> writer;mediaCheck(MFCreateSinkWriterFromURL(target.c_str(),nullptr,options.p,writer.out()));DWORD vi{},ai{};
        mediaCheck(writer->AddStream(vt.p,&vi));mediaCheck(writer->AddStream(at.p,&ai));mediaCheck(writer->SetInputMediaType(vi,vt.p,nullptr));mediaCheck(writer->SetInputMediaType(ai,at.p,nullptr));mediaCheck(writer->BeginWriting());
        struct Track{IMFSourceReader* reader;DWORD source,sink;IMFSample* sample=nullptr;LONGLONG time=0;bool end=false;~Track(){if(sample)sample->Release();}};
        Track v{vr.p,MF_SOURCE_READER_FIRST_VIDEO_STREAM,vi},a{ar.p,MF_SOURCE_READER_FIRST_AUDIO_STREAM,ai};
        auto next=[](Track& t){checkDownloadCancelled();if(t.sample){t.sample->Release();t.sample=nullptr;}while(!t.end&&!t.sample){DWORD flags=0;mediaCheck(t.reader->ReadSample(t.source,0,nullptr,&flags,&t.time,&t.sample));if(flags&MF_SOURCE_READERF_ERROR)throw std::runtime_error("媒体轨读取失败");if(flags&MF_SOURCE_READERF_ENDOFSTREAM)t.end=true;if(flags&MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)throw std::runtime_error("媒体轨编码发生变化");}};
        next(v);next(a);unsigned long long nv=0,na=0;while(v.sample||a.sample){Track& t=!a.sample||(v.sample&&v.time<=a.time)?v:a;mediaCheck(writer->WriteSample(t.sink,t.sample));if(&t==&v)nv++;else na++;next(t);}
        if(!nv||!na)throw std::runtime_error("缺少有效音视频轨，未保存无声文件");checkDownloadCancelled();mediaCheck(writer->Finalize());checkDownloadCancelled();
    }catch(...){MFShutdown();CoUninitialize();throw;}MFShutdown();CoUninitialize();
}
void downloadPhase(const std::string& text){auto* reply=new DownloadReply{true,text};if(!PostMessageW(windowHandle,downloadReplyMessage,1,reinterpret_cast<LPARAM>(reply)))delete reply;}
struct DownloadWorkerOwner{std::thread thread;~DownloadWorkerOwner(){downloadCancelRequested=true;if(thread.joinable())thread.join();}} downloadWorkerOwner;
std::string downloadPlanIdentity(const std::wstring& url,const std::wstring& audio,const std::string& identity={}){return identity.empty()?downloadResourceIdentity(url)+":"+(audio.empty()?"single":downloadResourceIdentity(audio)):identity;}
fs::path downloadPartBase(const fs::path& target,const std::string& identity){auto p=target;p+=L".bs-part-"+wide(downloadDigest(identity).substr(0,20));return p;}
void clearDownloadPlanParts(const fs::path& target,const std::string& identity){auto base=downloadPartBase(target,identity);for(auto suffix:{L".video.mp4",L".audio.mp4",L".mux.mp4"}){auto p=base;p+=suffix;removeDownloadTrackArtifacts(p);}}
void runDownloadPlan(std::wstring url,std::wstring audio,fs::path target,std::string identity={},int configured=8){
    identity=downloadPlanIdentity(url,audio,identity);auto base=downloadPartBase(target,identity);auto video=base;video+=L".video.mp4";auto sound=base;sound+=L".audio.mp4";auto mux=base;mux+=L".mux.mp4";bool ok=false;std::string error;
    {std::lock_guard<std::mutex> lock(downloadCommitMutex);downloadCommitted=false;downloadPeerFailed=false;}
    TransferProgress progress;progress.tracks=audio.empty()?1:2;const int connections=audio.empty()?configured:std::max(1,configured/2);
    try{
        if(fs::exists(target))throw std::runtime_error("目标文件已存在，未覆盖；请另选文件名");
        if(audio.empty()){downloadPhase("下载中");fetchAcceleratedMediaFile(url,video,&progress,0,identity+":video",connections);}else{
            downloadPhase("下载音视频");std::mutex failureMutex;std::exception_ptr failure;
            auto fetchTrack=[&](const std::wstring& source,const fs::path& file,int track){try{fetchAcceleratedMediaFile(source,file,&progress,track,identity+(track?":audio":":video"),connections);}catch(...){std::lock_guard<std::mutex> lock(failureMutex);if(!failure)failure=std::current_exception();downloadPeerFailed=true;}};
            auto vf=std::async(std::launch::async,[&]{fetchTrack(url,video,0);});auto af=std::async(std::launch::async,[&]{fetchTrack(audio,sound,1);});vf.get();af.get();if(failure)std::rethrow_exception(failure);
            downloadPhase("合并中");std::error_code ec;fs::remove(mux,ec);muxDownloadTracks(video,sound,mux);
        }
        std::lock_guard<std::mutex> lock(downloadCommitMutex);checkDownloadCancelled();auto ready=audio.empty()?video:mux;
        if(!MoveFileExW(ready.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH))throw std::runtime_error("无法保存最终文件，未覆盖原文件");downloadCommitted=true;ok=true;error="已保存 · "+utf8(target.wstring());
    }catch(const std::exception& e){error=downloadCancelRequested?"已暂停，断点已保留":e.what();}
    std::error_code ec;if(ok)clearDownloadPlanParts(target,identity);else fs::remove(mux,ec);downloadBusy=false;finishDownload(ok,error);
}
void launchDownloadWorker(const std::wstring& url,const std::wstring& audio,const fs::path& target,const std::string& identity={}){if(downloadWorkerOwner.thread.joinable())downloadWorkerOwner.thread.join();const int connections=std::clamp(config.value("downloadConnections",256),1,512);downloadWorkerOwner.thread=std::thread([=]{runDownloadPlan(url,audio,target,identity,connections);});}

void runDownload(std::wstring url,fs::path target){runDownloadPlan(url,{},target);}
void saveDownload(const std::string& url,const std::string& title,const std::string& audio){
    if(!downloadMediaUrl(wide(url))||(!audio.empty()&&!downloadMediaUrl(wide(audio)))){executeEverywhere("window.BiliSpace?.downloadResult({ok:false,message:'下载地址不是受支持的 B站媒体地址'})");return;}
    if(downloadBusy.exchange(true)){executeEverywhere("window.BiliSpace?.downloadResult({ok:false,message:'已有下载正在进行'})");return;}
    auto name=wide(title);for(auto& ch:name)if(ch<32||std::wstring(L"<>:\"/\\|?*").find(ch)!=std::wstring::npos)ch=L'_';if(name.size()>100)name.resize(100);if(name.empty())name=L"Bili-video";name+=L".mp4";
    wchar_t file[32768]{};lstrcpynW(file,name.c_str(),32768);OPENFILENAMEW dialog{sizeof(dialog)};dialog.hwndOwner=windowHandle;dialog.lpstrFile=file;dialog.nMaxFile=32768;dialog.lpstrFilter=L"MP4 视频\0*.mp4\0\0";dialog.lpstrDefExt=L"mp4";dialog.lpstrTitle=L"保存视频 · 内置下载器";dialog.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    // Test windows can skip the dialog (scripted README recordings): BILI_SPACE_TEST_DOWNLOAD_DIR names the folder.
    const wchar_t* testDir=testing?_wgetenv(L"BILI_SPACE_TEST_DOWNLOAD_DIR"):nullptr;
    if(testDir&&*testDir)lstrcpynW(file,(fs::path(testDir)/name).c_str(),32768);
    else if(!GetSaveFileNameW(&dialog)){downloadBusy=false;executeEverywhere("window.BiliSpace?.downloadResult({ok:false,message:'已取消保存'})");return;}
    {std::lock_guard<std::mutex> lock(downloadCommitMutex);downloadCancelRequested=false;downloadCommitted=false;}executeEverywhere("window.BiliSpace?.downloadStarted();window.BiliSpace?.downloaderNotice('下载已开始')");launchDownloadWorker(wide(url),wide(audio),fs::path(file));
}
constexpr UINT commentImageReplyMessage=WM_APP+173;
bool saveCommentImageFile(const std::wstring& host,const std::wstring& path,const fs::path& target){
    struct RequestHandles{HINTERNET session{},connection{},request{};~RequestHandles(){if(request)WinHttpCloseHandle(request);if(connection)WinHttpCloseHandle(connection);if(session)WinHttpCloseHandle(session);}} http;
    http.session=WinHttpOpen(L"Bili-Space",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(!http.session)return false;
    WinHttpSetTimeouts(http.session,5000,5000,10000,10000);
    http.connection=WinHttpConnect(http.session,host.c_str(),INTERNET_DEFAULT_HTTPS_PORT,0);
    if(!http.connection)return false;
    http.request=WinHttpOpenRequest(http.connection,L"GET",path.c_str(),nullptr,L"https://www.bilibili.com/",WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE);
    if(!http.request)return false;
    DWORD redirects=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if(!WinHttpSetOption(http.request,WINHTTP_OPTION_REDIRECT_POLICY,&redirects,sizeof(redirects)))return false;
    if(!WinHttpSendRequest(http.request,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0)||!WinHttpReceiveResponse(http.request,nullptr))return false;
    DWORD status=0,size=sizeof(status);
    if(!WinHttpQueryHeaders(http.request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&size,WINHTTP_NO_HEADER_INDEX)||status!=200)return false;
    wchar_t contentType[128]{};size=sizeof(contentType);
    if(!WinHttpQueryHeaders(http.request,WINHTTP_QUERY_CONTENT_TYPE,WINHTTP_HEADER_NAME_BY_INDEX,contentType,&size,WINHTTP_NO_HEADER_INDEX)||_wcsnicmp(contentType,L"image/",6)!=0)return false;
    GUID id{};wchar_t suffix[40]{};
    if(FAILED(CoCreateGuid(&id))||!StringFromGUID2(id,suffix,40))return false;
    auto temporary=target.parent_path()/(std::wstring(L".bs-image-")+suffix+L".tmp");
    HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    char buffer[16384];DWORD count=0,written=0;size_t total=0;bool complete=false;
    while(WinHttpReadData(http.request,buffer,sizeof(buffer),&count)){
        if(!count){complete=total>0;break;}
        total+=count;
        if(total>64u*1024*1024||!WriteFile(file,buffer,count,&written,nullptr)||written!=count)break;
    }
    CloseHandle(file);
    if(complete&&MoveFileExW(temporary.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
    DeleteFileW(temporary.c_str());return false;
}
void saveCommentImage(const std::string& url){
    if(url.size()>2048)return;
    static const std::regex allowed(R"(^https://(i[0-9]+\.hdslb\.com)(/bfs/(?:new_dyn|album|comment)/[A-Za-z0-9_./-]+\.(?:avif|webp|jpe?g|png|gif|bmp))$)",std::regex::icase);
    std::smatch match;if(!std::regex_match(url,match,allowed))return;
    const auto host=wide(match[1].str()),path=wide(match[2].str());
    const auto extension=path.substr(path.rfind(L'.')+1);
    auto name=path.substr(path.rfind(L'/')+1);if(name.size()>120)name=L"Bili-comment-image."+extension;
    wchar_t file[32768]{};lstrcpynW(file,name.c_str(),32768);
    OPENFILENAMEW dialog{sizeof(dialog)};dialog.hwndOwner=windowHandle;dialog.lpstrFile=file;dialog.nMaxFile=32768;
    dialog.lpstrTitle=L"保存评论图片";dialog.lpstrDefExt=extension.c_str();dialog.lpstrFilter=L"图片\0*.avif;*.webp;*.jpg;*.jpeg;*.png;*.gif;*.bmp\0所有文件\0*.*\0\0";
    dialog.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    if(!GetSaveFileNameW(&dialog))return;
    const fs::path target(file);const HWND hwnd=windowHandle;
    std::thread([host,path,target,hwnd]{
        bool ok=false;try{ok=saveCommentImageFile(host,path,target);}catch(...){}
        PostMessageW(hwnd,commentImageReplyMessage,ok,0);
    }).detach();
}

void cancelDownload(){std::lock_guard<std::mutex> lock(downloadCommitMutex);if(downloadBusy&&!downloadCommitted)downloadCancelRequested=true;}
void pushDownloaderState(){executeEverywhere("window.BiliSpace?.downloaderStatus({installed:true,mcp:false,running:false,message:'下载器就绪'})");}

#include "download_queue.hpp"

template<class T, class... Args> class Handler final : public T {    std::atomic<ULONG> refs{1}; std::function<HRESULT(Args...)> fn;
public:
    explicit Handler(std::function<HRESULT(Args...)> f):fn(std::move(f)){}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** p) override {
        if(!p) return E_POINTER; *p=nullptr;
        if(iid==IID_IUnknown||iid==__uuidof(T)){*p=static_cast<T*>(this);AddRef();return S_OK;}return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return ++refs;}
    ULONG STDMETHODCALLTYPE Release() override{auto n=--refs;if(!n) delete this;return n;}
    HRESULT STDMETHODCALLTYPE Invoke(Args... args) override {return fn(args...);}
};
template<class T, class... Args, class F> T* callback(F fn){return new Handler<T,Args...>(std::move(fn));}

void watchWebViewProcessFailure(ICoreWebView2* view,const char* layer){
    auto failed=callback<ICoreWebView2ProcessFailedEventHandler,ICoreWebView2*,ICoreWebView2ProcessFailedEventArgs*>([layer](ICoreWebView2*,auto args){
        COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
        int kindValue=SUCCEEDED(args->get_ProcessFailedKind(&kind))?int(kind):-1;
        ICoreWebView2ProcessFailedEventArgs2* details{};
        char exitDetails[112]{};
        if(SUCCEEDED(args->QueryInterface(__uuidof(ICoreWebView2ProcessFailedEventArgs2),reinterpret_cast<void**>(&details)))&&details){
            COREWEBVIEW2_PROCESS_FAILED_REASON reason{};
            const int reasonValue=SUCCEEDED(details->get_Reason(&reason))?int(reason):-1;
            const char* reasonText=reasonValue==COREWEBVIEW2_PROCESS_FAILED_REASON_OUT_OF_MEMORY?" (out of memory)":"";
            int exitCode{};
            if(SUCCEEDED(details->get_ExitCode(&exitCode)))
                snprintf(exitDetails,sizeof exitDetails," reason=%d%s exit=0x%08X",reasonValue,reasonText,static_cast<unsigned>(exitCode));
            else snprintf(exitDetails,sizeof exitDetails," reason=%d%s",reasonValue,reasonText);
            details->Release();
        }
        char text[192]{};
        snprintf(text,sizeof text,"WebView2 process failure layer=%s kind=%d%s",layer,kindValue,exitDetails);
        log(text);
        return S_OK;
    });
    EventRegistrationToken token{};
    const auto hr=view->add_ProcessFailed(failed,&token);failed->Release();
    if(FAILED(hr))log(std::string("WebView2 process diagnostics unavailable for ")+layer+": "+std::to_string(hr));
}

json defaults(){return {{"sponsorCommunityLookup",false},{"sponsorSelfPromo",false},{"swipeBorderless",true},{"swipeQualityControls",false},{"swipeDataSaver",false},{"avatarFollowList",true},{"devMode",false},{"dockTipSeen",false},{"updateChannel",""},{"theme","dark"},{"accent","#fb7299"},{"progressColor","#fb7299"},{"progressHeight",4},{"progressRadius",6},{"progressAlways",false},{"progressThumb",true},{"showChannels",true},{"hideAds",true},{"slimPages",true},{"btr",true},{"font",true},{"zoom",100},{"volumeBoost",100},{"holdSpeed",200},{"fixedPlaybackSpeed",false},{"accessibleCc",false},{"hdrVideo",true},{"homePreload",false},{"videoDock",true},{"homeBanner",true},{"feedHideLive",false},{"feedHideBangumi",false},{"feedHideCourse",false},{"feedHideManga",false},{"feedOnlyFollow",false},{"feedHideWatched",false},{"watchedBadge",true},{"feedMinPlay",0},{"feedMinDuration",0},{"feedMinFans",0},{"feedBlockUps",json::array()},{"feedBlockWords",json::array()},{"wallpaper",0},{"wallpaperDim",45},{"memorySaver",false},{"taskGroup",false},{"soundBalance",true},{"srMode","off"},{"srScale",2},{"srFps",60},{"closeAction","tray"},{"bossHotkey",false},{"videoLoadingMode","page"},{"clipboardAutoOpen",true},{"experimentalFrost",false},{"experimentalBounce",true},{"wheelInertia",false},{"settingsZoom",100},{"experimentalFullscreenMotion",false},{"onboardingSeen",false},{"whatsNewSeen",""},{"shareSeen",""},{"newsSeen",json::array()},{"language",""},{"languageChosen",false},{"officialVideoStyle",false},{"experimentalControlsV1",false},{"fiMode","off"},{"srModel","auto"},{"fiFps",60},{"fiFlowScale",50},{"trafficLights",false},{"logoAutoHide",true},{"blacklistButtons",true},{"cornerAutoHide",false},{"feedColumns",0},{"feedFixedColumns",0},{"feedMargin","auto"},{"showClock",false},{"videoLinkButton",true},{"videoLinkCompact",false},{"nativePip",false},{"pipDanmaku",true},{"pipDanmakuMinWidth",520},{"headerHome",true},{"headerSwipe",true},{"upNotify",true},{"dynamicCards",true},{"videoCommentsTabs",false},{"saveCommentImages",false},{"commentBlock",true},{"commentBlockUsers",json::array()},{"commentBlockWords",json::array()},{"headerDynamic",true},{"headerHistory",true},{"headerBrand",true},{"headerSearch",true},{"headerFavorites",true},{"headerWatchlater",true},{"clickGui",false},{"searchWidth",0},{"watchlaterOpen","list"},{"headerMessages",true},{"headerUpload",true},{"headerAccount",true},{"headerBack",true},{"autoZoom",true},{"autoZoomTarget",1920},{"downloader",true},{"downloadConnections",256},{"pluginsDisabled",json::array()},{"downloaderPath",""},{"proxy",false},{"proxyAll",false},{"proxyNode",""},{"categoryPreset",0},{"categorySelection",json::array({0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17})}};}
json cleanSearchHistory(const json& values){
    json result=json::array();if(!values.is_array())return result;
    for(const auto& value:values){if(!value.is_string())continue;auto term=value.get<std::string>();if(term.empty()||term.size()>400||term.find_first_of("\r\n\t")!=std::string::npos||term.find('\0')!=std::string::npos)continue;if(std::find(result.begin(),result.end(),value)==result.end())result.push_back(value);if(result.size()>=20)break;}return result;
}
bool save(){
    const auto bytes=json({{"config",config},{"gm",gm},{"searchHistory",searchHistory},{"window",windowState},{"localeRoutes",localeRoutes},{"pluginData",pluginData}}).dump(2);
    if(bytes.size()>MAXDWORD){log("settings write failed: file too large");return false;}
    const auto tmp=dataPath/L"settings.tmp";
    const auto file=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE){log("settings open failed: "+std::to_string(GetLastError()));return false;}
    DWORD written{};
    const auto size=static_cast<DWORD>(bytes.size());
    const bool saved=WriteFile(file,bytes.data(),size,&written,nullptr)&&written==size&&FlushFileBuffers(file);
    CloseHandle(file);
    if(!saved){log("settings write or flush failed");return false;}
    if(!MoveFileExW(tmp.c_str(),(dataPath/L"settings.json").c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        log("settings atomic rename failed: "+std::to_string(GetLastError()));return false;
    }
    return true;
}
bool color(const json& v){ if(!v.is_string())return false;auto s=v.get<std::string>();return s.size()==7&&s[0]=='#'&&s.find_first_not_of("0123456789abcdefABCDEF",1)==std::string::npos; }
void rememberWindow(){
    if(!windowHandle)return;WINDOWPLACEMENT p{sizeof(p)};if(!GetWindowPlacement(windowHandle,&p))return;
    RECT r=p.rcNormalPosition;bool maximized=p.showCmd==SW_SHOWMAXIMIZED||(p.showCmd==SW_SHOWMINIMIZED&&(p.flags&WPF_RESTORETOMAXIMIZED));
    // Fullscreen and picture-in-picture move the window itself; what to restore is the rectangle saved before them.
    if(full||pip){MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromRect(&savedRect,MONITOR_DEFAULTTONEAREST),&mi);r=savedRect;OffsetRect(&r,mi.rcMonitor.left-mi.rcWork.left,mi.rcMonitor.top-mi.rcWork.top);maximized=false;}
    if(r.right-r.left<320||r.bottom-r.top<240)return;
    windowState={{"rect",{r.left,r.top,r.right,r.bottom}},{"maximized",maximized}};windowRemembered=true;save();
}
// Returns whether the last session's window should open maximized; places the hidden window at its last restored rectangle.
bool restoreWindow(){
    auto& r=windowState["rect"];if(!r.is_array()||r.size()!=4)return false;for(auto& v:r)if(!v.is_number_integer())return false;
    RECT rect{r[0].get<LONG>(),r[1].get<LONG>(),r[2].get<LONG>(),r[3].get<LONG>()};if(rect.right-rect.left<320||rect.bottom-rect.top<240)return false;
    // A monitor that is gone (or a rectangle mostly off screen) falls back to the default placement.
    RECT probe{rect.left+40,rect.top+10,rect.right-40,rect.top+60};if(!MonitorFromRect(&probe,MONITOR_DEFAULTTONULL))return false;
    WINDOWPLACEMENT p{sizeof(p)};GetWindowPlacement(windowHandle,&p);p.flags=0;p.showCmd=SW_HIDE;p.rcNormalPosition=rect;SetWindowPlacement(windowHandle,&p);
    return windowState.value("maximized",false);
}
void mergeConfig(const json& next){
    if(!next.is_object())return;
    for(auto& [key,value]:next.items()){
        if(!config.contains(key))continue;
        if(key=="btr")continue; // the thread ripper is locked on
        if(key=="theme"&&value.is_string()&&(value=="dark"||value=="light"||value=="system"))config[key]=value;
        else if((key=="accent"||key=="progressColor")&&color(value))config[key]=value;
        else if(key=="videoLoadingMode"&&value.is_string()&&(value=="page"||value=="video"))config[key]=value;
        else if(key=="closeAction"&&value.is_string()&&(value=="tray"||value=="exit"))config[key]=value;
        else if(key=="srMode"&&value.is_string()&&(value=="off"||value=="performance"||value=="quality"))config[key]=value;
        else if(key=="srModel"&&value.is_string()&&(value=="auto"||value=="anime"||value=="general"))config[key]=value;
        else if(key=="fiMode"&&value.is_string()&&(value=="off"||value=="rife"||value=="blend"))config[key]=value=="blend"?json("rife"):value;
        else if(key=="proxyNode"&&value.is_string()&&value.get<std::string>().size()<=96)config[key]=value;
        else if((key=="whatsNewSeen"||key=="shareSeen")&&value.is_string()&&value.get<std::string>().size()<=24)config[key]=value;
        else if(key=="newsSeen"&&value.is_array()&&value.size()<=100&&std::all_of(value.begin(),value.end(),[](const json& v){return v.is_string()&&v.get<std::string>().size()<=64;}))config[key]=value;
        else if(key=="language"&&value.is_string()&&std::set<std::string>{"","zh-CN","zh-TW","zh-HK","yue","en","ja","ko","es","fr","de","ru","pt-BR","lolcat"}.count(value.get<std::string>()))config[key]=value;
        else if(key=="watchlaterOpen"&&value.is_string()&&(value=="list"||value=="video"))config[key]=value;
        else if(key=="updateChannel"&&value.is_string()&&(value=="stable"||value=="latest"))config[key]=value;
        else if(key=="feedMargin"&&value.is_string()&&(value=="auto"||value=="64"||value=="32"||value=="16"||value=="8"))config[key]=value;
        else if((key=="commentBlockUsers"||key=="commentBlockWords"||key=="feedBlockUps"||key=="feedBlockWords")&&value.is_array()&&value.size()<=300&&std::all_of(value.begin(),value.end(),[](const json& v){if(!v.is_string())return false;const auto t=v.get<std::string>();return !t.empty()&&t.size()<=240&&t.find_first_of("\r\n")==std::string::npos;}))config[key]=value;
        else if(key=="pluginsDisabled"&&value.is_array()&&value.size()<=32){json ids=json::array();for(const auto& item:value)if(item.is_string()){const auto id=item.get<std::string>();if(std::regex_match(id,std::regex(R"([a-z0-9][a-z0-9._-]{0,39})")))ids.push_back(id);if(ids.size()>=32)break;}config[key]=ids;}
        else if(key=="categorySelection"&&value.is_array()&&value.size()<=18){json choices=json::array();for(const auto& v:value)if(v.is_number_integer()&&v.get<int>()>=0&&v.get<int>()<18&&std::find(choices.begin(),choices.end(),v)==choices.end())choices.push_back(v);config[key]=choices;}
        else if(value.is_boolean()&&defaults()[key].is_boolean())config[key]=value;
        else if(value.is_number_integer()){
            int n=value.get<int>();
            if((key=="searchWidth"&&n>=0&&n<=640)||((key=="feedMinPlay"||key=="feedMinFans")&&n>=0&&n<=10000000)||(key=="feedMinDuration"&&n>=0&&n<=3600)||(key=="wallpaper"&&n>=0)||(key=="wallpaperDim"&&n>=0&&n<=90)||((key=="feedColumns"||key=="feedFixedColumns")&&(n==0||(n>=2&&n<=8)))||(key=="downloadConnections"&&n>=1&&n<=512)||(key=="pipDanmakuMinWidth"&&n>=320&&n<=1200)||(key=="volumeBoost"&&n>=100&&n<=200)||(key=="holdSpeed"&&n>=125&&n<=400)||(key=="progressHeight"&&n>=1&&n<=12)||(key=="progressRadius"&&n>=0&&n<=12)||(key=="zoom"&&n>=75&&n<=200)||(key=="settingsZoom"&&n>=80&&n<=160)||(key=="srScale"&&n>=1&&n<=3)||((key=="srFps")&&(n==60||n==120))||(key=="fiFps"&&(n==60||n==120||n==144||n==240))||(key=="fiFlowScale"&&(n==25||n==50||n==100))||(key=="autoZoomTarget"&&n>=1100&&n<=2560)||(key=="categoryPreset"&&n>=0&&n<=9))config[key]=n;
        }
    }
}
void loadSettings(){
    try{
        auto stored=json::parse(read(dataPath/L"settings.json"));
        firstRun=false;
        mergeConfig(stored.value("config",json::object()));
        if(stored.contains("window")&&stored["window"].is_object())windowState=stored["window"];
        if(stored.contains("localeRoutes")&&stored["localeRoutes"].is_array())localeRoutes=stored["localeRoutes"];
        if(stored.contains("pluginData")&&stored["pluginData"].is_object())pluginData=stored["pluginData"];
        if(stored.contains("gm")&&stored["gm"].is_object())gm=stored["gm"];
        searchHistory=cleanSearchHistory(stored.value("searchHistory",json::array()));
    }catch(...){}
}
#include "update_service.hpp"
#include "community44.hpp"
#include "plugins.hpp"
bool trusted(const std::wstring& uri){
    for(auto host:{L"https://www.bilibili.com/",L"https://search.bilibili.com/",L"https://space.bilibili.com/",L"https://live.bilibili.com/",L"https://t.bilibili.com/",L"https://passport.bilibili.com/",L"https://account.bilibili.com/",L"https://message.bilibili.com/",L"https://manga.bilibili.com/"})if(uri.rfind(host,0)==0)return true;
    return uri.rfind(L"https://bili-space.local/",0)==0;
}
#include "accounts50.hpp"
#include "local_shell.hpp"
#include "auth_popup50.hpp"
bool chromeHostEnabled();bool chromeOpenSettings(const std::string& call);void chromePush(const std::wstring& target=L"");void chromePlace();void chromeZoom(double z);void chromeExecute(const wchar_t* js);void chromeShow(bool on);void chromeAcceptConfig();void chromeClose();
// 启动时的本地导航（home_start.hpp）：顶栏层和首页量出来的导航布局
namespace homeStart{void accept(const json& m,const std::wstring& uri);void headerLayout();}
// The page script is rebuilt for every view (home, header, each video); its asset files are read from disk once.
const std::string& assetText(const std::wstring& relative){static std::map<std::wstring,std::string> cache;auto it=cache.find(relative);if(it==cache.end())it=cache.emplace(relative,read(root/relative)).first;return it->second;}
// A secret for this run, put only into the client's own injected script (page scripts cannot read it). Plugin
// messages and the host's plugin calls carry it, so a script on a Bilibili page cannot pose as a plugin.
const std::string& pluginToken(){static const std::string token=[]{unsigned char bytes[16]{};BCryptGenRandom(nullptr,bytes,sizeof(bytes),BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    std::string hex;const char digits[]="0123456789abcdef";for(auto b:bytes){hex+=digits[b>>4];hex+=digits[b&15];}return hex;}();return token;}
std::string script(){
    std::string s="(()=>{if(window.top!==window)return; const host=location.hostname;if(!(['www.bilibili.com','search.bilibili.com','space.bilibili.com','live.bilibili.com','t.bilibili.com','passport.bilibili.com','account.bilibili.com','message.bilibili.com','manga.bilibili.com'].includes(host)";
    if(testing)s+="||host==='bili-space.local'";
    s+="))return;\nconst APP_INFO="+appInfo().dump()+";const INITIAL="+config.dump()+";const GM_INITIAL="+gm.dump()+";const RUNTIME="+proxyState().dump()+";const PLUGIN_TOKEN="+json(pluginToken()).dump()+";\n";
    s+="RUNTIME.platform='windows';\n";
    s+="RUNTIME.directVideo=true;\n";
    s+="RUNTIME.memoryPressure="+std::string(memoryPressure?"true":"false")+";\n";
    s+=std::string("RUNTIME.firstRun=")+(firstRun?"true":"false")+";\n";
    s+="RUNTIME.chromeHost="+std::string(chromeHostEnabled()?"true":"false")+";\n";
#ifdef BILI_LEGACY_WIN7
    s+="RUNTIME.legacyWin7=true;\n";
#endif
    s+="RUNTIME.testing="+std::string(testing?"true":"false")+";\n";
    s+=R"JS((()=>{const dark=INITIAL.theme==='dark'||(INITIAL.theme==='system'&&matchMedia('(prefers-color-scheme: dark)').matches);const paint=()=>{if(location.pathname==='/__bili_space_chrome__')return true;if(!document.documentElement)return false;document.documentElement.style.setProperty('background-color',dark?'#161618':'#fafafa','important');const style=document.createElement('style');style.id='bs-navigation-surface';style.textContent='html,body'+(location.hostname==='space.bilibili.com'?'':',#app')+'{background-color:'+(dark?'#161618':'#fafafa')+'!important}';document.documentElement.append(style);return true;};if(!paint()){const observer=new MutationObserver(()=>{if(paint())observer.disconnect();});observer.observe(document,{childList:true,subtree:true});}window.__bsPaintReady=()=>setTimeout(()=>{if(document.documentElement&&chrome?.webview){getComputedStyle(document.documentElement).backgroundColor;chrome.webview.postMessage({type:'surface-ready'});}},32);if(RUNTIME.chromeHost&&location.pathname!=='/__bili_space_chrome__')document.addEventListener('playing',e=>{if(e.target instanceof HTMLMediaElement&&!window.__bsEarlyPlay){window.__bsEarlyPlay=true;window.__bsPaintReady();}},true);if(RUNTIME.testing){window.__bsSurfaceSamples=[];const sample=()=>{if(document.documentElement)window.__bsSurfaceSamples.push(getComputedStyle(document.documentElement).backgroundColor);if(window.__bsSurfaceSamples.length<12)requestAnimationFrame(sample);};requestAnimationFrame(sample);}})();)JS";
    auto settings=assetText(L"assets/settings.svg"), sparkles=assetText(L"assets/sparkles.svg");
    s+="const ICON_SETTINGS="+json(settings).dump()+", ICON_SPARKLES="+json(sparkles).dump()+", ICON_MESSAGE="+json(assetText(L"assets/message-square-more.svg")).dump()+";\n";
    s+="const ICON_FRAMES="+json(assetText(L"assets/frame-interpolation.svg")).dump()+";\n";
    s+=assetText(L"assets/bridge.js");
    // The thread ripper only works where a player lives (its settings dialog opens from the header view); other pages
    // skip its document-start hooks on every request.
    s+=R"JS(
if(INITIAL.btr&&(location.pathname==='/__bili_space_chrome__'||host==='live.bilibili.com'||/^\/(?:zh-Hans\/)?(?:video|bangumi\/play|list|medialist|festival|cheese|watchlater)(?:\/|$)/i.test(location.pathname))){(()=>{
)JS"+assetText(L"assets/btr.user.js")+"\n})();}\n";
    // Upstream only executes on bilibili.com; fixture policy tests load it separately.
    s+="if(host==='www.bilibili.com'){(()=>{\n"+assetText(L"assets/blocker.home.user.js")+"\n})();}\n";
    s+=assetText(L"assets/desktop44.js");s+="\n";
    s+=assetText(L"assets/community44.js");s+="\n";
    s+="const PLUGINS="+pluginsRegistry().dump()+";\n";
    s+=assetText(L"assets/plugins.js");s+="\n";
    s+=assetText(L"assets/accounts50.js");s+="\n";
    s+=assetText(L"assets/favorites49.js");s+="\n";
    s+=assetText(L"assets/enhance.js");s+="\n";s+=assetText(L"assets/media-probe.js");return s+"\n})();";
}
bool nativeFullscreenHidesDock();
#include "tabs55.hpp"
#include "extensions.hpp"
#include "taskgroup.hpp"
#include "up_notify.hpp"
void chromeRescript();
void refreshInjection(){
    refreshTabInjections();chromeRescript();ViewScope homeScope(homeTab&&homeTab->view?homeTab->view:webview);
    if(!webview)return;
    if(injectionPending){injectionDirty=true;return;}
    injectionPending=true;injectionDirty=false;
    if(!injectionId.empty())webview->RemoveScriptToExecuteOnDocumentCreated(injectionId.c_str());
    injectionId.clear();
    auto h=callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,HRESULT,LPCWSTR>([](HRESULT hr,LPCWSTR id){injectionPending=false;if(SUCCEEDED(hr)&&id)injectionId=id;else log("injection failed");if(injectionDirty)refreshInjection();return S_OK;});
    webview->AddScriptToExecuteOnDocumentCreated(wide(script()).c_str(),h);h->Release();
}
// 断网时用自己的「网络被抓走啦」页替换 WebView2 自带的错误页；网络恢复（online 事件）或点按钮回到原来的地址。
bool offlineStatus(COREWEBVIEW2_WEB_ERROR_STATUS s){switch(s){case COREWEBVIEW2_WEB_ERROR_STATUS_DISCONNECTED:case COREWEBVIEW2_WEB_ERROR_STATUS_HOST_NAME_NOT_RESOLVED:case COREWEBVIEW2_WEB_ERROR_STATUS_CANNOT_CONNECT:case COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_ABORTED:case COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_RESET:case COREWEBVIEW2_WEB_ERROR_STATUS_TIMEOUT:case COREWEBVIEW2_WEB_ERROR_STATUS_SERVER_UNREACHABLE:return true;default:return false;}}
bool showOfflinePage(ICoreWebView2* view,const std::wstring& failed){
    if(!view||failed.rfind(L"https://",0)!=0||failed.size()>4096)return false;auto html=read(root/L"assets/offline.html");auto at=html.find("__TARGET__");if(html.empty()||at==std::string::npos)return false;
    auto target=json(utf8(failed)).dump();size_t pos=0;while((pos=target.find('<',pos))!=std::string::npos){target.replace(pos,1,"\\u003c");pos+=6;}
    html.replace(at,10,target);return SUCCEEDED(view->NavigateToString(wide(html).c_str()));
}
void setSurface(bool dark){surfaceDark=dark;if(surfaceWaiting)InvalidateRect(windowHandle,nullptr,FALSE);if(!controller)return;ICoreWebView2Controller2* c{};if(SUCCEEDED(controller->QueryInterface(__uuidof(ICoreWebView2Controller2),reinterpret_cast<void**>(&c)))){COREWEBVIEW2_COLOR color{255,BYTE(dark?22:250),BYTE(dark?22:250),BYTE(dark?24:250)};c->put_DefaultBackgroundColor(color);c->Release();}}

// The page zoom the user set by hand, as a factor on top of the client's own zoom; kept across resizes, maximize,
// fullscreen and settings changes instead of being reset by them.
double manualZoom=1,zoomBase=1,zoomApplied=1;
std::string lastConfigOrigin;int lastConfigRevision=0;
bool configDirty=false;
bool closeToTray(){return !trayExitRequested&&config.value("closeAction",std::string("tray"))=="tray";}
constexpr int bossHotkeyId=291;
bool bossHotkeyRegistered=false;
bool syncBossHotkey(){
    const bool enabled=config.value("bossHotkey",false);
    if(enabled==bossHotkeyRegistered)return true;
    if(enabled)bossHotkeyRegistered=RegisterHotKey(windowHandle,bossHotkeyId,MOD_ALT|MOD_NOREPEAT,'Q')!=FALSE;
    else{UnregisterHotKey(windowHandle,bossHotkeyId);bossHotkeyRegistered=false;if(bossHotkeyHidden)restoreFromTray();}
    return bossHotkeyRegistered==enabled;
}
void savePendingConfig(){if(configDirty&&save())configDirty=false;}
void flushConfig(){KillTimer(windowHandle,7772);savePendingConfig();refreshInjection();}
// A Ctrl+wheel step glides from the shown zoom to the new one (ease-out, ~200ms) instead of jumping.
bool zoomDeferred=false,zoomAnimating=false;double zoomFrom=1,zoomTo=1;ULONGLONG zoomStart=0;ICoreWebView2Controller* zoomCtl=nullptr;
// The client's own zoom for the window as it is now, before any zoom the user set by hand. The startup navigation
// (home_start.hpp) compares it with the zoom its recording was made at.
double baseZoom(){
    RECT r{};GetClientRect(windowHandle,&r);
    using Dpi=UINT(WINAPI*)(HWND);
    auto dpi=reinterpret_cast<Dpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
    double scale=dpi?dpi(windowHandle)/96.0:1.0;
    double dip=(r.right-r.left)/scale;
    double z=config["zoom"].get<double>()/100.;
    // Windowed layout keeps the user's own zoom; maximized/fullscreen targets a readable CSS width
    // so the UI grows with the screen instead of staying at its 1380px design size.
    if(!pip&&config.value("autoZoom",true)&&(full||IsZoomed(windowHandle))){
        double target=config.value("autoZoomTarget",1920.0);
        if(target<800)target=1280;
        z=std::max(z,std::min(2.5,dip/target));
    }
    return z;
}
void applyZoom(){
    if(!controller)return;
    double z=baseZoom();
    zoomBase=z;z=std::clamp(z*manualZoom,.25,5.0);zoomApplied=z;if(!zoomDeferred){controller->put_ZoomFactor(z);if(!full)chromeZoom(z);}
    // The spare view follows, so a video opened in it does not change zoom (and lay out again) while it loads.
    if(!zoomDeferred&&spareTab&&spareTab->controller&&spareTab->controller!=controller)matchZoom(spareTab->controller);
    if(activeTab&&activeTab->view){wchar_t call[80];swprintf(call,80,L"window.BiliSpace?.setPageZoom?.(%.4f)",z);activeTab->view->ExecuteScript(call,nullptr);}
}
// One Ctrl+wheel notch zooms the visible page (and with it the header) to the browser's next step. Fullscreen and the
// mini window keep their zoom.
void zoomStep(int dir){
    static const double steps[]{.25,.33,.5,.67,.75,.8,.9,1,1.1,1.25,1.5,1.75,2,2.5,3,4,5};double next=zoomApplied;
    if(dir>0){for(double s:steps)if(s>zoomApplied+.001){next=s;break;}}else if(dir<0){for(int i=int(std::size(steps))-1;i>=0;--i)if(steps[i]<zoomApplied-.001){next=steps[i];break;}}
    if(!dir||!(zoomBase>0)||full||pip||!activeTab||!activeTab->controller)return;
    // Callers are the header's message handler and the host's wheel interception; whatever controller is in scope, the
    // zoom belongs to the visible page.
    auto* scoped=controller;controller=activeTab->controller;double shown=zoomApplied;controller->get_ZoomFactor(&shown);
    manualZoom=std::clamp(next/zoomBase,.25,5.0);zoomDeferred=true;applyZoom();zoomDeferred=false;
    zoomFrom=shown;zoomTo=zoomApplied;zoomStart=GetTickCount64();zoomCtl=controller;zoomAnimating=true;controller=scoped;SetTimer(windowHandle,7770,10,nullptr);
}
// Ctrl+wheel over a page, seen by the host before the page (comp::forwardMouse): at most one step per 90ms, like the
// header's own listener, so a touchpad pinch's burst of small notches does not race through the steps.
void zoomWheel(int delta){
    static ULONGLONG at=0;const ULONGLONG now=GetTickCount64();
    if(!delta||now-at<90)return;
    at=now;zoomStep(delta>0?1:-1);
}
void fit(){chromePlace();if(controller){RECT rc;GetClientRect(windowHandle,&rc);controller->put_Bounds(rc);applyZoom();}}
void toggleFull(bool on);
// GetDpiForWindow 在 Windows 7 上没有，动态取
double windowDpiScale(HWND hwnd){using Dpi=UINT(WINAPI*)(HWND);static auto dpi=reinterpret_cast<Dpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));return dpi?dpi(hwnd)/96.0:1.0;}
void togglePip(bool on){
    if(on==pip)return;
    if(on){if(full)toggleFull(false);GetWindowRect(windowHandle,&savedRect);ShowWindow(windowHandle,SW_RESTORE);pip=true;
        SetWindowLongPtrW(windowHandle,GWL_STYLE,(GetWindowLongPtrW(windowHandle,GWL_STYLE)&~LONG_PTR(WS_CAPTION|WS_SYSMENU))|WS_POPUP);
        SetWindowPos(windowHandle,HWND_TOPMOST,GetSystemMetrics(SM_CXSCREEN)-520,GetSystemMetrics(SM_CYSCREEN)-340,480,270,SWP_FRAMECHANGED|SWP_SHOWWINDOW);
    }else{pip=false;SetWindowLongPtrW(windowHandle,GWL_STYLE,(GetWindowLongPtrW(windowHandle,GWL_STYLE)&~LONG_PTR(WS_POPUP))|WS_OVERLAPPEDWINDOW);SetWindowPos(windowHandle,HWND_NOTOPMOST,savedRect.left,savedRect.top,savedRect.right-savedRect.left,savedRect.bottom-savedRect.top,SWP_FRAMECHANGED|SWP_SHOWWINDOW);}
    fit();dockLayout();chromeShow(!full&&!pip);execute(std::string("window.BiliSpace?.setPip(")+(pip?"true":"false")+")");log(pip?"PIP entered: borderless, topmost":"PIP restored");
}
bool windowAnimations(){BOOL on=TRUE;SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&on,0);return on;}
// The grow/shrink motion is an experimental setting; without it fullscreen switches still hide the jump and fade in.
bool fullMotion(){return config.value("experimentalFullscreenMotion",false);}
// Fullscreen transitions. Pictures of the screen are handed to the compositor and drawn under the page layer, which is
// hidden across the window's jump, so neither the jump nor the page's first frames at a new size are ever seen; every
// motion then runs on the GPU.
// In: the screen picture stays put; once the page has drawn at fullscreen size it comes back through a transform that
//     grows the video from the player's old place, while a veil darkens the picture behind it.
// Out: exactly that backwards - a picture of the fullscreen video shrinks onto the player's place while the veil lifts;
//     then the window returns to its size and the page layer takes over where the pictures were.
struct Shot{HBITMAP bitmap{};int width=0,height=0;void drop(){if(bitmap)DeleteObject(bitmap);*this=Shot{};}};
enum class FullPhase{idle,entering,entered,leaving,returning};
FullPhase fullPhase=FullPhase::idle;RECT pageMonitor{};POINT fullShift{},fullBefore{};std::vector<double> playerRect,startRect;SIZE videoSize{};
ULONGLONG startRectAt=0,growUntil=0,fullSettledAt=0;bool cropGrowing=false,liveReady=false,fullExitCrossfade=false;
bool nativeFullscreenHidesDock(){return full||fullPhase==FullPhase::returning||fullExitCrossfade;}
// The picture inside a box when shown with object-fit: contain (aspect = width / height of the video; 0 = the whole box).
struct Box{float x,y,w,h;};
Box contain(Box b,float aspect){if(!(aspect>0.f)||b.w<=0||b.h<=0)return b;if(b.w/b.h>aspect){const float w=b.h*aspect;return {b.x+(b.w-w)/2,b.y,w,b.h};}const float h=b.w/aspect;return {b.x,b.y+(b.h-h)/2,b.w,h};}
float videoAspect(const std::vector<double>& r){return r.size()>=6&&r[4]>0&&r[5]>0?float(r[4]/r[5]):0.f;}
constexpr double fullSeconds=.32;
bool takeScreenShot(Shot& shot,RECT& area){
    shot.drop();MONITORINFO mi{sizeof(mi)};if(!GetMonitorInfoW(MonitorFromWindow(windowHandle,MONITOR_DEFAULTTONEAREST),&mi))return false;area=mi.rcMonitor;
    const int w=area.right-area.left,h=area.bottom-area.top;if(w<=0||h<=0)return false;
    HDC screen=GetDC(nullptr),memory=CreateCompatibleDC(screen);HBITMAP bitmap=CreateCompatibleBitmap(screen,w,h);auto old=SelectObject(memory,bitmap);
    const BOOL ok=BitBlt(memory,0,0,w,h,screen,area.left,area.top,SRCCOPY|CAPTUREBLT);SelectObject(memory,old);DeleteDC(memory);ReleaseDC(nullptr,screen);
    if(!ok){DeleteObject(bitmap);return false;}shot.bitmap=bitmap;shot.width=w;shot.height=h;return true;
}
// Where the screen picture goes in client pixels, so that it lines up with the screen.
POINT monitorInClient(){POINT o{};ClientToScreen(windowHandle,&o);return {pageMonitor.left-o.x,pageMonitor.top-o.y};}
// The player's box as the fullscreen picture maps onto it: the window's width scaled to the player's width, centred on it.
bool playerMapping(float W,float H,float& scale,float& x,float& y){
    if(playerRect.size()<4||playerRect[2]<40||W<=0||H<=0)return false;const float a=videoAspect(playerRect);
    const Box small=contain({float(playerRect[0])+fullShift.x,float(playerRect[1])+fullShift.y,float(playerRect[2]),float(playerRect[3])},a),big=contain({0,0,W,H},a>0?a:float(playerRect[2]/playerRect[3]));
    scale=small.w/big.w;x=small.x-big.x*scale;y=small.y-big.y*scale;return true;
}
// Keeps the transition pictures lined up with the screen while the window moves; called from WM_SIZE / WM_MOVE.
void fullFollow(){
    if(fullPhase==FullPhase::idle||fullPhase==FullPhase::entered)return;comp::movePage(monitorInClient());
    if(fullPhase==FullPhase::returning&&videoSize.cx>0){const POINT keep=fullShift;fullShift={0,0};float k=1,x=0,y=0;if(playerMapping(float(videoSize.cx),float(videoSize.cy),k,x,y))comp::videoAt(k,x,y);fullShift=keep;}
}
// Grows the player cut from the screen picture, once the window has jumped and the page has said where the player was.
void startGrow(){
    if(!fullMotion())return;
    if(fullPhase!=FullPhase::entering||cropGrowing||startRect.size()<4||GetTickCount64()-startRectAt>1500)return;
    playerRect=startRect;RECT c{};GetClientRect(windowHandle,&c);const float W=float(c.right),H=float(c.bottom),a=videoAspect(startRect);
    // The video picture in screen-picture pixels: page pixels plus where the client area was on the monitor.
    const Box crop=contain({float(startRect[0]+fullBefore.x-pageMonitor.left),float(startRect[1]+fullBefore.y-pageMonitor.top),float(startRect[2]),float(startRect[3])},a);
    const Box target=contain({0,0,W,H},a>0?a:crop.w/crop.h);const POINT at=monitorInClient();
    const float k=target.w/crop.w,x=target.x-crop.x*k,y=target.y-crop.y*k;
    if(!comp::growCrop({LONG(crop.x),LONG(crop.y),LONG(crop.x+crop.w),LONG(crop.y+crop.h)},at,k,x,y,fullSeconds))return;
    cropGrowing=true;growUntil=GetTickCount64()+ULONGLONG(fullSeconds*1000);comp::veilTo(0.f,1.f,fullSeconds);SetTimer(windowHandle,7766,UINT(fullSeconds*1000)+10,nullptr);
}
// Entering ends with the live fullscreen page fading in over the grown picture.
void finishEnter(){
    KillTimer(windowHandle,7761);KillTimer(windowHandle,7766);comp::crossIn(.16);SetTimer(windowHandle,7760,190,nullptr);
}
void askFullReady(){
    RECT c{};GetClientRect(windowHandle,&c);double zoom=1;if(controller)controller->get_ZoomFactor(&zoom);
    using Dpi=UINT(WINAPI*)(HWND);static auto dpi=reinterpret_cast<Dpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
    const double ratio=(dpi?dpi(windowHandle)/96.0:1.0)*comp::textScaleFactor()*zoom;char buffer[160];
    snprintf(buffer,sizeof(buffer),"window.BiliSpace?.fullReadyAt?.(%ld,%ld,%.4f,%s)",c.right,c.bottom,ratio,fullPhase==FullPhase::entering?"true":"false");execute(buffer);
}
// The shell only hides the taskbar for a window that covers the monitor and is not maximized. A maximized window drops
// its maximized flag (no restore animation, its normal size kept in the saved placement) before it covers the monitor,
// and is maximized again from that placement afterwards.
WINDOWPLACEMENT fullPlacement{sizeof(WINDOWPLACEMENT)};bool fullWasZoomed=false;
// 告诉任务栏这个窗口现在是全屏，任务栏会让开（只把窗口铺满显示器，Windows 不一定认，任务栏还会压在底部）
void markFullscreen(bool on){ITaskbarList2* bar{};if(SUCCEEDED(CoCreateInstance(CLSID_TaskbarList,nullptr,CLSCTX_INPROC_SERVER,IID_ITaskbarList2,reinterpret_cast<void**>(&bar)))&&bar){if(SUCCEEDED(bar->HrInit()))bar->MarkFullscreenWindow(windowHandle,on?TRUE:FALSE);bar->Release();}}
void enterFullWindow(){
    GetWindowRect(windowHandle,&savedRect);fullPlacement.length=sizeof(fullPlacement);GetWindowPlacement(windowHandle,&fullPlacement);fullWasZoomed=IsZoomed(windowHandle);
    MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromWindow(windowHandle,MONITOR_DEFAULTTONEAREST),&mi);
    if(fullWasZoomed)SetWindowLongPtrW(windowHandle,GWL_STYLE,GetWindowLongPtrW(windowHandle,GWL_STYLE)&~LONG_PTR(WS_MAXIMIZE));
    full=true;
    SetWindowPos(windowHandle,HWND_TOP,mi.rcMonitor.left,mi.rcMonitor.top,mi.rcMonitor.right-mi.rcMonitor.left,mi.rcMonitor.bottom-mi.rcMonitor.top,SWP_NOCOPYBITS|(fullWasZoomed?SWP_FRAMECHANGED:0));markFullscreen(true);SetForegroundWindow(windowHandle);
}
void restoreFromFull(UINT flags){markFullscreen(false);
    if(fullWasZoomed){WINDOWPLACEMENT back=fullPlacement;back.showCmd=SW_SHOWMAXIMIZED;SetWindowPlacement(windowHandle,&back);fullWasZoomed=false;}
    else SetWindowPos(windowHandle,nullptr,savedRect.left,savedRect.top,savedRect.right-savedRect.left,savedRect.bottom-savedRect.top,flags);
}
void endFullTransition(){KillTimer(windowHandle,7760);KillTimer(windowHandle,7761);KillTimer(windowHandle,7765);KillTimer(windowHandle,7766);KillTimer(windowHandle,7767);cropGrowing=false;liveReady=false;fullExitCrossfade=false;}
// rect: where the player sat before entering, in device pixels of the page as it was; empty if unknown.
void fullscreenReady(const std::vector<double>& rect){
    if(fullPhase==FullPhase::entering){
        KillTimer(windowHandle,7761);if(rect.size()>=4&&playerRect.size()<4)playerRect=rect;
        if(cropGrowing){liveReady=true;if(GetTickCount64()>=growUntil)finishEnter();return;}
        // Without the experimental motion the fullscreen page simply fades in over the screen picture.
        if(!fullMotion()){finishEnter();return;}
        // No picture of the player to grow (its place came too late): the live page grows from the player instead.
        RECT c{};GetClientRect(windowHandle,&c);float k=1,x=0,y=0;playerMapping(float(c.right),float(c.bottom),k,x,y);
        comp::revealFrom(k,x,y,fullSeconds,.1);comp::veilTo(0.f,1.f,fullSeconds);SetTimer(windowHandle,7760,UINT(fullSeconds*1000)+20,nullptr);
    }else if(fullPhase==FullPhase::returning){
        // The live page fades in over the pictures, which go once it is fully there.
        endFullTransition();fullExitCrossfade=true;comp::crossIn(.22);fullPhase=FullPhase::idle;SetTimer(windowHandle,7767,260,nullptr);
        comp::fadeChrome(0.f,1.f,fullSeconds);SetTimer(windowHandle,7762,UINT(fullSeconds*1000)+40,nullptr);
    }
}
// The shrinking video has reached the player's place: the window goes back to its size under the pictures.
void returnFromFull(){
    KillTimer(windowHandle,7765);fullPhase=FullPhase::returning;full=false;comp::hideChrome();
    restoreFromFull(SWP_NOZORDER|SWP_NOCOPYBITS);
    // The video picture stays on the player's place (now in the restored window's pixels), cut to the player's box.
    fullFollow();
    fit();dockLayout();chromeShow(!pip);execute("window.BiliSpace?.setFullscreen(false)");
    askFullReady();SetTimer(windowHandle,7761,600,nullptr);
}
// A toggle in the middle of a transition (or right after one) goes straight to its end state, without motion, so quick
// presses never leave a half-finished picture or a moving target behind.
void snapFull(bool on){
    endFullTransition();comp::settleContent();comp::clearUnder(false);comp::settleChrome();
    if(on){if(!full)enterFullWindow();
        fullPhase=FullPhase::entered;chromeShow(false);}
    else{if(full){full=false;restoreFromFull(SWP_NOZORDER|SWP_NOCOPYBITS);}
        fullPhase=FullPhase::idle;chromeShow(!pip);}
    fullSettledAt=GetTickCount64();InvalidateRect(windowHandle,nullptr,TRUE);fit();dockLayout();execute(std::string("window.BiliSpace?.setFullscreen(")+(on?"true":"false")+")");
}
void toggleFull(bool on){
    if(pip)return;
    struct FlushUpNotify{~FlushUpNotify(){upNotify::flush();}} flushUpNotify; // 离开全屏时补弹 UP 主更新
    if(testing)log(std::string("toggleFull ")+(on?"on":"off")+" full="+(full?"1":"0")+" phase="+std::to_string(int(fullPhase)));
    if(on&&full&&fullPhase!=FullPhase::leaving)return;
    if(!on&&!full)return;
    if(!on&&fullPhase==FullPhase::leaving)return;
    if(on&&fullPhase==FullPhase::leaving){snapFull(true);return;}
    if(on&&fullPhase==FullPhase::returning){
        // The page is already back; only its fade-in was pending.
        endFullTransition();comp::revealFrom(1.f,0.f,0.f,0);comp::settleContent();comp::clearUnder(false);comp::settleChrome();chromeShow(!pip);fullPhase=FullPhase::idle;
    }
    if(!on&&fullPhase==FullPhase::entering){
        if(!cropGrowing||GetTickCount64()<growUntil){snapFull(false);return;}
        // The video has finished growing; only the live page's fade-in was pending.
        endFullTransition();comp::settleContent();comp::clearUnder(true);comp::settleChrome();fullPhase=FullPhase::entered;
    }
    endFullTransition();
    if(on){
        if(fullPhase!=FullPhase::idle){comp::settleContent();comp::clearUnder(false);fullPhase=FullPhase::idle;}
        POINT before{};ClientToScreen(windowHandle,&before);fullBefore=before;cropGrowing=false;liveReady=false;
        // The picture is taken while the screen still shows the page and staged under it; only then is the page layer hidden.
        Shot shot;bool animate=windowAnimations()&&fullMotion()&&takeScreenShot(shot,pageMonitor)&&comp::stagePage(shot.bitmap,monitorInClient());shot.drop();
        if(animate)comp::shown();
        if(animate&&comp::hideContent()){comp::hideChrome();comp::shown();fullPhase=FullPhase::entering;}else comp::clearUnder(false);
        enterFullWindow();
        POINT now{};ClientToScreen(windowHandle,&now);fullShift={before.x-now.x,before.y-now.y};
        if(fullPhase==FullPhase::entering){comp::movePage(monitorInClient());SetTimer(windowHandle,7761,600,nullptr);startGrow();}
        fit();dockLayout();chromeShow(false);
        execute("window.BiliSpace?.setFullscreen(true)");if(fullPhase==FullPhase::entering)askFullReady();
        return;
    }
    // Leaving plays the entrance backwards while the window is still fullscreen, then returns the window to its size.
    if(fullPhase==FullPhase::entered&&windowAnimations()&&fullMotion()){
        Shot video;RECT c{};GetClientRect(windowHandle,&c);
        HDC screen=GetDC(windowHandle),memory=CreateCompatibleDC(screen);video.bitmap=CreateCompatibleBitmap(screen,c.right,c.bottom);auto old=SelectObject(memory,video.bitmap);
        const BOOL ok=PrintWindow(windowHandle,memory,PW_CLIENTONLY|PW_RENDERFULLCONTENT);SelectObject(memory,old);DeleteDC(memory);ReleaseDC(windowHandle,screen);
        float k=1,x=0,y=0;
        const float a=videoAspect(playerRect);const Box big=contain({0,0,float(c.right),float(c.bottom)},a>0?a:float(c.right)/std::max(1L,c.bottom));
        if(ok&&playerMapping(float(c.right),float(c.bottom),k,x,y)&&comp::stagePage(nullptr,monitorInClient(),1.f)&&comp::stageVideo(video.bitmap,D2D_RECT_F{big.x,big.y,big.x+big.w,big.y+big.h})&&(comp::shown(),comp::hideContent())){
            video.drop();videoSize={c.right,c.bottom};fullPhase=FullPhase::leaving;
            comp::veilTo(1.f,0.f,fullSeconds);comp::videoTo(k,x,y,fullSeconds);SetTimer(windowHandle,7765,UINT(fullSeconds*1000)+10,nullptr);return;
        }
        video.drop();
    }
    comp::settleContent();comp::clearUnder(false);comp::settleChrome();fullPhase=FullPhase::idle;full=false;
    restoreFromFull(SWP_FRAMECHANGED|SWP_NOZORDER);
    InvalidateRect(windowHandle,nullptr,TRUE);fit();dockLayout();chromeShow(!pip);execute("window.BiliSpace?.setFullscreen(false)");
}
// Feedback goes to the project site, which mails it to the developer; no mail credentials live in the client.
constexpr UINT feedbackReplyMessage=WM_APP+172;
ULONGLONG lastFeedbackAt=0;
std::string windowsDescription(){
    auto read=[](const wchar_t* name){wchar_t buf[128]{};DWORD size=sizeof(buf);
        if(RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",name,RRF_RT_REG_SZ,nullptr,buf,&size)!=ERROR_SUCCESS)return std::string{};return utf8(buf);};
    auto build=read(L"CurrentBuild"),display=read(L"DisplayVersion");int number=0;try{number=std::stoi(build);}catch(...){}
    return std::string(number>=22000?"Windows 11":"Windows 10")+(display.empty()?"":" "+display)+(build.empty()?"":" ("+build+")");
}
void feedbackReply(bool ok,const std::string& message){auto p=new json{{"ok",ok},{"message",message}};if(!PostMessageW(windowHandle,feedbackReplyMessage,0,reinterpret_cast<LPARAM>(p)))delete p;}
void sendFeedback(const json& m){
    auto text=m.value("text",std::string{}),email=m.value("email",std::string{}),kind=m.value("kind",std::string("other"));
    if(text.size()<4||text.size()>16000){feedbackReply(false,"反馈内容的长度不对");return;}
    if(email.size()>254||(!email.empty()&&(email.find('@')==std::string::npos||email.find_first_of("\r\n<>\"' ,;")!=std::string::npos))){feedbackReply(false,"邮箱格式好像不对，也可以留空。");return;}
    if(kind!="bug"&&kind!="idea"&&kind!="other")kind="other";
    const auto now=GetTickCount64();if(lastFeedbackAt&&now-lastFeedbackAt<30000){feedbackReply(false,"提交得太快了，请半分钟后再试。");return;}lastFeedbackAt=now;
    json body{{"kind",kind},{"text",text},{"email",email},{"version",appVersion},{"platform","windows-x64"}};
    if(m.value("diag",false)){wchar_t locale[LOCALE_NAME_MAX_LENGTH]{};GetUserDefaultLocaleName(locale,LOCALE_NAME_MAX_LENGTH);
        body["os"]=windowsDescription();body["locale"]=utf8(locale);auto page=m.value("page",std::string{});body["page"]=page.substr(0,32);}
    std::thread([body]{
        // The site first; when it cannot be reached at all (common on some networks), the second address.
        const std::pair<const char*,int> routes[]{{"https://bili.gvqi.top/feedback",8000},{"https://ntfy.gvqi.top/feedback",12000}};
        for(const auto& [url,timeout]:routes){
            try{auto r=nativeHttp({{"url",url},{"method","POST"},{"body",body.dump()},{"headers",{{"Content-Type","application/json"}}},{"timeout",timeout}});
                const int status=r.value("status",0);
                if(status>=200&&status<300){feedbackReply(true,"");return;}
                if(status==429){feedbackReply(false,"提交得太快了，请半分钟后再试。内容已保留。");return;}
                if(status>0){feedbackReply(false,"发送失败（"+std::to_string(status)+"），请稍后再试。内容已保留。");return;}
            }catch(...){}
        }
        feedbackReply(false,"offline");
    }).detach();
}
void receive(ICoreWebView2WebMessageReceivedEventArgs* args){
    LPWSTR origin{},body{};args->get_Source(&origin);args->get_WebMessageAsJson(&body);
    std::wstring uri=origin?origin:L"";std::string raw=body?utf8(body):"";CoTaskMemFree(origin);CoTaskMemFree(body);
    if(raw.size()>256*1024)return;
    if(updateRequired){if(!updateGateOrigin(uri))return;try{auto m=json::parse(raw);if(m.value("type",std::string{})=="updates")updateAction(m.value("action",std::string{}),m.value("version",std::string{}));}catch(...){}return;}
    if(!trusted(uri))return;
    try{
        auto m=json::parse(raw);auto type=m.value("type",std::string{});
        if(type=="navigation-state"){if(m.value("action",std::string{})=="visibility")navigationVisible=m.value("visible",0)&3;else if(m.value("action",std::string{})=="category-visibility")categoryVisible=m.value("visible",false);else if(m.value("action",std::string{})=="route"){auto route=m.value("route",std::string{});if(route=="home"||route=="swipe"||route=="dynamic"||route=="history"||route=="video"||route=="other")headerRoute=route;}else pushNavigationState();
        }else if(type=="header-brand"){auto action=m.value("action",std::string{});if(action=="read")execute(std::string("window.__bsAcceptBrandState?.(")+(headerBrandShown?"true":"false")+")");else if(action=="write"&&m.contains("shown")&&m["shown"].is_boolean())headerBrandShown=m["shown"].get<bool>();
        }else if(type=="community"){communityAction(m);
        }else if(type=="open-settings"){const auto tab=m.value("tab",std::string{});const auto call="window.BiliSpace?.openSettings?.("+json(tab).dump()+",true)";if(!chromeOpenSettings(call))execute(call);
        }else if(type=="fullscreen-start"){startRect.clear();if(m.contains("rect")&&m["rect"].is_array()&&m["rect"].size()>=4&&m["rect"].size()<=6)for(const auto& v:m["rect"])if(v.is_number())startRect.push_back(v.get<double>());startRectAt=GetTickCount64();startGrow();
        }else if(type=="page-ready"){if(viewScopeActive)chromeExecute(L"window.BiliSpace?.clearSearchBusy?.()");
        }else if(type=="home-layout"){homeStart::accept(m,uri);
        }else if(type=="page-zoom"){if(webview){wchar_t call[80];swprintf(call,80,L"window.BiliSpace?.setPageZoom?.(%.4f)",zoomApplied>0?zoomApplied:1.0);webview->ExecuteScript(call,nullptr);}
        }else if(type=="page-scrolled"){if(viewScopeActive)chromeExecute(m.value("past",false)?L"window.BiliSpace?.setPageScrolled?.(true)":L"window.BiliSpace?.setPageScrolled?.(false)");
        }else if(type=="page-top"){if(activeTab&&activeTab->view)activeTab->view->ExecuteScript(L"window.BiliSpace?.scrollPageTop?.()",nullptr);
        }else if(type=="feed-roll"){if(configDirty)flushConfig(); // 刚改的过滤条件要先写进页面脚本，不然换出来的一批还是按旧设置
            if(activeTab&&activeTab->view)activeTab->view->ExecuteScript(L"window.BiliSpace?.rollFeed?.()",nullptr);
        }else if(type=="news"){fetchNews();
        }else if(type=="prewarm-video"){if(config.value("homePreload",false)&&!officialVideoStyle())prewarmVideo(wide(m.value("url",std::string{})));
        }else if(type=="crash-check"){offerLastCrash();
        }else if(type=="corner-reveal"){chromeExecute(m.value("on",false)?L"window.BiliSpace?.setCornerReveal?.(true)":L"window.BiliSpace?.setCornerReveal?.(false)");
        }else if(type=="swipe-state"){
            if(!viewScopeActive||!activeTab||activeTab->controller!=controller)return;
            const bool on=m.value("on",false);
            chromeExecute(on?L"window.BiliSpace?.setSwipeActive?.(true)":L"window.BiliSpace?.setSwipeActive?.(false)");chromePush();
            if(on&&controller&&!comp::chromeModal&&GetForegroundWindow()==windowHandle&&SUCCEEDED(controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC)))comp::focusTarget=controller;
        }else if(type=="up-notify"){if(!bossHotkeyHidden&&config.value("upNotify",true))upNotify::show(m);
        }else if(type=="swipe-header"){chromeExecute(L"window.BiliSpace?.revealSwipeHeader?.()");
        }else if(type=="copy-share"){copyShareText();
        }else if(type=="feedback"){sendFeedback(m);
        }else if(type=="immersive"){immersiveView=m.value("on",false);dockSync();chromeExecute(immersiveView?L"window.BiliSpace?.setImmersive?.(true)":L"window.BiliSpace?.setImmersive?.(false)");
        }else if(type=="web-fullscreen"){
            if(auto* tab=tabForView(webview)){
                const bool on=m.value("on",false);
                if(tab->webFullscreen!=on){tab->webFullscreen=on;if(tab==activeTab){dockSync();chromeExecute(on?L"window.BiliSpace?.setWebFullscreen?.(true)":L"window.BiliSpace?.setWebFullscreen?.(false)");}}
            }
        }else if(type=="tour-backdrop"){executeEverywhere(std::string("window.BiliSpace?.tourBackdrop?.(")+(m.value("on",false)?"true":"false")+")");
        }else if(type=="fullscreen-ready"){std::vector<double> rect;if(m.contains("rect")&&m["rect"].is_array()&&m["rect"].size()>=4&&m["rect"].size()<=6)for(const auto& v:m["rect"])if(v.is_number())rect.push_back(v.get<double>());fullscreenReady(rect);
        }else if(type=="plugins"){pluginsAction(m);
        }else if(type=="native-pip"){
            auto* tab=tabForView(webview);
            if(!tab||tab->closed||tab->spare||m.value("token",std::string{})!=pluginToken()||!m.contains("on")||!m["on"].is_boolean())return;
            if(!m["on"].get<bool>()){clearNativePip(tab,true);return;}
            if(videoTabKey(uri).empty()||uri!=currentSource(tab)||(!tab->video&&tab!=homeTab))return;
            if(tab!=activeTab||!viewScopeActive||!config.value("nativePip",false)||pip||closePending||!IsWindowVisible(windowHandle)){
                tab->view->ExecuteScript(L"if(document.pictureInPictureElement)document.exitPictureInPicture().catch(()=>{})",nullptr);
                return;
            }
            tab->nativePip=true;
            if(full)snapFull(false);
            // In single-page playback the home view is also the media source. Keep that document mounted.
            if(tab->video)activateTab(homeTab);
        }else if(type=="media-state"){windowsMediaAccept(m);
        }else if(type=="updates"){updateAction(m.value("action",std::string{}),m.value("version",std::string{}));
        }else if(type=="accounts"){account50::action(m);
        }else if(type=="window"){
            auto action=m.value("action",std::string{});
            if(action=="test-restore"&&testing)restoreFromTray();
            else if(action=="close")PostMessageW(windowHandle,WM_CLOSE,0,0);
            else if(action=="minimize")PostMessageW(windowHandle,WM_SYSCOMMAND,SC_MINIMIZE,0);
            else if(action=="maximize"){if(pip)togglePip(false);else PostMessageW(windowHandle,WM_SYSCOMMAND,IsZoomed(windowHandle)?SC_RESTORE:SC_MAXIMIZE,0);}
            else if(action=="drag"){ReleaseCapture();SendMessageW(windowHandle,WM_NCLBUTTONDOWN,HTCAPTION,0);}
            else if(action=="close-video"){if(full)toggleFull(false);if(activeTab&&activeTab->video)closeTab(activeTab);else stepActive(-1);}else if(action=="back")stepActive(-1);
            else if(action=="forward")stepActive(1);
            else if(action=="reload")webview->Reload();
            else if(action=="pip")togglePip(!pip);
            else if(action=="fullscreen")toggleFull(!full);
        }else if(type=="navigate"){
            auto uri=wide(m.value("url",std::string{}));
            if(webview&&uri.size()<=4096&&trusted(uri)){
                // The page cancelled its own navigation before sending this: a video link still opens in the dock when its
                // page stopped being the visible tab in between (another video's reveal); only a plain navigation needs it visible.
                const bool routed=!videoTabKey(uri).empty()&&routeTabNavigation(webview,uri);
                if(!routed&&viewScopeActive)webview->Navigate(uri.c_str());
            }
        }else if(type=="load-ai"){
#ifndef BILI_LEGACY_WIN7
            // Only pages that start super-resolution or interpolation receive the WebGPU libraries.
            webview->ExecuteScript(wide(read(root/L"assets/ai/anime4k-webgpu.js")).c_str(),nullptr);
#endif
        }else if(type=="tab-info"){acceptTabInfo(m);
        }else if(type=="app-visibility"){if(!IsWindowVisible(windowHandle))execute("window.BiliSpace?.pauseForTray()");
        }else if(type=="surface-ready"){if(!viewScopeActive)revealPendingTab(tabForView(webview));if(surfaceCommitted&&viewScopeActive){surfaceWaiting=false;if(testing)log("surface visible: document style ready");KillTimer(windowHandle,75);KillTimer(windowHandle,76);if(controller)controller->put_IsVisible(TRUE);InvalidateRect(windowHandle,nullptr,FALSE);execute("window.BiliSpace?.surfaceRevealed?.()");}
        }else if(type=="surface"){if(m.contains("dark")&&m["dark"].is_boolean())setSurface(m["dark"].get<bool>());
        }else if(type=="copy-video-link"){copyVideoLink(m.value("url",std::string{}));
        }else if(type=="open-external"){auto uri=wide(m.value("url",std::string{}));if(externalWebUrl(uri))ShellExecuteW(windowHandle,L"open",uri.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
        }else if(type=="download-queue"){downloadQueueAction(m.value("action",std::string{}),m);
        }else if(type=="task-group-trial"){taskGroup::trialUntil=m.value("on",false)?GetTickCount64()+13000:0;taskGroup::sync();
        }else if(type=="comment-posted"){ // 动态、空间等别的站点发的评论，交给顶栏层（www.bilibili.com）统一存
            if(m.contains("value")&&m["value"].is_object()){const auto text=m["value"].dump();if(text.size()<=16384)chromeExecute(wide("window.BiliSpace?.rememberComment?.("+text+")").c_str());}
        }else if(type=="save-comment-image"){
            if(viewScopeActive&&config.value("saveCommentImages",false)&&m.value("token",std::string{})==pluginToken())saveCommentImage(m.value("url",std::string{}));
        }else if(type=="download-plan"){acceptQueuedDownloadPlan(m);
        }else if(type=="downloader"){
            auto action=m.value("action",std::string{});
            if(action=="status")pushDownloaderState();
            else if(action=="cancel")cancelDownload();
            else if(action=="save")saveDownload(m.value("url",std::string{}),m.value("title",std::string{}),m.value("audioUrl",std::string{}));
        }else if(type=="dev"){
            if(!devMode())return;auto action=m.value("action",std::string{});
            if(action=="log"){auto text=read(dataPath/L"runtime.log");if(text.size()>120000)text=text.substr(text.size()-120000);auto at=text.find('\n');if(text.size()==120000&&at!=std::string::npos)text=text.substr(at+1);
                execute("window.BiliSpace?.acceptDevLog?.("+json(text).dump(-1,' ',false,json::error_handler_t::replace)+")");}
            else if(action=="devtools"){if(activeTab&&activeTab->view)activeTab->view->OpenDevToolsWindow();}
            else if(action=="devtools-header"){if(webview)webview->OpenDevToolsWindow();}
            else if(action=="open-folder"){ShellExecuteW(windowHandle,L"open",dataPath.c_str(),nullptr,nullptr,SW_SHOWNORMAL);}
            else if(action=="reload-all"){for(auto t:tabs)if(t->view&&!t->closed)t->view->Reload();if(webview)webview->Reload();}
            else if(action=="clear-log"){std::ofstream(dataPath/L"runtime.log",std::ios::trunc);log("log cleared from developer mode");}
        }else if(type=="extensions"){ext::action(m);
        }else if(type=="proxy"){proxyAction(m.value("action",std::string{}),m.value("node",std::string{}),m.value("url",std::string{}));
        }else if(type=="config"){
            // Only zoom settings re-apply the zoom: any other setting (the volume, say) must not undo a zoom the user set by hand.
            const auto& changed=m.at("value");
            // 每个键都已经是这个值（比如音量反复发 100）：不存盘、不重建页面脚本、不写日志，只回一个确认。
            bool unchanged=changed.is_object()&&!changed.empty();if(unchanged)for(auto it=changed.begin();it!=changed.end();++it)if(!config.contains(it.key())||config[it.key()]!=it.value()){unchanged=false;break;}
            if(!unchanged){
            const bool zoomChanged=changed.is_object()&&(changed.contains("zoom")||changed.contains("autoZoom")||changed.contains("autoZoomTarget"));
            const auto previousCloseAction=config.at("closeAction");
            mergeConfig(changed);configDirty=true;
            if(changed.is_object()&&changed.contains("bossHotkey")&&!syncBossHotkey()){
                config["bossHotkey"]=false;
                executeEverywhere("window.BiliSpace?.bossHotkeyConflict?.()");
            }
            // The close preference must survive an immediate shutdown. Keep script rebuilds and slider saves debounced.
            if(config.at("closeAction")!=previousCloseAction)savePendingConfig();
            if(!SetTimer(windowHandle,7772,800,nullptr))flushConfig();
            if(zoomChanged){if(changed.contains("zoom"))manualZoom=1;applyZoom();}
            if(m.at("value").contains("proxyAll")){flushConfig();proxyAction("reload","","");}
            if(m.at("value").contains("taskGroup")){taskGroup::trialUntil=0;taskGroup::sync();}
            if(m.at("value").contains("memorySaver")){if(memorySaver())dropSpare();else scheduleSpare(2000);}
            if(m.at("value").contains("devMode"))applyDevTools();
            log("config saved: "+m.at("value").dump());
            }
            // The sender's id goes back with the echo: only the view that made the change compares revisions (see enhance.js).
            std::string origin=m.value("origin",std::string{});if(origin.size()>16||!std::all_of(origin.begin(),origin.end(),[](char c){return std::isalnum((unsigned char)c);}))origin.clear();lastConfigOrigin=origin;lastConfigRevision=m.value("revision",0);
            chromeAcceptConfig();dockSync();execute("window.BiliSpace?.acceptConfig("+config.dump()+","+std::to_string(m.value("revision",0))+","+json(origin).dump()+")");
        }else if(type=="gm-set"){
            auto key=m.value("key",std::string{});
            if((key=="sync"||key=="local")&&m.contains("value")){gm[key]=m["value"];save();refreshInjection();}
        }else if(type=="diagnostic")log(m.value("message",std::string{}));
    }catch(const std::exception& e){log(std::string("message rejected: ")+e.what());}
}

std::wstring clipboardVideoUrl(std::wstring text){
    if(text.size()>16384)return L"";
    auto start=text.find_first_not_of(L" \r\n\t"),end=text.find_last_not_of(L" \r\n\t");if(start==std::wstring::npos)return L"";text=text.substr(start,end-start+1);
    static const std::wregex plain(L"[Bb][Vv][A-Za-z0-9]{10}");
    static const std::wregex link(LR"((https?://)?(www\.|m\.)?bilibili\.com/video/([Bb][Vv][A-Za-z0-9]{10})(?=[/?#\s<>]|$)([/?#][^\s<>]*)?)",std::regex_constants::icase);
    std::wstring id,query;std::wsmatch match;
    if(std::regex_match(text,plain))id=text;
    else if(std::regex_search(text,match,link)){
        if(match.position()>0){auto c=text[match.position()-1];if(iswalnum(c)||c==L'.'||c==L'/'||c==L'@'||c==L'-')return L"";}
        id=match[3].str();auto tail=match[4].str();static const std::wregex param(LR"([?&](t|p)=([0-9]+(\.[0-9]+)?)(?=&|#|$))");
        for(std::wsregex_iterator it(tail.begin(),tail.end(),param),last;it!=last;++it){if(query.size()>100)break;query+=(query.empty()?L"?":L"&")+(*it)[1].str()+L"="+(*it)[2].str();}
    }else {static const std::wregex shortLink(LR"((https?://)?b23\.tv/([A-Za-z0-9]+)(?=[/?#\s<>]|$))",std::regex_constants::icase);if(std::regex_search(text,match,shortLink)){if(match.position()>0){auto c=text[match.position()-1];if(iswalnum(c)||c==L'.'||c==L'/'||c==L'@'||c==L'-')return L"";}return L"https://b23.tv/"+match[2].str();}return L"";}
    id[0]=L'B';id[1]=L'V';return L"https://www.bilibili.com/video/"+id+query;
}
// The share card's text lives here, not in the page, so the page cannot put arbitrary text on the clipboard.
// Announcements: https://bili.gvqi.top/news returns {"items":[...]}; the client fetches it (the page only asks), keeps
// only known fields within limits, and hands the list to the header, which shows each unseen item once.
constexpr UINT newsMessage=WM_APP+120;
ULONGLONG newsFetchedAt=0;bool newsBusy=false;json newsCache=json::array();
json cleanNews(const std::string& raw){
    json out=json::array();json doc;try{doc=json::parse(raw);}catch(...){return out;}
    if(!doc.is_object()||!doc.contains("items")||!doc["items"].is_array())return out;
    auto text=[](const json& v,const char* k,size_t limit)->std::string{if(!v.contains(k)||!v[k].is_string())return {};auto t=v[k].get<std::string>();return t.size()<=limit?t:std::string{};};
    static const std::regex idPattern(R"([A-Za-z0-9._-]{1,64})"),datePattern(R"(\d{4}-\d{2}-\d{2})"),versionPattern(R"(\d{1,4}(\.\d{1,4}){0,3})");
    for(const auto& item:doc["items"]){
        if(!item.is_object()||out.size()>=10)continue;auto id=text(item,"id",64),title=text(item,"title",80),body=text(item,"text",1200);
        if(!std::regex_match(id,idPattern)||title.empty())continue;json clean{{"id",id},{"title",title},{"text",body}};
        for(auto key:{"minVersion","maxVersion"}){auto v=text(item,key,16);if(!v.empty()&&std::regex_match(v,versionPattern))clean[key]=v;}
        auto until=text(item,"until",10);if(!until.empty()&&std::regex_match(until,datePattern))clean["until"]=until;
        if(item.contains("platforms")&&item["platforms"].is_array()){json list=json::array();for(const auto& v:item["platforms"])if(v.is_string()&&v.get<std::string>().size()<=16)list.push_back(v);clean["platforms"]=list;}
        if(item.contains("link")&&item["link"].is_object()){auto url=text(item["link"],"url",512),label=text(item["link"],"label",16);if(url.rfind("https://",0)==0)clean["link"]={{"url",url},{"label",label.empty()?"查看详情":label}};}
        out.push_back(clean);
    }
    return out;
}
// 上次崩溃留下的记录：交给顶栏，问用户要不要附在反馈里发给开发者；只问一次
void offerLastCrash(){static bool done=false;if(done)return;done=true;auto file=dataPath/L"last-crash.json";std::error_code ec;if(!fs::exists(file,ec))return;
    json info;try{info=json::parse(read(file));}catch(...){}fs::rename(file,dataPath/L"last-crash.reported.json",ec);if(!info.is_object())return;
    chromeExecute(wide("window.BiliSpace?.offerCrashReport?.("+info.dump()+")").c_str());}
void pushNews(){chromeExecute(wide("window.BiliSpace?.acceptNews?.("+newsCache.dump()+")").c_str());}
void fetchNews(){
    // At most one request every 10 minutes; in between the header gets the last answer again.
    if(newsBusy)return;if(newsFetchedAt&&GetTickCount64()-newsFetchedAt<10*60*1000){pushNews();return;}
    newsBusy=true;HWND target=windowHandle;
    std::thread([target]{
        std::string bytes;auto session=WinHttpOpen(L"Bili-Space",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
        if(session){WinHttpSetTimeouts(session,5000,5000,8000,10000);auto conn=WinHttpConnect(session,L"bili.gvqi.top",INTERNET_DEFAULT_HTTPS_PORT,0);
            auto req=conn?WinHttpOpenRequest(conn,L"GET",L"/news",nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE):nullptr;
            if(req&&WinHttpSendRequest(req,L"Accept: application/json\r\n",DWORD(-1),nullptr,0,0,0)&&WinHttpReceiveResponse(req,nullptr)){DWORD status=0,size=sizeof(status);WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&size,nullptr);
                if(status==200){char buffer[16384];DWORD n=0;while(WinHttpReadData(req,buffer,sizeof(buffer),&n)&&n){bytes.append(buffer,n);if(bytes.size()>256*1024){bytes.clear();break;}}}}
            if(req)WinHttpCloseHandle(req);if(conn)WinHttpCloseHandle(conn);WinHttpCloseHandle(session);}
        auto reply=new std::string(std::move(bytes));if(!IsWindow(target)||!PostMessageW(target,newsMessage,0,reinterpret_cast<LPARAM>(reply)))delete reply;
    }).detach();
}
// The tray menu follows the client language (Settings → Personalize → Language).
const std::array<const wchar_t*,4>& trayLabels(){
    static const std::map<std::string,std::array<const wchar_t*,4>> labels{
        {"zh-CN",{L"打开 Bili Space",L"隐藏窗口",L"反馈问题…",L"退出"}},{"zh-TW",{L"開啟 Bili Space",L"隱藏視窗",L"回報問題…",L"結束"}},
        {"zh-HK",{L"開啟 Bili Space",L"隱藏視窗",L"回報問題…",L"結束"}},{"yue",{L"打開 Bili Space",L"收埋視窗",L"反映問題…",L"退出"}},
        {"en",{L"Open Bili Space",L"Hide window",L"Report a problem…",L"Quit"}},{"ja",{L"Bili Space を開く",L"ウィンドウを隠す",L"問題を報告…",L"終了"}},
        {"ko",{L"Bili Space 열기",L"창 숨기기",L"문제 신고…",L"종료"}},{"es",{L"Abrir Bili Space",L"Ocultar ventana",L"Informar de un problema…",L"Salir"}},
        {"fr",{L"Ouvrir Bili Space",L"Masquer la fenêtre",L"Signaler un problème…",L"Quitter"}},{"de",{L"Bili Space öffnen",L"Fenster ausblenden",L"Problem melden…",L"Beenden"}},
        {"ru",{L"Открыть Bili Space",L"Скрыть окно",L"Сообщить о проблеме…",L"Выйти"}},{"pt-BR",{L"Abrir o Bili Space",L"Ocultar janela",L"Relatar um problema…",L"Sair"}},
        {"lolcat",{L"回猫窝",L"躲到床底下",L"我打翻东西了…",L"去睡觉了"}}};
    auto it=labels.find(config.value("language",std::string{}));return it!=labels.end()?it->second:labels.at("zh-CN");
}
void copyShareText(){
    static const std::wstring text=L"推荐一个 B 站电脑客户端 Bili-Space：保留官方播放器和弹幕，界面更清爽，还有内置下载、无边框画中画、200% 音量和一大堆自定义。免费下载：https://bili.gvqi.top";
    bool ok=false;auto bytes=(text.size()+1)*sizeof(wchar_t);HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,bytes);
    if(memory){auto dest=GlobalLock(memory);if(dest){memcpy(dest,text.c_str(),bytes);GlobalUnlock(memory);if(OpenClipboard(windowHandle)){if(EmptyClipboard()&&SetClipboardData(CF_UNICODETEXT,memory)){ok=true;memory=nullptr;}CloseClipboard();}}if(memory)GlobalFree(memory);}
    execute(std::string("window.BiliSpace?.shareCopied?.(")+(ok?"true":"false")+")");
}
void copyVideoLink(const std::string& value){
    auto text=wide(value);static const std::wregex allowed(LR"(^https://www\.bilibili\.com/(video/BV[A-Za-z0-9]{10}|bangumi/play/(ep|ss)[0-9]+|list/[A-Za-z0-9]+)(\?[pt]=[0-9]+(\.[0-9]+)?(&[pt]=[0-9]+(\.[0-9]+)?)?)?$)");
    bool ok=false;if(text.size()<2048&&std::regex_match(text,allowed)){
        auto bytes=(text.size()+1)*sizeof(wchar_t);HGLOBAL memory=GlobalAlloc(GMEM_MOVEABLE,bytes);
        if(memory){auto dest=GlobalLock(memory);if(dest){memcpy(dest,text.c_str(),bytes);GlobalUnlock(memory);if(OpenClipboard(windowHandle)){if(EmptyClipboard()&&SetClipboardData(CF_UNICODETEXT,memory)){ok=true;memory=nullptr;lastClipboardVideo=clipboardVideoUrl(text);}CloseClipboard();}}if(memory)GlobalFree(memory);}
    }
    execute("window.BiliSpace?.videoLinkCopied("+json(ok).dump()+","+json(value).dump()+")");
}
bool externalWebUrl(const std::wstring& uri){
    if(uri.size()>4096||uri.find_first_of(L"\r\n\t")!=std::wstring::npos)return false;
    URL_COMPONENTS c{};c.dwStructSize=sizeof(c);c.dwHostNameLength=c.dwUserNameLength=c.dwPasswordLength=DWORD(-1);
    return WinHttpCrackUrl(uri.c_str(),DWORD(uri.size()),0,&c)&&c.dwHostNameLength&&c.dwUserNameLength==0&&c.dwPasswordLength==0&&(c.nScheme==INTERNET_SCHEME_HTTP||c.nScheme==INTERNET_SCHEME_HTTPS);
}
void checkClipboardVideo(){
    if(!webview||!config.value("clipboardAutoOpen",true)||!IsClipboardFormatAvailable(CF_UNICODETEXT)||!OpenClipboard(windowHandle))return;
    std::wstring text;auto data=GetClipboardData(CF_UNICODETEXT);if(data){auto size=GlobalSize(data);if(size&&size<=32770){auto value=static_cast<const wchar_t*>(GlobalLock(data));if(value){const auto count=size/sizeof(wchar_t);size_t n=0;while(n<count&&value[n])n++;if(n<count)text.assign(value,n);GlobalUnlock(data);}}}CloseClipboard();
    auto uri=clipboardVideoUrl(text);if(uri.empty()){lastClipboardVideo.clear();return;}if(uri!=lastClipboardVideo){lastClipboardVideo=uri;execute("window.BiliSpace?.offerClipboardVideo("+json(utf8(uri)).dump()+")");}
}

// Restore native WebView focus without changing the DOM's last focused control.
constexpr UINT restoreWebFocusMessage=WM_APP+73;
void restoreWebFocus(){
    if(!controller||closePending||GetForegroundWindow()!=windowHandle||!IsWindowVisible(windowHandle)||IsIconic(windowHandle))return;
    const auto hr=controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    if(testing)log("web keyboard focus restore: "+std::to_string(hr));
}

#include "chrome56.hpp"
bool chromeHostEnabled(){return chromeHost::active();}void chromePush(const std::wstring& target){chromeHost::push(target);}void chromePlace(){chromeHost::place();}
void chromeZoom(double z){if(chromeHost::ctl)chromeHost::ctl->put_ZoomFactor(z);}void chromeExecute(const wchar_t* js){if(chromeHost::view)chromeHost::view->ExecuteScript(js,nullptr);}void chromeShow(bool on){chromeHost::show(on);}void chromeClose(){chromeHost::close();}
bool chromeOpenSettings(const std::string& call){if(!chromeHost::view||!chromeHost::ready)return false;chromeHost::view->ExecuteScript(wide(call).c_str(),nullptr);if(chromeHost::ctl){chromeHost::ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);comp::focusTarget=chromeHost::ctl;}return true;}
void executeEverywhere(const std::string& js){auto w=wide(js);ICoreWebView2* page=activeTab&&activeTab->view?activeTab->view:webview;if(page)page->ExecuteScript(w.c_str(),nullptr);if(chromeHost::view&&chromeHost::view!=page)chromeHost::view->ExecuteScript(w.c_str(),nullptr);if(webview&&webview!=page&&webview!=chromeHost::view)webview->ExecuteScript(w.c_str(),nullptr);}
void chromeRescript(){chromeHost::rescript();}
// Plugin changes reach every open view at once: the header, home and each video.
void pluginsBroadcast(const std::string& js){auto w=wide(js);for(auto t:tabs)if(t->view&&!t->closed)t->view->ExecuteScript(w.c_str(),nullptr);if(chromeHost::view)chromeHost::view->ExecuteScript(w.c_str(),nullptr);}
void pluginsReloadViews(){if(activeTab&&activeTab->view)activeTab->view->Reload();if(chromeHost::view)chromeHost::view->Reload();}
void chromeStep(int direction){if(chromeHost::view&&chromeHost::ready)chromeHost::view->ExecuteScript(direction<0?L"window.BiliSpace?.chromeStep?.('back')":L"window.BiliSpace?.chromeStep?.('forward')",nullptr);}
void chromeAcceptConfig(){if(chromeHost::view&&webview!=chromeHost::view)chromeHost::view->ExecuteScript(wide("window.BiliSpace?.acceptConfig?.("+config.dump()+","+std::to_string(lastConfigRevision)+","+json(lastConfigOrigin).dump()+")").c_str(),nullptr);}
// Work no page here needs: SmartScreen reputation lookups (an extra request on every navigation, for a client that only
// opens Bilibili) and address/card form autofill parsing on every page. Saved passwords are left as they are.
bool devMode(){return testing||config.value("devMode",false);}
void applyDevTools(){auto set=[](ICoreWebView2* v){if(!v)return;ICoreWebView2Settings* st{};v->get_Settings(&st);if(st){st->put_AreDevToolsEnabled(devMode());st->Release();}};
    for(auto t:tabs)set(t->view);set(chromeHost::view);log(std::string("developer mode ")+(devMode()?"on":"off"));}
void lightenSettings(ICoreWebView2Settings* settings){
    ICoreWebView2Settings8* s8{};if(SUCCEEDED(settings->QueryInterface(__uuidof(ICoreWebView2Settings8),reinterpret_cast<void**>(&s8)))&&s8){s8->put_IsReputationCheckingRequired(FALSE);s8->Release();}
    ICoreWebView2Settings4* s4{};if(SUCCEEDED(settings->QueryInterface(__uuidof(ICoreWebView2Settings4),reinterpret_cast<void**>(&s4)))&&s4){s4->put_IsGeneralAutofillEnabled(FALSE);s4->put_IsPasswordAutosaveEnabled(FALSE);s4->Release();}
    ICoreWebView2Settings6* s6{};if(SUCCEEDED(settings->QueryInterface(__uuidof(ICoreWebView2Settings6),reinterpret_cast<void**>(&s6)))&&s6){s6->put_IsSwipeNavigationEnabled(FALSE);s6->Release();}
}
// Keys that only open the browser's own UI (find bar, print, save page, view source, downloads, caret browsing, and the
// developer tools outside test builds). The pages never use them.
bool browserOnlyKey(UINT key){
    const bool ctrl=GetKeyState(VK_CONTROL)&0x8000,shift=GetKeyState(VK_SHIFT)&0x8000,alt=GetKeyState(VK_MENU)&0x8000;
    if(key==VK_F7||(key==VK_F3&&!alt))return true;
    if(!devMode()&&(key==VK_F12||(ctrl&&shift&&(key=='I'||key=='J'||key=='C'))))return true;
    return ctrl&&!alt&&!shift&&(key=='F'||key=='G'||key=='P'||key=='S'||key=='U'||key=='J'||key=='H'||key=='O');
}
// The browser's context menu only shows its editing items over text fields and selections (cut, copy, paste, select
// all, undo, emoji); anywhere else nothing opens. Pages with their own menu (the player's) never reach this.
HRESULT trimContextMenu(ICoreWebView2ContextMenuRequestedEventArgs* args){
    ICoreWebView2ContextMenuTarget* target{};BOOL editable=FALSE,selection=FALSE;
    if(SUCCEEDED(args->get_ContextMenuTarget(&target))&&target){target->get_IsEditable(&editable);target->get_HasSelection(&selection);target->Release();}
    if(!editable&&!selection){args->put_Handled(TRUE);return S_OK;}
    ICoreWebView2ContextMenuItemCollection* items{};if(FAILED(args->get_MenuItems(&items))||!items){args->put_Handled(TRUE);return S_OK;}
    static const wchar_t* keep[]={L"undo",L"redo",L"cut",L"copy",L"paste",L"pasteAndMatchStyle",L"pasteAsPlainText",L"selectAll",L"emoji"};
    auto kindAt=[&](UINT32 i){COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND k=COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_COMMAND;ICoreWebView2ContextMenuItem* it{};if(SUCCEEDED(items->GetValueAtIndex(i,&it))&&it){it->get_Kind(&k);it->Release();}return k;};
    UINT32 n=0;items->get_Count(&n);
    for(UINT32 i=n;i-->0;){ICoreWebView2ContextMenuItem* it{};if(FAILED(items->GetValueAtIndex(i,&it))||!it)continue;
        LPWSTR name{};it->get_Name(&name);COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND kind{};it->get_Kind(&kind);it->Release();
        bool ok=kind==COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_SEPARATOR;for(auto k:keep)if(name&&!wcscmp(name,k))ok=true;
        if(testing&&name)log("context menu item: "+utf8(name)+(ok?" (kept)":""));if(name)CoTaskMemFree(name);
        if(!ok)items->RemoveValueAtIndex(i);}
    // separators left at either end or next to each other go too
    items->get_Count(&n);
    for(UINT32 i=n;i-->0;){UINT32 count=0;items->get_Count(&count);if(i>=count)continue;
        if(kindAt(i)==COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_SEPARATOR&&(i==0||i+1==count||kindAt(i+1)==COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_SEPARATOR))items->RemoveValueAtIndex(i);}
    items->get_Count(&n);if(n&&kindAt(0)==COREWEBVIEW2_CONTEXT_MENU_ITEM_KIND_SEPARATOR)items->RemoveValueAtIndex(0);
    items->get_Count(&n);if(!n)args->put_Handled(TRUE);items->Release();return S_OK;
}
// Downloads a page starts run without the browser's download bubble and its history list; the header says when one
// finishes or fails.
HRESULT quietDownload(ICoreWebView2DownloadStartingEventArgs* args){
    args->put_Handled(TRUE);if(testing){LPWSTR path{};args->get_ResultFilePath(&path);log("download starting: "+(path?utf8(path):std::string{}));if(path)CoTaskMemFree(path);}
    ICoreWebView2DownloadOperation* op{};if(FAILED(args->get_DownloadOperation(&op))||!op)return S_OK;
    EventRegistrationToken token{};
    auto changed=callback<ICoreWebView2StateChangedEventHandler,ICoreWebView2DownloadOperation*,IUnknown*>([](ICoreWebView2DownloadOperation* o,IUnknown*){
        COREWEBVIEW2_DOWNLOAD_STATE state{};o->get_State(&state);if(state==COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS)return S_OK;
        if(testing)log("download finished, state "+std::to_string(int(state)));
        COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON reason{};o->get_InterruptReason(&reason);if(reason==COREWEBVIEW2_DOWNLOAD_INTERRUPT_REASON_USER_CANCELED)return S_OK;
        LPWSTR path{};o->get_ResultFilePath(&path);std::wstring file=path?std::filesystem::path(path).filename().wstring():L"";if(path)CoTaskMemFree(path);
        const std::string text=state==COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED?"已下载 "+utf8(file):"下载失败";
        chromeExecute(wide("window.BiliSpace?.toast?.("+json(text).dump()+")").c_str());return S_OK;});
    op->add_StateChanged(changed,&token);changed->Release();op->Release();return S_OK;
}
void noteFirstHomeNavigation(ICoreWebView2* view){
    static bool completed=false;
    if(completed||!homeTab||homeTab->view!=view||!startupTarget.empty()||updateRequired)return;
    LPWSTR source{};
    view->get_Source(&source);
    const bool browserPage=source&&wcsncmp(source,L"https://",8)==0;
    CoTaskMemFree(source);
    if(browserPage){completed=true;markCrashMilestone("first home navigation completed");}
}
#include "home_start.hpp"
void wireView(ICoreWebView2Controller* c,ICoreWebView2* view,ICoreWebView2Environment* env,bool pageCache){
            if(homeTab&&homeTab->view==view)watchWebViewProcessFailure(view,"home");
            {EventRegistrationToken zoomToken;
            // A zoom change the client did not make is the user's own: remember it relative to the client's zoom.
            auto zoomed=callback<ICoreWebView2ZoomFactorChangedEventHandler,ICoreWebView2Controller*,IUnknown*>([](ICoreWebView2Controller* sender,IUnknown*){
                if(sender!=controller||zoomAnimating)return S_OK;double now=1;sender->get_ZoomFactor(&now);
                if(std::abs(now-zoomApplied)>.001&&zoomBase>0){manualZoom=std::clamp(now/zoomBase,.25,5.0);zoomApplied=now;if(!full)chromeZoom(now);if(spareTab&&spareTab->controller&&spareTab->controller!=controller)matchZoom(spareTab->controller);}
                return S_OK;});c->add_ZoomFactorChanged(zoomed,&zoomToken);zoomed->Release();}
            EventRegistrationToken acceleratorToken;
            auto accelerator=callback<ICoreWebView2AcceleratorKeyPressedEventHandler,ICoreWebView2Controller*,ICoreWebView2AcceleratorKeyPressedEventArgs*>([](ICoreWebView2Controller* sender,auto args){ViewScope scope(sender);
                UINT key{};COREWEBVIEW2_KEY_EVENT_KIND kind{};args->get_VirtualKey(&key);args->get_KeyEventKind(&kind);if(tabAccelerator(key,kind)){args->put_Handled(TRUE);return S_OK;}
                if(browserOnlyKey(key)){args->put_Handled(TRUE);return S_OK;}
                if(key=='W'&&(GetKeyState(VK_CONTROL)&0x8000)&&!(GetKeyState(VK_MENU)&0x8000)&&(kind==COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN||kind==COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN)){args->put_Handled(TRUE);PostMessageW(windowHandle,WM_CLOSE,0,0);}return S_OK;
            });c->add_AcceleratorKeyPressed(accelerator,&acceleratorToken);accelerator->Release();
            ICoreWebView2Settings* settings{};view->get_Settings(&settings);settings->put_AreDefaultContextMenusEnabled(TRUE);settings->put_IsStatusBarEnabled(FALSE);settings->put_AreDevToolsEnabled(devMode());lightenSettings(settings);settings->Release();
            {ICoreWebView2_11* v11{};if(SUCCEEDED(view->QueryInterface(__uuidof(ICoreWebView2_11),reinterpret_cast<void**>(&v11)))&&v11){EventRegistrationToken t{};auto menu=callback<ICoreWebView2ContextMenuRequestedEventHandler,ICoreWebView2*,ICoreWebView2ContextMenuRequestedEventArgs*>([](ICoreWebView2*,ICoreWebView2ContextMenuRequestedEventArgs* a){return trimContextMenu(a);});v11->add_ContextMenuRequested(menu,&t);menu->Release();v11->Release();}}
            {ICoreWebView2_4* v4{};if(SUCCEEDED(view->QueryInterface(__uuidof(ICoreWebView2_4),reinterpret_cast<void**>(&v4)))&&v4){EventRegistrationToken t{};auto down=callback<ICoreWebView2DownloadStartingEventHandler,ICoreWebView2*,ICoreWebView2DownloadStartingEventArgs*>([](ICoreWebView2*,ICoreWebView2DownloadStartingEventArgs* a){return quietDownload(a);});v4->add_DownloadStarting(down,&t);down->Release();v4->Release();}}
            ICoreWebView2_3* v3{};
            if(SUCCEEDED(view->QueryInterface(__uuidof(ICoreWebView2_3),reinterpret_cast<void**>(&v3)))){v3->SetVirtualHostNameToFolderMapping(L"bili-space.local",(root/L"assets").c_str(),COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW);v3->Release();}
            // Registered document scripts contain a snapshot. Reconcile it early on every navigation.
            ICoreWebView2_2* view2{};
            if(SUCCEEDED(view->QueryInterface(__uuidof(ICoreWebView2_2),reinterpret_cast<void**>(&view2)))){
                EventRegistrationToken domLoadedToken{};
                auto domLoaded=callback<ICoreWebView2DOMContentLoadedEventHandler,ICoreWebView2*,ICoreWebView2DOMContentLoadedEventArgs*>([](ICoreWebView2* sender,auto){homeStart::documentReady(sender);syncTabMemoryPressure(tabForView(sender));return S_OK;});
                view2->add_DOMContentLoaded(domLoaded,&domLoadedToken);
                domLoaded->Release();view2->Release();
            }
            // 启动时的本地导航：首页加载失败（断网页等）时不再等记录，直接交给网页
            if(homeTab&&homeTab->view==view){
                EventRegistrationToken startToken{};
                auto startDone=callback<ICoreWebView2NavigationCompletedEventHandler,ICoreWebView2*,ICoreWebView2NavigationCompletedEventArgs*>([](ICoreWebView2* sender,ICoreWebView2NavigationCompletedEventArgs* args){homeStart::navigationDone(sender,args);return S_OK;});
                view->add_NavigationCompleted(startDone,&startToken);startDone->Release();
            }
            EventRegistrationToken token;
            auto mh=callback<ICoreWebView2WebMessageReceivedEventHandler,ICoreWebView2*,ICoreWebView2WebMessageReceivedEventArgs*>([](ICoreWebView2* sender,auto args){ViewScope scope(sender);receive(args);return S_OK;});view->add_WebMessageReceived(mh,&token);mh->Release();
            auto historyChanged=callback<ICoreWebView2HistoryChangedEventHandler,ICoreWebView2*,IUnknown*>([](ICoreWebView2* sender,IUnknown*){ViewScope scope(sender);pushNavigationState();if(scope.active)chromePush();return S_OK;});view->add_HistoryChanged(historyChanged,&token);historyChanged->Release();
            auto sourceChanged=callback<ICoreWebView2SourceChangedEventHandler,ICoreWebView2*,ICoreWebView2SourceChangedEventArgs*>([](ICoreWebView2* sender,auto args){ViewScope scope(sender);
                syncTabSource(sender);BOOL document{};args->get_IsNewDocument(&document);
                if(spareTab&&spareTab->view==sender&&spareTab->prewarmReady)
                    checkPrewarmSource(spareTab,currentSource(spareTab));
                if(document){if(auto* tab=tabForView(sender)){
                    clearNativePip(tab,false);
                    if(tab->webFullscreen){tab->webFullscreen=false;if(scope.active){dockSync();chromeExecute(L"window.BiliSpace?.setWebFullscreen?.(false)");}}
                }}
                else if(scope.active)chromePush();
                return S_OK;
            });view->add_SourceChanged(sourceChanged,&token);sourceChanged->Release();
            auto nh=callback<ICoreWebView2NavigationStartingEventHandler,ICoreWebView2*,ICoreWebView2NavigationStartingEventArgs*>([](ICoreWebView2* sender,auto args){ViewScope scope(sender);
                LPWSTR u{};args->get_Uri(&u);std::wstring uri=u?u:L"";CoTaskMemFree(u);
                BOOL redirected{};args->get_IsRedirected(&redirected);bool history=false;ICoreWebView2NavigationStartingEventArgs3* a3{};
                if(spareTab&&spareTab->view==sender&&!spareTab->prewarmKey.empty()){
                    UINT64 id{};
                    if(SUCCEEDED(args->get_NavigationId(&id)))startPrewarmNavigation(spareTab,id,uri,redirected);
                }
                if(SUCCEEDED(args->QueryInterface(IID_ICoreWebView2NavigationStartingEventArgs3,reinterpret_cast<void**>(&a3)))&&a3){
                    COREWEBVIEW2_NAVIGATION_KIND kind=COREWEBVIEW2_NAVIGATION_KIND_NEW_DOCUMENT;
                    if(SUCCEEDED(a3->get_NavigationKind(&kind)))history=kind!=COREWEBVIEW2_NAVIGATION_KIND_NEW_DOCUMENT;
                    a3->Release();
                }
                if(!history&&routeTabNavigation(sender,uri)){args->put_Cancel(TRUE);return S_OK;}
                auto direct=localeRedirect(sender,uri,redirected,history);if(!direct.empty()){args->put_Cancel(TRUE);sender->Navigate(direct.c_str());return S_OK;}
                if(scope.active&&uri.rfind(L"https://",0)==0)chromePush(uri);
                log((testing?"test navigation starting: ":"navigation starting: ")+utf8(uri.substr(0,60)));
                const bool gateDocument=updateRequired&&updateGateNavigationPending&&uri.rfind(L"data:text/html;charset=utf-8;base64,",0)==0;
                if(updateRequired&&uri!=L"about:blank"){if(gateDocument)updateGateNavigationPending=false;else{args->put_Cancel(TRUE);return S_OK;}}
                bool local=gateDocument||(updateRequired&&uri==L"about:blank")||(!startupTarget.empty()&&(uri.rfind(L"about:blank",0)==0||uri.rfind(L"data:text/html",0)==0))||uri.rfind(L"https://bili-space.local/",0)==0;
                bool site=uri.rfind(L"https://b23.tv/",0)==0;for(auto host:{L"www.bilibili.com",L"search.bilibili.com",L"space.bilibili.com",L"passport.bilibili.com",L"account.bilibili.com",L"live.bilibili.com",L"t.bilibili.com",L"message.bilibili.com",L"manga.bilibili.com"})if(uri.rfind(std::wstring(L"https://")+host+L"/",0)==0)site=true;
                if(!local&&!site){args->put_Cancel(TRUE);if(uri.rfind(L"https://",0)==0)ShellExecuteW(nullptr,L"open",uri.c_str(),nullptr,nullptr,SW_SHOWNORMAL);}
                else{if(site||(testing&&uri.rfind(L"https://bili-space.local/",0)==0)){if(scope.active){surfaceCommitted=false;surfaceWaiting=false;}}execute("window.BiliSpace?.beginNavigation("+json(utf8(uri)).dump()+")");}
                return S_OK;
            });view->add_NavigationStarting(nh,&token);nh->Release();
            // The bundled static files live on s1. Only documents can be served by the per-account page cache.
            // Audio/video ranges and unrelated API traffic must not take a synchronous trip to the UI thread.
            view->AddWebResourceRequestedFilter(L"https://s1.hdslb.com/*",COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
            // 精简页面拦下的埋点上报和广告采集（localShell::unwanted）也只登记这两个域名，不再让每个请求都绕到界面线程。
            for(const auto* pattern:{L"https://data.bilibili.com/*",L"https://cm.bilibili.com/*"})view->AddWebResourceRequestedFilter(pattern,COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
            // Only the home view shows the pages kept in the per-account document cache. A video view never does (its site
            // pages return to home), so its document requests and responses skip the trip through this UI thread.
            if(pageCache)for(const auto* pattern:{L"https://www.bilibili.com/*",L"https://t.bilibili.com/*",L"https://space.bilibili.com/*",L"https://message.bilibili.com/*"})
                view->AddWebResourceRequestedFilter(pattern,COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT);
            auto localResource=callback<ICoreWebView2WebResourceRequestedEventHandler,ICoreWebView2*,ICoreWebView2WebResourceRequestedEventArgs*>([env](ICoreWebView2*,auto args){localShell::handle(args,env);return S_OK;});view->add_WebResourceRequested(localResource,&token);localResource->Release();
            if(pageCache){auto cacheResponse=callback<ICoreWebView2WebResourceResponseReceivedEventHandler,ICoreWebView2*,ICoreWebView2WebResourceResponseReceivedEventArgs*>([](ICoreWebView2*,auto args){localShell::observe(args);return S_OK;});ICoreWebView2_2* responseEvents{};if(SUCCEEDED(view->QueryInterface(__uuidof(ICoreWebView2_2),reinterpret_cast<void**>(&responseEvents)))){responseEvents->add_WebResourceResponseReceived(cacheResponse,&token);responseEvents->Release();}cacheResponse->Release();}
            auto ph=callback<ICoreWebView2NewWindowRequestedEventHandler,ICoreWebView2*,ICoreWebView2NewWindowRequestedEventArgs*>([env](ICoreWebView2* sender,auto args){ViewScope scope(sender);LPWSTR uri{};args->get_Uri(&uri);if(uri){if(authProvider50(uri))authPopup50(env,args);else{args->put_Handled(TRUE);if(!viewScopeActive||videoTabKey(uri).empty()||!routeTabNavigation(sender,uri))sender->Navigate(uri);}CoTaskMemFree(uri);}return S_OK;});view->add_NewWindowRequested(ph,&token);ph->Release();
            auto fh=callback<ICoreWebView2ContainsFullScreenElementChangedEventHandler,ICoreWebView2*,IUnknown*>([](ICoreWebView2* sender,IUnknown*){ViewScope scope(sender);BOOL on{};sender->get_ContainsFullScreenElement(&on);if(!scope.active){if(on||!full)return S_OK;BOOL visible{};if(activeTab&&activeTab->view)activeTab->view->get_ContainsFullScreenElement(&visible);if(visible)return S_OK;}if(testing)log(std::string("fullscreen event ")+(on?"on":"off")+(scope.active?"":" (background page)"));toggleFull(on);return S_OK;});view->add_ContainsFullScreenElementChanged(fh,&token);fh->Release();
            auto ready=callback<ICoreWebView2NavigationCompletedEventHandler,ICoreWebView2*,ICoreWebView2NavigationCompletedEventArgs*>([](ICoreWebView2* sender,auto args){ViewScope scope(sender);
                BOOL success{};args->get_IsSuccess(&success);
                if(spareTab&&spareTab->view==sender){
                    // 旧导航的失败也不能给当前备用页加载离线提示。
                    UINT64 id{};
                    if(FAILED(args->get_NavigationId(&id))||spareTab->prewarmNavigation!=id)return S_OK;
                    int status{};
                    ICoreWebView2NavigationCompletedEventArgs2* details{};
                    if(SUCCEEDED(args->QueryInterface(__uuidof(ICoreWebView2NavigationCompletedEventArgs2),reinterpret_cast<void**>(&details)))&&details){
                        details->get_HttpStatusCode(&status);
                        details->Release();
                    }
                    if(!finishPrewarmNavigation(spareTab,id,success,status,currentSource(spareTab)))return S_OK;
                }
                COREWEBVIEW2_WEB_ERROR_STATUS status{};
                // A superseded preload can be cancelled after its view has been promoted for another video.
                if(!success){args->get_WebErrorStatus(&status);if(status==COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED)return S_OK;}
                if(!scope.active)revealPendingTab(tabForView(sender));else chromePush();
                if(!success){if(offlineStatus(status)){LPWSTR src{};sender->get_Source(&src);std::wstring failed=src?src:L"";CoTaskMemFree(src);if(showOfflinePage(sender,failed)){if(scope.active){surfaceWaiting=false;KillTimer(windowHandle,75);KillTimer(windowHandle,76);controller->put_IsVisible(TRUE);}execute("window.BiliSpace?.setLoading(false)");log("navigation offline");return S_OK;}}}if(testing&&!success){COREWEBVIEW2_WEB_ERROR_STATUS error{};args->get_WebErrorStatus(&error);log("test navigation error: "+std::to_string(int(error)));}if(!IsWindowVisible(windowHandle))execute("window.BiliSpace?.pauseForTray()");if(success){if(scope.active)surfaceCommitted=true;execute("window.__bsPaintReady?.()");}else if(scope.active){surfaceWaiting=false;KillTimer(windowHandle,75);KillTimer(windowHandle,76);controller->put_IsVisible(TRUE);}if(success&&!startupTarget.empty()){LPWSTR source{};webview->get_Source(&source);std::wstring current=source?source:L"";CoTaskMemFree(source);if(current.rfind(L"about:blank",0)==0||current.rfind(L"data:text/html",0)==0)SetTimer(windowHandle,73,lifecyclePreview?1200:180,nullptr);}execute(success?"window.BiliSpace?.setLoading(false)":"window.BiliSpace?.setLoading(false,true)");if(viewScopeActive)chromeExecute(L"window.BiliSpace?.clearSearchBusy?.()");if(success){noteFirstHomeNavigation(sender);log("navigation completed");}else{COREWEBVIEW2_WEB_ERROR_STATUS why{};args->get_WebErrorStatus(&why);LPWSTR at{};sender->get_Source(&at);std::string where=at?utf8(at).substr(0,80):"";CoTaskMemFree(at);log("navigation failed: status "+std::to_string(int(why))+" "+where);}return S_OK;});view->add_NavigationCompleted(ready,&token);ready->Release();
}
#include "startup49.hpp"

LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    if(windowsMediaMessage(msg,wp,lp))return 0;
    // 启动时的本地导航（home_start.hpp）：网页出画面之前由窗口自己按记录画导航、接点击
    if(homeStart::showing){
        if(msg==WM_PAINT&&homeStart::paint(hwnd))return 0;
        if(msg==WM_ERASEBKGND)return 1;
        if(msg==WM_TIMER&&homeStart::timer(wp))return 0;
        if(msg==WM_SIZE||msg==WM_DPICHANGED)homeStart::moved(msg);
        if(msg==WM_SETCURSOR&&LOWORD(lp)==HTCLIENT&&homeStart::cursor(hwnd))return TRUE;
#ifndef BILI_LEGACY_WIN7
        // 落在本地导航上的触摸和触控笔不交给（还看不见的）网页，系统会把它们转成鼠标消息
        if((msg==WM_POINTERDOWN||msg==WM_POINTERUP||msg==WM_POINTERUPDATE)&&homeStart::pointer(hwnd,wp))return DefWindowProcW(hwnd,msg,wp,lp);
#endif
        if(homeStart::mouse(hwnd,msg,wp,lp))return 0;
    }
    // Visual hosting has no WebView child window, so pointer input and the cursor are forwarded to the visible view.
#ifndef BILI_LEGACY_WIN7
    // 触摸和触控笔交给网页；鼠标的指针消息不处理，照旧走下面的鼠标消息
    if((msg==WM_POINTERDOWN||msg==WM_POINTERUP||msg==WM_POINTERUPDATE||msg==WM_POINTERENTER||msg==WM_POINTERLEAVE||msg==WM_POINTERCAPTURECHANGED)&&comp::forwardPointer(hwnd,msg,wp))return 0;
#endif
    if(((msg>=WM_MOUSEFIRST&&msg<=WM_MOUSELAST)||msg==WM_MOUSELEAVE)&&comp::forwardMouse(hwnd,msg,wp,lp))return 0;
    if(msg==WM_SETCURSOR&&LOWORD(lp)==HTCLIENT&&comp::setCursor())return TRUE;
    if(msg==taskbarCreated&&!testing){installTray();return 0;}
    if(msg==newsMessage){std::unique_ptr<std::string> raw(reinterpret_cast<std::string*>(lp));newsBusy=false;newsFetchedAt=GetTickCount64();if(!raw->empty())newsCache=cleanNews(*raw);pushNews();return 0;}
    if(msg==trayMessage){
        if(lp==NIN_BALLOONUSERCLICK){auto url=communityNotificationClick();if(!url.empty()&&webview)webview->Navigate(wide(url).c_str());return 0;}
        if(lp==WM_LBUTTONDBLCLK){restoreFromTray();return 0;}
        if(lp==WM_RBUTTONUP||lp==WM_CONTEXTMENU){
            const auto& t=trayLabels();HMENU menu=CreatePopupMenu();AppendMenuW(menu,MF_STRING,1,t[0]);
            AppendMenuW(menu,MF_STRING,2,t[1]);AppendMenuW(menu,MF_STRING,4,t[2]);AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            AppendMenuW(menu,MF_STRING,3,t[3]);POINT pt{};GetCursorPos(&pt);SetForegroundWindow(hwnd);
            auto selected=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,0,hwnd,nullptr);DestroyMenu(menu);
            if(selected==1)restoreFromTray();else if(selected==4){restoreFromTray();executeEverywhere("window.BiliSpace?.openFeedback?.()");}else if(selected==2){closeNativePipForTray();execute("window.BiliSpace?.pauseForTray()");ShowWindow(hwnd,SW_HIDE);}else if(selected==3){trayExitRequested=true;PostMessageW(hwnd,WM_CLOSE,0,0);}
            PostMessageW(hwnd,WM_NULL,0,0);return 0;
        }
    }
    switch(msg){
    case WM_HOTKEY:
        if(wp!=bossHotkeyId)break;
        if(!bossHotkeyRegistered||trayExitRequested||closePending)return 0;
        if(bossHotkeyHidden||!IsWindowVisible(hwnd)||IsIconic(hwnd)){restoreFromTray();return 0;}
        if(!trayReady&&!testing)installTray();
        bossHotkeyHidden=true;ShowOwnedPopups(hwnd,FALSE);
        upNotify::destroy();closeNativePipForTray();
        execute("window.BiliSpace?.pauseForTray?.()");
        ShowWindow(hwnd,SW_HIDE);
        trayMemory(true);
        return 0;
    case pluginReplyMessage:nativeReplyArrived(lp);return 0;
    case feedbackReplyMessage:{std::unique_ptr<json> result(reinterpret_cast<json*>(lp));if(result)executeEverywhere("window.BiliSpace?.feedbackResult?.("+result->dump()+")");return 0;}
    case updateReplyMessage:{std::unique_ptr<json> result(reinterpret_cast<json*>(lp));if(result)acceptUpdate(*result);return 0;}
    case commentImageReplyMessage:executeEverywhere(wp?"window.BiliSpace?.commentImageSaveResult?.(true)":"window.BiliSpace?.commentImageSaveResult?.(false)");return 0;
    case downloadReplyMessage:{
        std::unique_ptr<DownloadReply> reply(reinterpret_cast<DownloadReply*>(lp));
        if(reply&&wp==2){if(queueDownloadProgress(json::parse(reply->message)))return 0;executeEverywhere("window.BiliSpace?.downloadProgress("+reply->message+")");return 0;}
        if(reply&&wp==1){if(queueDownloadPhase(reply->message))return 0;executeEverywhere("window.BiliSpace?.downloadPhase("+json(reply->message).dump()+")");return 0;}
        if(reply&&finishQueuedDownload(reply->ok,reply->message))return 0;
        if(reply)executeEverywhere("window.BiliSpace?.downloadResult("+json({{"ok",reply->ok},{"message",reply->message}}).dump()+")");
        return 0;
    }
    case WM_ACTIVATE:
        if(LOWORD(wp)!=WA_INACTIVE&&!HIWORD(wp))PostMessageW(hwnd,restoreWebFocusMessage,0,0);
        break;
    case WM_SETFOCUS:PostMessageW(hwnd,restoreWebFocusMessage,0,0);return 0;
    case restoreWebFocusMessage:restoreWebFocus();return 0;
    case WM_PAINT:if(surfaceWaiting){PAINTSTRUCT ps{};HDC dc=BeginPaint(hwnd,&ps);RECT r{};GetClientRect(hwnd,&r);auto bg=CreateSolidBrush(surfaceDark?RGB(22,22,24):RGB(250,250,250));FillRect(dc,&r,bg);DeleteObject(bg);SetGraphicsMode(dc,GM_ADVANCED);double a=(GetTickCount64()-surfaceStart)*6.283185307/700.;XFORM transform{FLOAT(cos(a)),FLOAT(sin(a)),FLOAT(-sin(a)),FLOAT(cos(a)),FLOAT((r.right-r.left)/2),FLOAT((r.bottom-r.top)/2)};SetWorldTransform(dc,&transform);auto brush=CreateSolidBrush(RGB(251,114,153));auto pen=CreatePen(PS_SOLID,3,RGB(251,114,153));auto oldBrush=SelectObject(dc,brush),oldPen=SelectObject(dc,pen);RoundRect(dc,-23,-16,23,18,8,8);MoveToEx(dc,-12,-28,nullptr);LineTo(dc,0,-18);LineTo(dc,12,-28);auto white=CreateSolidBrush(RGB(255,255,255));RECT eye1{-12,-4,-8,6},eye2{8,-4,12,6};FillRect(dc,&eye1,white);FillRect(dc,&eye2,white);DeleteObject(white);SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(brush);DeleteObject(pen);ModifyWorldTransform(dc,nullptr,MWT_IDENTITY);EndPaint(hwnd,&ps);return 0;}break;
    case WM_CLIPBOARDUPDATE:if(!testing)checkClipboardVideo();return 0;
    case WM_NCCALCSIZE:
        if(full&&wp)return 0;
        if(wp){
            auto bounds=reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);const LONG top=bounds->rgrc[0].top;
            auto result=DefWindowProcW(hwnd,msg,wp,lp);
            // Keep side/bottom system resize borders, not the raised top frame.
            bounds->rgrc[0].top=top+(IsZoomed(hwnd)?GetSystemMetrics(SM_CYFRAME)+GetSystemMetrics(SM_CXPADDEDBORDER):0);
            return result;
        }break;
    case WM_NCHITTEST:{
        RECT r;GetWindowRect(hwnd,&r);int x=GET_X_LPARAM(lp),y=GET_Y_LPARAM(lp),b=IsZoomed(hwnd)||full?0:6;
        // 左右和下边在窗口外还有一圈系统留的隐形边框可以抓，上边没有；高分屏上 6 个物理像素几乎碰不到，上边按缩放加宽。
        const int top=b?std::max(8,int(9*windowDpiScale(hwnd))):0;
        bool l=x<r.left+b,t=y<r.top+top,rr=x>=r.right-b,bb=y>=r.bottom-b;
        if(t&&l)return HTTOPLEFT;if(t&&rr)return HTTOPRIGHT;if(bb&&l)return HTBOTTOMLEFT;if(bb&&rr)return HTBOTTOMRIGHT;
        if(l)return HTLEFT;if(rr)return HTRIGHT;if(t)return HTTOP;if(bb)return HTBOTTOM;
        // 窗口内其余地方都交给网页。不能落到 DefWindowProc：窗口还带着标题栏样式，Windows 10 上它会把右上角
        // 原本系统按钮的位置算成 HTMINBUTTON/HTMAXBUTTON/HTCLOSE，点击变成非客户区消息、到不了页面，
        // 客户端自己的最小化/最大化/关闭就点不动了（反馈：Win10 右上角三个按钮没反应）。
        {POINT p{x,y};ScreenToClient(hwnd,&p);RECT c;GetClientRect(hwnd,&c);if(PtInRect(&c,p))return HTCLIENT;}
        break;
    }
    case WM_GETMINMAXINFO:{auto p=reinterpret_cast<MINMAXINFO*>(lp);p->ptMinTrackSize={pip?160:480,pip?90:320};return 0;}
    case dockActionMessage:dockAction(wp,lp);return 0;
    // Maximize and restore jump the size in one step; a page that is busy at that moment can keep showing its old-size frame
    // with the rest of the window empty. Shortly after such a jump the page is nudged to draw a fresh frame at the final size.
    case WM_SIZE:{static WPARAM lastKind=SIZE_RESTORED;fullFollow();const double sizeAt=perfMs();static double prevSize=0;if(sizeMoving){dragStats.sizes++;if(prevSize>0)dragStats.maxGap=std::max(dragStats.maxGap,sizeAt-prevSize);prevSize=sizeAt;}else prevSize=0;
        // 拖动改大小：页面最多跟着屏幕刷新率（约 16ms 一次）改大小。每 50ms 一次太慢、一顿一顿；每一步都改又太多
        // （真实拖动一秒几百步），浏览器来不及重新排版，反而更卡。多出来的步合并，最后一步由计时器补上。
        // 拖边框改大小时，网页内容不跟着一步步重新排版重绘（每次都要重画整个画面，真实拖动一秒几百步，怎么都跟不上）：
        // 第一次改大小时把网页铺到整块屏幕那么大，拖动中窗口只是露出或遮住它的一部分，松手再按最终大小排一次（只是挪窗口不会走到这里）
        if(sizeMoving&&!sizeHeld&&!full&&!pip&&controller&&wp==SIZE_RESTORED){MONITORINFO mi{sizeof(mi)};if(GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&mi)){RECT rc;GetClientRect(hwnd,&rc);
            RECT big{0,0,std::max<LONG>(rc.right,mi.rcWork.right-mi.rcWork.left),std::max<LONG>(rc.bottom,mi.rcWork.bottom-mi.rcWork.top)};controller->put_Bounds(big);sizeHeld=true;}}
        if(sizeMoving&&sizeHeld&&!full){chromePlace();}else if(sizeMoving&&!full&&GetTickCount64()-lastSizeFit<16){chromePlace();if(!sizeFitPending){sizeFitPending=true;SetTimer(hwnd,7773,16,nullptr);}}else{KillTimer(hwnd,7773);sizeFitPending=false;lastSizeFit=GetTickCount64();fit();if(sizeMoving){const double d=perfMs()-sizeAt;dragStats.fits++;dragStats.fitTotal+=d;dragStats.fitMax=std::max(dragStats.fitMax,d);}}dockLayout();if(wp!=lastKind&&wp!=SIZE_MINIMIZED&&!full&&fullPhase==FullPhase::idle){SetTimer(hwnd,7756,140,nullptr);SetTimer(hwnd,7758,600,nullptr);}if(wp!=SIZE_MINIMIZED)lastKind=wp;return 0;}
    case WM_ERASEBKGND:{RECT r{};GetClientRect(hwnd,&r);auto bg=CreateSolidBrush(full?RGB(0,0,0):surfaceDark?RGB(22,22,24):RGB(250,250,250));FillRect(reinterpret_cast<HDC>(wp),&r,bg);DeleteObject(bg);return 1;}
    // Every view learns that the window moved, so its popups (select lists, IME candidates, tooltips) open in the right place.
    case WM_MOVE:{taskGroup::moved();fullFollow();for(auto t:tabs)if(t->controller&&!t->closed)t->controller->NotifyParentWindowPositionChanged();if(chromeHost::ctl)chromeHost::ctl->NotifyParentWindowPositionChanged();dockLayout();break;}
    case WM_SHOWWINDOW:case WM_WINDOWPOSCHANGED:dockLayout();break;
    case WM_SETTINGCHANGE:{static double text=comp::textScaleFactor();const double now=comp::textScaleFactor();if(now!=text){text=now;comp::applyScaleToAll();fit();}break;}
    case WM_DPICHANGED:{comp::applyScaleToAll();auto r=reinterpret_cast<RECT*>(lp);SetWindowPos(hwnd,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);fit();return 0;}
    case WM_ENTERSIZEMOVE:sizeMoving=true;dragStats=DragStats{};break;
    case WM_EXITSIZEMOVE:{sizeMoving=false;if(sizeHeld){sizeHeld=false;fit();}if(dragStats.sizes){char line[200];snprintf(line,sizeof line,"drag stats: %d size steps, longest wait between steps %.0f ms, %d page fits, fit total %.0f ms, slowest fit %.0f ms",dragStats.sizes,dragStats.maxGap,dragStats.fits,dragStats.fitTotal,dragStats.fitMax);log(line);}KillTimer(hwnd,7773);lastSizeFit=GetTickCount64();fit();RECT r{};GetWindowRect(hwnd,&r);log("native edge drag end: "+std::to_string(r.right-r.left)+"x"+std::to_string(r.bottom-r.top));return 0;}
    case WM_CLOSE:log(std::string("close requested, ")+(closeToTray()?"to tray":"exit"));if(updateRequired){DestroyWindow(hwnd);return 0;}if(pip&&!trayExitRequested){togglePip(false);return 0;}if(testing&&!lifecyclePreview&&!trayReady){DestroyWindow(hwnd);return 0;}if(!closePending){rememberWindow();if(closeToTray()){closeNativePipForTray();execute("window.BiliSpace?.pauseForTray()");}closePending=true;GetWindowRect(hwnd,&closeRect);ShowWindow(hwnd,SW_HIDE);PostMessageW(hwnd,WM_APP+72,0,0);}return 0; // 没有关闭动画：窗口先消失，收尾在后面做
    case WM_TIMER:if(wp==memoryPressureTimer){pollMemoryPressure();taskGroup::sync();return 0;}if(wp==7790){account50::snapshot();return 0;}if(wp==7772){flushConfig();return 0;}if(wp==homeStart::saveTimer){homeStart::saveNow();return 0;}if(wp==7773){KillTimer(hwnd,wp);sizeFitPending=false;lastSizeFit=GetTickCount64();fit();return 0;}if(wp==7770){double t=std::min(1.0,(GetTickCount64()-zoomStart)/200.0),e=1-std::pow(1-t,3);
        if(!zoomCtl||!activeTab||activeTab->controller!=zoomCtl||full){KillTimer(hwnd,wp);zoomAnimating=false;return 0;}
        double z=zoomFrom+(zoomTo-zoomFrom)*e;zoomCtl->put_ZoomFactor(z);chromeZoom(z);if(t>=1){KillTimer(hwnd,wp);zoomAnimating=false;if(spareTab&&spareTab->controller&&spareTab->controller!=zoomCtl)matchZoom(spareTab->controller);}return 0;}if(wp==7765){returnFromFull();return 0;}if(wp==7766){KillTimer(hwnd,wp);if(fullPhase==FullPhase::entering&&liveReady)finishEnter();return 0;}if(wp==7767){KillTimer(hwnd,wp);if(fullExitCrossfade){fullExitCrossfade=false;comp::settleContent();comp::clearUnder(false);fullSettledAt=GetTickCount64();dockLayout();}return 0;}if(wp==7762){KillTimer(hwnd,wp);comp::settleChrome();return 0;}if(wp==7761){KillTimer(hwnd,wp);if(fullPhase==FullPhase::entering&&cropGrowing){liveReady=true;if(GetTickCount64()>=growUntil)finishEnter();}else fullscreenReady({});return 0;}if(wp==7760){KillTimer(hwnd,wp);comp::settleContent();if(fullPhase==FullPhase::entering){fullPhase=FullPhase::entered;comp::clearUnder(true);comp::settleChrome();fullSettledAt=GetTickCount64();}return 0;}if(wp==7756||wp==7758){KillTimer(hwnd,wp);if(controller&&!IsIconic(hwnd)){RECT rc{};GetClientRect(hwnd,&rc);RECT shy=rc;shy.bottom=std::max(rc.top,rc.bottom-1);controller->put_Bounds(shy);controller->put_Bounds(rc);controller->NotifyParentWindowPositionChanged();}chromePlace();return 0;}if(wp==pendingRevealTimer){KillTimer(hwnd,pendingRevealTimer);revealPendingTabs();return 0;}if(wp==spareTimer){KillTimer(hwnd,spareTimer);warmSpareTab();return 0;}if(wp==prewarmDropTimer){KillTimer(hwnd,prewarmDropTimer);dropPrewarm();return 0;}if(wp==75){if(surfaceWaiting)InvalidateRect(hwnd,nullptr,FALSE);return 0;}if(wp==76){KillTimer(hwnd,75);KillTimer(hwnd,76);surfaceWaiting=false;if(controller)controller->put_IsVisible(TRUE);execute("window.BiliSpace?.surfaceRevealed?.()");return 0;}if(wp==73){KillTimer(hwnd,73);auto target=startupTarget;startupTarget.clear();if(webview&&!target.empty()){markCrashMilestone("load home after splash");webview->Navigate(target.c_str());}return 0;}break;
    case WM_APP+72:if(!closePending)return 0;closePending=false;if(closeToTray()){if(!trayReady&&!testing)installTray();if(trayReady){execute("window.BiliSpace?.pauseForTray()");ShowWindow(hwnd,SW_HIDE);SetWindowPos(hwnd,nullptr,closeRect.left,closeRect.top,closeRect.right-closeRect.left,closeRect.bottom-closeRect.top,SWP_NOZORDER|SWP_NOACTIVATE);windowRemembered=false;trayMemory(true);return 0;}}DestroyWindow(hwnd);return 0;
    // Shutdown/restart/sign-out: close the browser views properly so WebView2 writes its cookies (the login) to disk
    // instead of being killed mid-write, which left some users signed out after every boot.
    case WM_QUERYENDSESSION:savePendingConfig();homeStart::saveNow();account50::snapshot();return TRUE;
    case WM_ENDSESSION:if(wp){savePendingConfig();log("session ending: closing views");DestroyWindow(windowHandle);}return 0;
    case WM_DESTROY:log("window closed"); // 日志里没有这一行就说明是异常退出
        if(bossHotkeyRegistered){UnregisterHotKey(hwnd,bossHotkeyId);bossHotkeyRegistered=false;}savePendingConfig();homeStart::saveNow();stopMemoryPressureMonitor();installUpdateAfterExit();upNotify::destroy();if(!windowRemembered)rememberWindow();{auto popups=authPopups50;for(auto h:popups)if(IsWindow(h))DestroyWindow(h);}dock::shutdown();chromeClose();closeAllTabs();comp::shutdown();windowsMediaShutdown();shutdownDownloader();RemoveClipboardFormatListener(hwnd);if(trayReady){Shell_NotifyIconW(NIM_DELETE,&trayIcon);trayReady=false;}stopProxy();if(controller){controller->Close();controller->Release();controller=nullptr;}if(webview){webview->Release();webview=nullptr;}if(authEnvironment50){authEnvironment50->Release();authEnvironment50=nullptr;}PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
// 启动时浏览器组件打不开（多半是上次留下的 WebView2 进程还没退干净：刚关、崩溃、后台更新、改了代理）：
// 先悄悄重开自己，最多两次、每次等 2.5 秒；还不行再提示，并且只有真没装 WebView2 才叫人去装。
int startupRetry=0;std::wstring startupCommand;
bool retryStartup(const std::string& what,HRESULT hr){
    char code[16];snprintf(code,sizeof(code),"0x%08lX",static_cast<unsigned long>(hr));log(what+" "+code+(startupRetry<2?" (retrying)":""));
    if(startupRetry<2){
        wchar_t self[MAX_PATH]{};GetModuleFileNameW(nullptr,self,MAX_PATH);
        auto args=startupCommand;auto at=args.find(L"--startup-retry=");if(at!=std::wstring::npos)args.erase(at,args.find(L' ',at)==std::wstring::npos?std::wstring::npos:args.find(L' ',at)-at+1);
        std::wstring line=L"\""+std::wstring(self)+L"\" "+args+L" --startup-retry="+std::to_wstring(startupRetry+1);
        STARTUPINFOW si{sizeof(si)};PROCESS_INFORMATION pi{};
        if(CreateProcessW(nullptr,line.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)){CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return true;}
    }
    return false;
}
void startupFailed(HRESULT hr){
    using Version=HRESULT(STDAPICALLTYPE*)(PCWSTR,LPWSTR*);LPWSTR installed{};bool present=false;
    if(auto dll=GetModuleHandleW(L"WebView2Loader.dll"))if(auto get=reinterpret_cast<Version>(GetProcAddress(dll,"GetAvailableCoreWebView2BrowserVersionString"))){present=SUCCEEDED(get(nullptr,&installed))&&installed;if(installed)CoTaskMemFree(installed);}
    wchar_t code[16];swprintf(code,16,L"0x%08lX",static_cast<unsigned long>(hr));
    if(!present){
        // 随包附带了微软的 WebView2 安装程序：问一下，装好后重新打开客户端
        auto setup=root/L"runtime"/L"MicrosoftEdgeWebview2Setup.exe";std::error_code ec;
        if(fs::exists(setup,ec)&&MessageBoxW(windowHandle,L"这台电脑还没有 Microsoft Edge WebView2 运行库，Bili-Space 需要它才能显示页面。\n\n现在安装吗？（约 2 分钟，需要联网）",L"Bili-Space",MB_YESNO|MB_ICONINFORMATION)==IDYES){
            SHELLEXECUTEINFOW run{sizeof(run)};run.fMask=SEE_MASK_NOCLOSEPROCESS;run.lpFile=setup.c_str();run.lpParameters=L"/install";run.nShow=SW_SHOWNORMAL;
            if(ShellExecuteExW(&run)&&run.hProcess){WaitForSingleObject(run.hProcess,INFINITE);CloseHandle(run.hProcess);
                wchar_t self[MAX_PATH]{};GetModuleFileNameW(nullptr,self,MAX_PATH);ShellExecuteW(nullptr,L"open",self,nullptr,nullptr,SW_SHOWNORMAL);}
        }else MessageBoxW(windowHandle,L"没有找到 Microsoft Edge WebView2 运行库，请安装 WebView2 Evergreen Runtime 后重试。",L"Bili-Space 启动失败",MB_OK|MB_ICONERROR);
    }
    else MessageBoxW(windowHandle,(std::wstring(L"浏览器组件暂时打不开（错误码 ")+code+L"）。\n\n请在任务管理器里结束所有 Bili-Space 和 msedgewebview2 进程后再打开；还不行就重启电脑。登录数据不会被清除。").c_str(),L"Bili-Space 启动失败",MB_OK|MB_ICONERROR);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR command,int){
    if(auto result=runUpdateWorker(command);result>=0)return result;
    // A quiet update may still be installing from the last quit; start once it is done (it gives up after two minutes).
    if(HANDLE installing=OpenMutexW(SYNCHRONIZE,FALSE,L"Local\\BiliSpaceUpdateInstalling")){WaitForSingleObject(installing,120000);CloseHandle(installing);}
    // 重试启动：等上一个实例和它的浏览器进程退干净
    startupCommand=command?command:L"";if(auto at=startupCommand.find(L"--startup-retry=");at!=std::wstring::npos){startupRetry=_wtoi(startupCommand.c_str()+at+16);Sleep(2500);}
    using DpiAwareness=BOOL(WINAPI*)(HANDLE);
    auto dpi=reinterpret_cast<DpiAwareness>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext"));
    if(dpi)dpi(reinterpret_cast<HANDLE>(-4));
    auto args=std::wstring(command);auto wait=args.find(L"--wait-parent=");if(wait!=std::wstring::npos){DWORD id=wcstoul(args.c_str()+wait+14,nullptr,10);auto parent=OpenProcess(SYNCHRONIZE,FALSE,id);if(parent){WaitForSingleObject(parent,15000);CloseHandle(parent);Sleep(1200);}}
    std::wstring resumeUrl;{auto start=args.find(L"--resume=\"");if(start!=std::wstring::npos){start+=10;auto end=args.find(L'"',start);if(end!=std::wstring::npos)resumeUrl=args.substr(start,end-start);}}
    WSADATA sockets{};WSAStartup(MAKEWORD(2,2),&sockets);
    wchar_t exe[MAX_PATH];GetModuleFileNameW(nullptr,exe,MAX_PATH);root=fs::path(exe).parent_path();
    testing=std::wstring(command).find(L"--test")!=std::wstring::npos;lifecyclePreview=args.find(L"--lifecycle-preview")!=std::wstring::npos;
    if(!testing){auto existing=FindWindowW(L"BetterBiliSpace",L"Bili-Space");if(existing){DWORD instancePid{};GetWindowThreadProcessId(existing,&instancePid);AllowSetForegroundWindow(instancePid);PostMessageW(existing,trayMessage,0,WM_LBUTTONDBLCLK);return 0;}}
    PWSTR local{};SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&local);dataPath=testing?root/L".appdata":fs::path(local?local:L".")/L"BetterBiliSpace";CoTaskMemFree(local);installCrashRecorder();
    markCrashMilestone("prepare app data");
    try{if(!prepareAppData()){MessageBoxW(nullptr,L"应用数据目录不可写。请将完整程序目录放到可写位置后重试，原登录数据未改动。",L"Bili-Space 启动失败",MB_OK|MB_ICONERROR);return 2;}}catch(const std::exception&){MessageBoxW(nullptr,L"无法准备应用数据目录，原数据未改动。",L"Bili-Space 启动失败",MB_OK|MB_ICONERROR);return 2;}
    crashLogPath=(dataPath/L"runtime.log").wstring();
    if(testing&&args.find(L"--crash-test")!=std::wstring::npos){markCrashMilestone("crash test");log("startup: crash test");*static_cast<volatile int*>(nullptr)=1;}
    markCrashMilestone("load settings");
    config=defaults();gm=json::object();
    log(std::string("startup ")+appVersion+(testing?" test":" normal"));
    // No settings yet means a first install: the welcome tour greets it as new rather than as an update.
    loadSettings();
    if(testing&&std::wstring(command).find(L"--no-btr")!=std::wstring::npos)config["btr"]=false;
    log("startup: settings loaded");
    comp::prepareRenderingDevice(); // 全屏过渡用的 Direct3D 设备先在后台建着（composition56.hpp），不挡首页视图
    markCrashMilestone("start proxy");
    proxyEnabled=config.value("proxy",false);
    if(!proxyEnabled&&fs::exists(dataPath/L"proxy-enabled")){proxyEnabled=true;config["proxy"]=true;}
    if(!startProxy()){
        if(testing){log("proxy unavailable in test mode: "+proxyStatus);proxyEnabled=false;}
        else if(MessageBoxW(nullptr,wide(proxyStatus+"。是否以直连方式启动？选择“否”退出，客户端不会偷偷直连。").c_str(),L"代理未就绪",MB_YESNO|MB_ICONERROR)!=IDYES)return 1;
        else{proxyEnabled=false;config["proxy"]=false;save();}
    }
    std::wstring browserArgs=testing?L"--remote-debugging-port=9223 --disable-background-timer-throttling --disable-renderer-backgrounding --disable-backgrounding-occluded-windows --disable-features=CalculateNativeWinOcclusion":L"";
    if(!testing&&args.find(L"--diagnostics")!=std::wstring::npos)browserArgs=L"--remote-debugging-port=9224";
    // 测试默认关掉遮挡检测和后台降频，这会盖住正式版才有的问题（0.99 的黑屏就是这样漏过去的）；加 --release-args 用和正式版一样的参数测
    if(testing&&args.find(L"--release-args")!=std::wstring::npos)browserArgs=L"--remote-debugging-port=9223";
    browserArgs+=L" --autoplay-policy=no-user-gesture-required";
    // 让网页脚本引擎优先省内存：首页约省 70 MB，视频页约省 100 MB（两轮实测），首帧时间没有变化
    browserArgs+=L" --js-flags=--optimize-for-size";
    // 本地提供的 B 站脚本（assets/web-copy，经 WebResourceRequested 返回）默认拿不到 V8 字节码缓存，每个页面都要重新编译。
    // 打开 WebView2 的代码缓存后，第三次加载起直接用缓存：英国实测 3 个视频各 8 对，首帧中位数快 140–500 ms。
    browserArgs+=L" --enable-features=msWebView2CodeCache";
    if(testing){wchar_t extra[4096]{};if(GetEnvironmentVariableW(L"BILI_TEST_BROWSER_ARGS",extra,4096))browserArgs+=L" "+std::wstring(extra);} // 对比启动参数用，只在测试版里有
    if(proxyEnabled)browserArgs+=L" --proxy-server=http://127.0.0.1:"+std::to_wstring(proxyPort)+L" --proxy-bypass-list=bili-space.local;127.0.0.1;localhost";
    SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS",browserArgs.c_str());
    markCrashMilestone("create window");
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    WNDCLASSW wc{};wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1));wc.lpfnWndProc=proc;wc.hInstance=instance;wc.lpszClassName=L"BetterBiliSpace";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hbrBackground=CreateSolidBrush(RGB(20,20,22));RegisterClassW(&wc);
    // Keep DWM's standard taskbar transitions; WM_NCCALCSIZE hides only the title bar.
    // First launch (no remembered placement): 1192×812 at the system scale, centred; on a work area too small for it, the
    // whole window shrinks to 88% of the work area at the same proportions.
    RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    using SystemDpi=UINT(WINAPI*)();static auto systemDpi=reinterpret_cast<SystemDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForSystem"));const int dpiNow=systemDpi?int(systemDpi()):96;
    const int workW=work.right-work.left,workH=work.bottom-work.top,wantW=MulDiv(1192,dpiNow,96),wantH=MulDiv(812,dpiNow,96);
    const double fitScale=std::min({1.0,workW*.88/wantW,workH*.88/wantH});const int initialW=int(wantW*fitScale),initialH=int(wantH*fitScale);
    windowHandle=CreateWindowExW(0,wc.lpszClassName,testing?L"Bili-Space [test]":L"Bili-Space",WS_OVERLAPPEDWINDOW,work.left+(workW-initialW)/2,work.top+(workH-initialH)/2,initialW,initialH,nullptr,nullptr,instance,nullptr);
    SetWindowPos(windowHandle,nullptr,0,0,0,0,SWP_FRAMECHANGED|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    DWORD borderColor=0xFFFFFFFE;DwmSetWindowAttribute(windowHandle,34,&borderColor,sizeof(borderColor));
    BOOL dark=TRUE;DwmSetWindowAttribute(windowHandle,20,&dark,sizeof(dark));int corner=2;DwmSetWindowAttribute(windowHandle,33,&corner,sizeof(corner));
    if(!testing||(testing&&args.find(L"--tray-preview")!=std::wstring::npos))installTray();
    log("startup: window created");
    if(!testing&&!syncBossHotkey())log("boss hotkey registration failed: Alt+Q");
    startMemoryPressureMonitor();
    markCrashMilestone("initialize media");
    windowsMediaInit(windowHandle,[](const std::string& command){execute("window.BiliSpace?.mediaCommand("+json(command).dump()+")");});
    log("startup: media initialized");
    markCrashMilestone("create browser environment");
    homeStart::begin(resumeUrl.empty());
    ShowWindow(windowHandle,restoreWindow()?SW_SHOWMAXIMIZED:SW_SHOW);UpdateWindow(windowHandle);
    auto dll=LoadLibraryW((root/L"WebView2Loader.dll").c_str());
    using Create=HRESULT(STDAPICALLTYPE*)(PCWSTR,PCWSTR,ICoreWebView2EnvironmentOptions*,ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
    auto create=dll?reinterpret_cast<Create>(GetProcAddress(dll,"CreateCoreWebView2EnvironmentWithOptions")):nullptr;
    if(!create){MessageBoxW(windowHandle,L"WebView2Loader.dll 缺失，请使用完整 dist 目录。",L"启动失败",MB_OK|MB_ICONERROR);return 1;}
    auto envHandler=callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,HRESULT,ICoreWebView2Environment*>([resumeUrl](HRESULT hr,ICoreWebView2Environment* env){
        if(FAILED(hr)||!env){if(!retryStartup("WebView2 environment failed",hr))startupFailed(hr);DestroyWindow(windowHandle);return S_OK;}
        markCrashMilestone("create home view");
        log("startup: browser environment ready");
        LPWSTR browserVersion{};
        if(SUCCEEDED(env->get_BrowserVersionString(&browserVersion))&&browserVersion)log("WebView2 runtime: "+utf8(browserVersion));
        CoTaskMemFree(browserVersion);
        authEnvironment50=env;authEnvironment50->AddRef();
        // 有本地导航时顶栏层在首页视图建好、脚本注册完之后建（见下面的 injected），本地画的顶栏这期间照样能点；没有时照旧首页视图一建好就建
        const bool headerFirst=homeStart::showing;
        auto h=callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,HRESULT,ICoreWebView2Controller*>([resumeUrl,env,headerFirst](HRESULT hr,ICoreWebView2Controller* c){
            if(SUCCEEDED(hr)&&c)log("startup: home view created");if(FAILED(hr)||!c){if(!retryStartup("controller creation failed",hr))startupFailed(hr);DestroyWindow(windowHandle);return S_OK;}
            markCrashMilestone("wire home view");
            controller=c;controller->AddRef();setSurface(config.value("theme",std::string("dark"))!="light");controller->get_CoreWebView2(&webview);fit();applyZoom();PostMessageW(windowHandle,restoreWebFocusMessage,0,0);
            homeTab=new Tab;homeTab->controller=controller;homeTab->view=webview;homeTab->used=++tabClock;tabs.push_back(homeTab);activeTab=homeTab;
            wireView(controller,webview,env,true);if(!headerFirst)chromeHost::create(env);EventRegistrationToken token;
            auto injected=callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler,HRESULT,LPCWSTR>([resumeUrl,env,headerFirst](HRESULT hr,LPCWSTR id){if(testing)log("startup: injection registered");if(SUCCEEDED(hr)){injectionId=id;
                // 有本地导航时顶栏层等首页视图建好、脚本注册完再建：两个视图一起建，首页视图要多等约 0.1 秒（实测 0.20 对 0.08 秒），
                // 而顶栏那一条这期间由本地绘制占着，晚一点建看不出来。没有本地导航时照旧在首页视图建好时建（上面）。
                if(headerFirst)chromeHost::create(env);if(!testing)account50::restoreIfSignedOut();SetTimer(windowHandle,7790,10*60*1000,nullptr);if(loadRequiredUpdate()){homeStart::dismiss();markCrashMilestone("show required update");showRequiredUpdate();return S_OK;}std::wstring target=testing?L"https://bili-space.local/fixture.html":L"https://www.bilibili.com/";if(!testing&&trusted(resumeUrl))target=resumeUrl;markCrashMilestone("home navigation requested");log("initial navigate: "+utf8(target));scheduleSpare(3000);if(homeStart::showing||!homeStart::queued.empty()){
                // 本地导航还在（或用户已经在上面点了去处）：直接打开首页或点中的地址，不再经过启动页
                homeStart::requested=true;
                if(!homeStart::queued.empty())target=homeStart::queued;
                webview->Navigate(target.c_str());
            }else if(testing&&!lifecyclePreview)webview->Navigate(target.c_str());else{startupTarget=target;auto splash=read(root/L"assets/startup.html");if(config.value("theme",std::string("dark"))!="system")splash+=config.value("theme",std::string("dark"))=="light"?"<style>body{background:#fafafa}p{color:#202024}</style>":"<style>body{background:#161618}p{color:#eeeef0}</style>";webview->NavigateToString(wide(splash).c_str());SetTimer(windowHandle,73,2500,nullptr);}if(!testing)AddClipboardFormatListener(windowHandle);}else{log("initial injection failed");DestroyWindow(windowHandle);}return S_OK;});
            markCrashMilestone("register home injection");
            {const auto built=script();if(testing)log("startup: injection built ("+std::to_string(built.size()/1024)+" KB)");webview->AddScriptToExecuteOnDocumentCreated(wide(built).c_str(),injected);}injected->Release();return S_OK;
        });comp::createController(env,h);h->Release();homeStart::hold();return S_OK;
    });
    std::wstring fixedBrowser;
#ifdef BILI_LEGACY_WIN7
    if(fs::exists(root/L"runtime/webview2-109/msedgewebview2.exe"))fixedBrowser=(root/L"runtime/webview2-109").wstring();
#endif
    if(testing&&startupCommand.find(L"--env-fail-test")!=std::wstring::npos&&startupRetry==0){envHandler->Release();if(!retryStartup("simulated environment failure",E_FAIL))startupFailed(E_FAIL);DestroyWindow(windowHandle);return 2;}
    auto envOptions=new ext::Options();auto hr=create(fixedBrowser.empty()?nullptr:fixedBrowser.c_str(),(dataPath/L"WebView2").c_str(),envOptions,envHandler);envOptions->Release();envHandler->Release();
    if(FAILED(hr)){if(!retryStartup("environment start failed",hr))startupFailed(hr);DestroyWindow(windowHandle);return 2;}
    MSG msg;while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}windowsMediaShutdown();CoUninitialize();return 0;
}


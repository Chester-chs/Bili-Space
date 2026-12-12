#pragma once

// Only used while the first home document is loading. No cached user imagery,
// recommendations, credentials or destinations supplied by a web page.
namespace homeStart {
struct Entry {const wchar_t* label;const wchar_t* path;};
constexpr Entry groups[]{
    {L"番剧",L"anime/"},{L"电影",L"movie/"},{L"国创",L"guochuang/"},{L"电视剧",L"tv/"},
    {L"综艺",L"variety/"},{L"纪录片",L"documentary/"},{L"动画",L"c/douga/"},{L"游戏",L"c/game/"},
    {L"鬼畜",L"c/kichiku/"},{L"音乐",L"c/music/"},{L"舞蹈",L"c/dance/"},{L"影视",L"c/cinephile/"},
    {L"娱乐",L"c/ent/"},{L"知识",L"c/knowledge/"},{L"科技数码",L"c/tech/"},{L"资讯",L"c/information/"},
    {L"美食",L"c/food/"},{L"小剧场",L"c/shortplay/"},{L"汽车",L"c/car"},{L"时尚美妆",L"c/fashion/"},
    {L"体育运动",L"c/sports/"},{L"动物",L"c/animal/"},{L"vlog",L"c/vlog/"},{L"专栏",L"read/home/"}
};
constexpr UINT_PTR timeout=7789;
struct Hit {RECT bounds;std::wstring url;UINT action;};
std::vector<Hit> hits;
bool showing=false,requested=false,painted=false;
std::wstring queued;

void dismiss(){
    if(!showing)return;
    showing=false;hits.clear();
    KillTimer(windowHandle,timeout);
    InvalidateRect(windowHandle,nullptr,FALSE);
}
void begin(bool ordinary){
    if(!ordinary||testing||firstRun||updateRequired||config.value("language",std::string{})!="zh-CN"||
       !config.value("onboardingSeen",false))return;
    showing=true;
    SetTimer(windowHandle,timeout,4500,nullptr);
}
void paint(HWND hwnd){
    PAINTSTRUCT ps{};HDC dc=BeginPaint(hwnd,&ps);RECT r{};GetClientRect(hwnd,&r);
    const int w=r.right;
    using Dpi=UINT(WINAPI*)(HWND);
    const auto dpi=reinterpret_cast<Dpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));
    const double scale=std::clamp(dpi?dpi(hwnd)/96.:1.,.75,2.);
    auto px=[&](int n){return int(std::lround(n*scale));};
    const auto theme=config.value("theme",std::string("dark"));
    const bool dark=theme=="dark"||(theme=="system"&&surfaceDark);
    const COLORREF ink=dark?RGB(239,239,242):RGB(38,38,43),sub=dark?RGB(184,184,193):RGB(104,104,115);
    auto fill=[&](RECT rect,COLORREF color){auto b=CreateSolidBrush(color);FillRect(dc,&rect,b);DeleteObject(b);};
    fill(r,dark?RGB(22,22,24):RGB(250,250,250));
    fill({0,0,w,px(70)},dark?RGB(29,29,32):RGB(248,248,251));
    auto font=CreateFontW(-px(15),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
    auto old=SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);
    auto text=[&](RECT box,const wchar_t* title,COLORREF color){
        SetTextColor(dc,color);DrawTextW(dc,title,-1,&box,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
    };
    hits.clear();
    auto link=[&](RECT box,const wchar_t* title,const std::wstring& url){
        text(box,title,url==queued?ink:sub);hits.push_back({box,url,0});
    };
    const std::wstring base=L"https://www.bilibili.com/";
    if(w>px(530)){
        text({px(59),0,px(119),px(70)},L"Bili-",ink);
        text({px(103),0,px(164),px(70)},L"Space",RGB(0,161,214));
        link({px(188),0,px(246),px(70)},L"首页",base);
        link({px(251),0,px(309),px(70)},L"动态",L"https://t.bilibili.com/");
        link({px(314),0,px(372),px(70)},L"历史",base+L"history");
        const int x=queued==L"https://t.bilibili.com/"?280:queued==base+L"history"?343:217;
        fill({px(x-10),px(63),px(x+10),px(66)},RGB(0,161,214));
    }
    auto command=[&](int x,const wchar_t* label,UINT action){
        RECT box{w-px(x+20),0,w-px(x-20),px(70)};
        text(box,label,ink);hits.push_back({box,{},action});
    };
    command(124,L"−",SC_MINIMIZE);command(84,L"□",IsZoomed(hwnd)?SC_RESTORE:SC_MAXIMIZE);command(44,L"×",SC_CLOSE);
    if(config.value("showChannels",true)&&!config.value("homeBanner",false)&&w>px(750)){
        const int left=int(w*.16),pitch=px(96);
        const int columns=std::min<int>(std::size(groups)/2,(w-left-px(42))/pitch);
        const int start=left;
        auto bg=CreateSolidBrush(dark?RGB(38,38,42):RGB(244,245,247));
        auto oldBrush=SelectObject(dc,bg),oldPen=SelectObject(dc,GetStockObject(NULL_PEN));
        for(int i=0;i<columns*2;++i){
            int x=start+(i/2)*pitch,y=px(96+46*(i%2));
            RECT box{x,y,x+px(85),y+px(35)};
            RoundRect(dc,box.left,box.top,box.right,box.bottom,px(12),px(12));
            link(box,groups[i].label,base+groups[i].path);
        }
        SelectObject(dc,oldPen);SelectObject(dc,oldBrush);DeleteObject(bg);
    }
    SelectObject(dc,old);DeleteObject(font);EndPaint(hwnd,&ps);
    if(!painted&&!hits.empty()){painted=true;log("startup: local navigation interactive");}
}
bool click(POINT point){
    if(!showing)return false;
    for(const auto& hit:hits)if(PtInRect(&hit.bounds,point)){
        if(hit.action)PostMessageW(windowHandle,WM_SYSCOMMAND,hit.action,0);
        else if(!updateRequired){
            if(requested&&webview){
                if(queued!=hit.url){auto url=hit.url;dismiss();webview->Navigate(url.c_str());}
            }else{queued=hit.url;InvalidateRect(windowHandle,nullptr,FALSE);}
        }
        return true;
    }
    return false;
}
}

#pragma once
// 启动时的本地导航（只在 Windows 的 DirectComposition 宿主里用）。
//
// 记录：顶栏层量出它真正画出来的顶栏（导航、当前页下划线、Logo、搜索框、登录入口、窗口按钮），首页量出顶部的频道按钮，
//   各发一条 home-layout：每一项的物理像素位置、文字、颜色、圆角、字号、字重、字体和去处（enhance.js 的 measureHome*）。
//   这里严格校验后存进数据目录的 home-start.json。不放进 settings.json：存它既不保存设置，也不重建页面脚本、不刷新页面。
// 重放：下次启动时，只有窗口客户区大小（差 2 像素以内）、DPI、Windows 文字缩放、页面缩放、实际显示的主题、语言和会改变这两块
//   样子的设置都和记录时一样，才在网页出画面之前用 GDI 照着记录画出来、接住点击；有一项对不上就完全不画，照旧走原来的启动页，
//   不会比以前差。窗口一显示就能点，点了先记下，首页开始加载时直接打开点中的地址，只打开一次。
// 交接：两层网页一建好，就用 DirectComposition 把它们的不透明度设成 0（网页本身照常加载、排版、量布局）。哪一层量出来的和记录
//   一致，就把那一层淡入并交还点击；不一致的先等一会儿再显示；首页文档好了迟迟没有记录、加载失败或总超时也直接显示。页面层先好
//   而顶栏层还没好时，页面层只露出顶栏以下的部分。两层都出来以后撤掉本地绘制。窗口大小或 DPI 一变，立刻全部交还网页。
// 安全：记录来自网页，一律按不可信输入严格校验（见 home_layout.hpp）。不记录账号头像、昵称、历史和推荐内容。
#include "home_layout.hpp"
namespace homeStart {
constexpr UINT_PTR timeout=7789,headerWait=7785,contentWait=7786,fadeDone=7787,pageFallback=7788,saveTimer=7784;

// ---- 窗口现在的样子 ----
UINT windowDpi(){using Dpi=UINT(WINAPI*)(HWND);static const auto get=reinterpret_cast<Dpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow"));return get?get(windowHandle):96;}
// WebView2 的 prefers-color-scheme 跟着 Windows 的「应用」深浅色
bool systemDark(){DWORD light=1,size=sizeof light;return RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&size)==ERROR_SUCCESS&&light==0;}
std::string renderedTheme(){const auto t=config.value("theme",std::string("dark"));return t=="light"?"light":t=="system"?(systemDark()?"dark":"light"):"dark";}
std::string signature(){return signatureOf(config);}
std::string language(){const auto l=config.value("language",std::string{});return languages.count(l)?l:"zh-CN";}
// recording：网页刚量完，缩放取正在用的；否则（启动时）取这个窗口会用的缩放，和 applyZoom 同一个算法
bool currentContext(Context& c,bool recording){
    if(!windowHandle||IsIconic(windowHandle)||full||pip)return false;
    RECT r{};GetClientRect(windowHandle,&r);c.w=r.right-r.left;c.h=r.bottom-r.top;if(c.w<200||c.h<150)return false;
    c.dpi=int(windowDpi());c.text=int(std::lround(comp::textScaleFactor()*100));
    c.zoom=int(std::lround(std::clamp(recording?zoomApplied:baseZoom(),.25,5.0)*1000));
    c.theme=renderedTheme();c.lang=language();c.sig=signature();return true;
}

// ---- 存取 ----
Part stored[2];bool loaded=false; // 0 顶栏，1 频道
fs::path storeFile(){return dataPath/L"home-start.json";}
void load(){
    if(loaded)return;loaded=true;
    try{
        std::error_code error;const auto size=fs::file_size(storeFile(),error);if(error||!size||size>256*1024)return;
        const auto j=json::parse(read(storeFile()),nullptr,false);if(j.is_discarded()||!j.is_object())return;
        int version=0;if(!integer(j,"v",formatVersion,formatVersion,version))return;
        const char* names[]{"header","channels"};
        for(int i=0;i<2;++i){const auto at=j.find(names[i]);if(at==j.end())continue;Part p;if(part(*at,i==0,p)&&at->contains("ctx")&&context(at->at("ctx"),p.ctx))stored[i]=std::move(p);}
    }catch(...){stored[0]=Part{};stored[1]=Part{};}
}
void persist(){
    try{
        json j{{"v",formatVersion}};if(stored[0].valid)j["header"]=serialize(stored[0]);if(stored[1].valid)j["channels"]=serialize(stored[1]);
        const auto temp=dataPath/L"home-start.tmp";
        {std::ofstream f(temp,std::ios::binary|std::ios::trunc);f<<j.dump();if(!f){log("home layout: save failed");return;}}
        if(!MoveFileExW(temp.c_str(),storeFile().c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))log("home layout: save failed "+std::to_string(GetLastError()));
    }catch(...){log("home layout: save failed");}
}
// 记录先放在内存里，2 秒内没有新的才写一次盘（新记录重新计时）。首页上的脚本也能发 home-layout，不能让它每发一条就在界面线程上
// 同步替换一次文件；网页刚打开那几秒布局还在变，也只写最后一份。退出和关机时没写的马上写。
bool unsaved=false;
void saveNow(){KillTimer(windowHandle,saveTimer);if(!unsaved)return;unsaved=false;persist();}
void saveSoon(){unsaved=true;if(!SetTimer(windowHandle,saveTimer,2000,nullptr))saveNow();}

// ---- 本地绘制的状态 ----
struct Hit{RECT bounds{};int part=0;size_t index=0;std::wstring url;UINT action=0;};
Part shown[2];std::vector<Hit> hits;Context matched;
bool showing=false,requested=false,painted=false,navigated=false,held=false,clipped=false,headerLive=false,contentLive=false,headerFaded=false,headerWaiting=false,contentWaiting=false;
std::wstring queued,current=homeUrl;
int headerBottom=0,indicator=-1,owner=-1,pickedPart=-1;size_t pickedIndex=0;
ULONG_PTR gdiplusToken=0;int gdiplusState=0,privateFontState=0;std::wstring privateFontPath;
struct FontEntry{int font,px,weight;HFONT handle;};std::vector<FontEntry> fonts;

void finish(const char* why){
    if(!showing)return;showing=false;
    for(const auto id:{timeout,headerWait,contentWait,fadeDone,pageFallback})KillTimer(windowHandle,id);
    if(held){comp::settleChrome();comp::settleContent();if(clipped)comp::unclipContent();held=clipped=false;}
    hits.clear();shown[0]=Part{};shown[1]=Part{};
    for(const auto& f:fonts)DeleteObject(f.handle);
    fonts.clear();
    if(privateFontState==1)RemoveFontResourceExW(privateFontPath.c_str(),FR_PRIVATE,nullptr);
    privateFontState=0;
    if(gdiplusState==1)Gdiplus::GdiplusShutdown(gdiplusToken);
    gdiplusState=0;gdiplusToken=0;
    InvalidateRect(windowHandle,nullptr,TRUE);
    if(painted)log(std::string("startup: local navigation ended (")+why+")");
}
// 马上撤掉本地导航，网页两层立刻显示（不再淡入）
void dismiss(const char* why="stopped"){finish(why);}
// 按记录算出点击区域、顶栏的下沿和当前页下划线归哪一项
void prepare(){
    hits.clear();headerBottom=int(stripBottom(shown[0]));indicator=owner=-1;
    for(int p=0;p<2;++p)for(size_t i=0;i<shown[p].items.size();++i){
        const auto& it=shown[p].items[i];
        // 频道的点击区域不伸进顶栏那一条：记录已经查过不伸进去，贴边那 2 像素也留给顶栏（拖动窗口）
        RECT r=it.r;if(p==1)r.top=std::max<LONG>(r.top,headerBottom);
        if(it.kind==Kind::link&&!it.href.empty())hits.push_back({r,p,i,it.href,0});
        else if(it.kind==Kind::minimize)hits.push_back({r,p,i,{},SC_MINIMIZE});
        else if(it.kind==Kind::maximize)hits.push_back({r,p,i,{},SC_MAXIMIZE});
        else if(it.kind==Kind::close)hits.push_back({r,p,i,{},SC_CLOSE});
        if(p==0&&it.underline&&indicator<0)indicator=int(i);
    }
    if(indicator<0)return;
    const RECT& line=shown[0].items[size_t(indicator)].r;const long centre=(line.left+line.right)/2;
    for(size_t i=0;i<shown[0].items.size();++i){const auto& it=shown[0].items[i];if(it.kind==Kind::link&&!it.href.empty()&&it.r.left<=centre&&centre<=it.r.right&&it.r.top<=line.top){owner=int(i);break;}}
}
// 程序刚启动、还没显示窗口时调用：主题、语言和设置现在就能比，窗口大小和 DPI 要等窗口按上次的位置显示出来、第一次绘制时再比
void begin(bool ordinary){
#ifdef BILI_LEGACY_WIN7
    return; // Win7 版没有 DirectComposition 宿主，网页窗口一建好就盖住整个窗口
#endif
    try{
        if(!ordinary||testing||lifecyclePreview||firstRun||updateRequired||!config.value("onboardingSeen",false)||config.value("windowedWebView",false))return;
        load();if(!stored[0].valid||!stored[1].valid)return;
        // 读回来的频道记录也要整条在顶栏下面（项的大小和位置在 load 里已经按收记录时的规矩查过）
        if(!belowHeader(stored[0],stored[1])){log("startup: local navigation skipped (channel record reaches into the header)");return;}
        const auto theme=renderedTheme(),lang=language(),sig=signature();
        for(const auto& p:stored)if(p.ctx.theme!=theme||p.ctx.lang!=lang||p.ctx.sig!=sig){log("startup: local navigation skipped (settings changed since it was recorded)");return;}
        shown[0]=stored[0];shown[1]=stored[1];prepare();
        showing=true;SetTimer(windowHandle,timeout,4500,nullptr);
    }catch(...){showing=false;}
}
// DirectComposition 刚建好、网页视图还没挂上去时调用：两层先不显示
void hold(){
    if(!showing)return;
    if(!comp::ready||!comp::hideContent()){dismiss("windowed web view");return;}
    held=true;
    if(!comp::hideChrome())dismiss("composition");
}
double fadeSeconds(){BOOL animate=TRUE;SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animate,0);return animate?.15:0;}
void revealHeader(const char* why){
    if(!showing||headerLive)return;
    headerLive=true;KillTimer(windowHandle,headerWait);
    if(held){const double s=fadeSeconds();if(s>0)comp::fadeChrome(0.f,1.f,s);else comp::settleChrome();SetTimer(windowHandle,fadeDone,UINT(s*1000)+50,nullptr);}
    log(std::string("startup: header view shown (")+why+")");
    if(!held&&contentLive)finish(why);
}
void revealContent(const char* why){
    if(!showing||contentLive)return;
    contentLive=true;KillTimer(windowHandle,contentWait);KillTimer(windowHandle,pageFallback);
    if(held){
        // 顶栏层还没好：页面层先只露出顶栏以下，顶栏那一条继续由本地绘制占着
        if(!headerLive&&headerBottom>0){comp::clipContentTop(float(headerBottom));clipped=true;}
        const double s=fadeSeconds();RECT r{};GetClientRect(windowHandle,&r);
        if(s>0)comp::revealContent(1.f,float(r.right),float(r.bottom),s);else comp::settleContent();
        SetTimer(windowHandle,fadeDone,UINT(s*1000)+50,nullptr);
        if(!headerLive&&!headerWaiting){headerWaiting=true;SetTimer(windowHandle,headerWait,1200,nullptr);} // 顶栏层迟迟量不出来也不一直等
    }
    log(std::string("startup: page shown (")+why+")");
    if(!held&&headerLive)finish(why);
}
void revealAll(const char* why){revealHeader(why);revealContent(why);if(!held)finish(why);}
// 顶栏层报告了新的点击区域（chrome-layout）。它还看不见就打开了弹窗（远程公告、更新提示等）时，量出来的顶栏永远对不上记录，
// 弹窗又要接住整个窗口的点击：马上显示顶栏层，不等 1.2 秒或总超时。
void headerLayout(){if(showing&&!headerLive&&comp::chromeModal)revealHeader("modal");}
// 淡入结束：去掉合成效果；顶栏层已经接手时本地不再画顶栏上的东西，免得透明顶栏下面叠两份
void fadeFinished(){
    KillTimer(windowHandle,fadeDone);
    if(headerLive){comp::settleChrome();if(clipped){comp::unclipContent();clipped=false;}if(!headerFaded){headerFaded=true;InvalidateRect(windowHandle,nullptr,FALSE);}}
    if(contentLive)comp::settleContent();
    if(headerLive&&contentLive)finish("handed over");
}
// 网页那一层量出来了：和正在画的一样就交接；不一样的话网页可能还在变，等一会儿再交
void arrived(bool header,const Part& p){
    if(!showing||navigated||(header?headerLive:contentLive))return;
    if(sameLayout(shown[header?0:1],p)){if(header)revealHeader("same layout");else revealContent("same layout");return;}
    bool& waiting=header?headerWaiting:contentWaiting;
    if(!waiting){waiting=true;SetTimer(windowHandle,header?headerWait:contentWait,600,nullptr);}
}
// 首页视图的 DOMContentLoaded
void documentReady(ICoreWebView2* view){
    if(!showing||!homeTab||view!=homeTab->view)return;
    LPWSTR source{};view->get_Source(&source);const std::wstring uri=source?source:L"";CoTaskMemFree(source);
    if(uri.rfind(L"https://",0)!=0)return; // 空白页、启动页之类不算
    if(navigated||!homePage(uri)){revealAll("page opened");return;}
    if(!contentLive)SetTimer(windowHandle,pageFallback,1500,nullptr);
}
void navigationDone(ICoreWebView2* view,ICoreWebView2NavigationCompletedEventArgs* args){
    if(!showing||!homeTab||view!=homeTab->view||!args)return;
    BOOL ok=FALSE;args->get_IsSuccess(&ok);if(ok)return;
    COREWEBVIEW2_WEB_ERROR_STATUS status{};args->get_WebErrorStatus(&status);
    if(status!=COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED)revealAll("page failed");
}

// ---- 记录 ----
void accept(const json& m,const std::wstring& uri){
    const auto* which=str(m,"part");if(!which)return;
    const bool header=*which=="header";if(!header&&*which!="channels")return;
    // 顶栏的记录只收顶栏层的，频道的只收正在显示首页的首页视图
    if(header){if(!chromeHost::view||webview!=chromeHost::view||uri.rfind(chromeHost::address,0)!=0)return;}
    else if(!homeTab||webview!=homeTab->view||!viewScopeActive||!homePage(uri))return;
    static bool told[2]{};
    auto rejected=[header]{if(!told[header?0:1]){told[header?0:1]=true;log(std::string("home layout rejected: ")+(header?"header":"channels"));}};
    Part p;
    if(!part(m,header,p)){rejected();return;}
    // 量的时候窗口得是平常的样子：不在拖动、全屏、小窗、最小化、关闭途中，也没有手动缩放
    if(updateRequired||closePending||sizeMoving||!IsWindowVisible(windowHandle)||std::abs(manualZoom-1)>.001)return;
    Context c;if(!currentContext(c,true))return;
    // 量的是另一个窗口大小（消息在路上时窗口变了），或者主题、语言正在切换
    if(!within(p.w,c.w,3)||!within(p.h,c.h,3)||p.theme!=c.theme||p.lang!=c.lang)return;
    p.ctx=c;load();
    // 频道记录伸进了顶栏那一条：和同样窗口下记的顶栏比，不收（窗口样子不同的顶栏没法比，启动时 begin 还会再查一次）
    if(!header&&stored[0].valid&&fits(stored[0].ctx,c)&&!belowHeader(stored[0],p)){rejected();return;}
    arrived(header,p);
    auto& slot=stored[header?0:1];
    if(slot.valid&&serialize(slot).dump()==serialize(p).dump())return;
    slot=std::move(p);saveSoon();
}

// ---- 绘制 ----
Rgba over(Rgba top,Rgba below){const int a=top.a;auto mix=[a](int t,int b){return BYTE((t*a+b*(255-a)+127)/255);};return {mix(top.r,below.r),mix(top.g,below.g),mix(top.b,below.b),255};}
// 主导航那一行（和当前页同一行、能点的顶栏链接）
bool navRow(size_t index){
    if(owner<0||index>=shown[0].items.size())return false;
    const auto& it=shown[0].items[index];const RECT& home=shown[0].items[size_t(owner)].r;
    return it.kind==Kind::link&&!it.href.empty()&&std::abs((it.r.top+it.r.bottom)-(home.top+home.bottom))<=8;
}
bool navPicked(){return pickedPart==0&&owner>=0&&int(pickedIndex)!=owner&&navRow(pickedIndex);}
// 点了主导航里的另一项：下划线挪过去（按两项的宽度比例缩放）
RECT placed(int p,size_t index){
    RECT r=shown[p].items[index].r;
    if(p!=0||int(index)!=indicator||!navPicked())return r;
    const RECT& from=shown[0].items[size_t(owner)].r;const RECT& to=shown[0].items[pickedIndex].r;
    const double ratio=double(to.right-to.left)/std::max<long>(1,from.right-from.left);
    const long width=std::max<long>(1,std::lround((r.right-r.left)*ratio));
    const long centre=(to.left+to.right)/2+std::lround(((r.left+r.right)/2-(from.left+from.right)/2)*ratio);
    r.left=centre-width/2;r.right=r.left+width;return r;
}
// 点中的导航项换成当前页的字色，原来的当前页换成普通字色
Rgba inkOf(int p,size_t index){
    if(p==0&&navPicked()){if(int(index)==owner)return shown[0].items[pickedIndex].ink;if(index==pickedIndex)return shown[0].items[size_t(owner)].ink;}
    return shown[p].items[index].ink;
}
bool gdiplus(){if(!gdiplusState){Gdiplus::GdiplusStartupInput input;gdiplusState=Gdiplus::GdiplusStartup(&gdiplusToken,&input,nullptr)==Gdiplus::Ok?1:2;}return gdiplusState==1;}
void rounded(Gdiplus::GraphicsPath& path,float x,float y,float w,float h,float r){
    r=std::min(r,std::min(w,h)/2);if(r<.5f){path.AddRectangle(Gdiplus::RectF(x,y,w,h));return;}
    const float d=r*2;path.AddArc(x,y,d,d,180,90);path.AddArc(x+w-d,y,d,d,270,90);path.AddArc(x+w-d,y+h-d,d,d,0,90);path.AddArc(x,y+h-d,d,d,90,90);path.CloseFigure();
}
void shape(Gdiplus::Graphics* g,HDC dc,const RECT& r,float radius,Rgba fill,Rgba below){
    if(!fill.a)return;
    const float w=float(r.right-r.left),h=float(r.bottom-r.top);
    if(g){Gdiplus::SolidBrush brush(Gdiplus::Color(fill.a,fill.r,fill.g,fill.b));Gdiplus::GraphicsPath path;rounded(path,float(r.left),float(r.top),w,h,radius);g->FillPath(&brush,&path);return;}
    const Rgba solid=over(fill,below);HBRUSH brush=CreateSolidBrush(RGB(solid.r,solid.g,solid.b));
    if(radius<.5f)FillRect(dc,&r,brush);
    else{const HGDIOBJ oldBrush=SelectObject(dc,brush),oldPen=SelectObject(dc,GetStockObject(NULL_PEN));const int d=int(std::lround(std::min(radius,std::min(w,h)/2)*2));RoundRect(dc,r.left,r.top,r.right+1,r.bottom+1,d,d);SelectObject(dc,oldPen);SelectObject(dc,oldBrush);}
    DeleteObject(brush);
}
void ring(Gdiplus::Graphics* g,const RECT& r,float radius,float width,Rgba line){
    if(!g||!line.a||width<=0)return;
    const float half=width/2,w=float(r.right-r.left)-width,h=float(r.bottom-r.top)-width;if(w<=0||h<=0)return;
    Gdiplus::Pen pen(Gdiplus::Color(line.a,line.r,line.g,line.b),width);Gdiplus::GraphicsPath path;rounded(path,float(r.left)+half,float(r.top)+half,w,h,std::max(0.f,radius-half));g->DrawPath(&pen,&path);
}
// 窗口按钮的图标：和 enhance.js 里 .window-actions 的 SVG 一样，都是 16×16 格子里的线条
void glyph(Gdiplus::Graphics* g,HDC dc,const Item& it,Rgba below){
    if(!it.glyph||!it.ink.a)return;
    const float x=float(it.icon.left),y=float(it.icon.top),sx=float(it.icon.right-it.icon.left)/16.f,sy=float(it.icon.bottom-it.icon.top)/16.f,width=std::max(.75f,it.stroke*sx);
    if(g){
        Gdiplus::Pen pen(Gdiplus::Color(it.ink.a,it.ink.r,it.ink.g,it.ink.b),width);auto at=[&](float u,float v){return Gdiplus::PointF(x+u*sx,y+v*sy);};
        if(it.kind==Kind::minimize)g->DrawLine(&pen,at(3,8),at(13,8));
        else if(it.kind==Kind::close){g->DrawLine(&pen,at(3,3),at(13,13));g->DrawLine(&pen,at(13,3),at(3,13));}
        else if(it.kind==Kind::maximize){Gdiplus::GraphicsPath path;rounded(path,x+3*sx,y+3*sy,10*sx,10*sy,sx);g->DrawPath(&pen,&path);}
        return;
    }
    const Rgba solid=over(it.ink,below);HPEN pen=CreatePen(PS_SOLID,std::max(1,int(std::lround(width))),RGB(solid.r,solid.g,solid.b));const HGDIOBJ oldPen=SelectObject(dc,pen),oldBrush=SelectObject(dc,GetStockObject(NULL_BRUSH));
    auto px=[&](float u){return int(std::lround(x+u*sx));};auto py=[&](float v){return int(std::lround(y+v*sy));};
    if(it.kind==Kind::minimize){MoveToEx(dc,px(3),py(8),nullptr);LineTo(dc,px(13),py(8));}
    else if(it.kind==Kind::close){MoveToEx(dc,px(3),py(3),nullptr);LineTo(dc,px(13),py(13));MoveToEx(dc,px(13),py(3),nullptr);LineTo(dc,px(3),py(13));}
    else Rectangle(dc,px(3),py(3),px(13),py(13));
    SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(pen);
}
BYTE fontQuality(){BOOL smooth=TRUE;SystemParametersInfoW(SPI_GETFONTSMOOTHING,0,&smooth,0);if(!smooth)return NONANTIALIASED_QUALITY;UINT type=0;SystemParametersInfoW(SPI_GETFONTSMOOTHINGTYPE,0,&type,0);return type==FE_FONTSMOOTHINGCLEARTYPE?CLEARTYPE_QUALITY:ANTIALIASED_QUALITY;}
bool privateFont(){
    if(!privateFontState){privateFontPath=(root/L"assets"/L"fonts"/L"DouyinSansBold.ttf").wstring();privateFontState=AddFontResourceExW(privateFontPath.c_str(),FR_PRIVATE,nullptr)>0?1:2;}
    return privateFontState==1;
}
HFONT font(int family,int px,int weight){
    px=std::clamp(px,6,200);
    for(const auto& f:fonts)if(f.font==family&&f.px==px&&f.weight==weight)return f.handle;
    const int face=family==0&&!privateFont()?defaultFont:family;
    const HFONT handle=CreateFontW(-px,0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_TT_PRECIS,CLIP_DEFAULT_PRECIS,fontQuality(),DEFAULT_PITCH|FF_DONTCARE,fontFaces[face]);
    if(handle)fonts.push_back({family,px,weight,handle});
    return handle;
}
using Order=std::vector<std::pair<int,size_t>>;
// 某一点下面的底色：页面底色上依次叠所有画在那里的底色（字最后写，用它把半透明字色算成实色）
Rgba under(const Order& order,POINT point,Rgba page){
    Rgba c=page;
    for(const auto& [p,i]:order){const auto& it=shown[p].items[i];if(!it.fill.a)continue;const RECT r=placed(p,i);if(PtInRect(&r,point))c=over(it.fill,c);}
    return c;
}
void draw(HDC target,int w,int h){
    HDC dc=CreateCompatibleDC(target);HBITMAP bitmap=dc?CreateCompatibleBitmap(target,w,h):nullptr;HGDIOBJ previous=nullptr;
    if(dc&&bitmap)previous=SelectObject(dc,bitmap);
    else{if(bitmap)DeleteObject(bitmap);if(dc)DeleteDC(dc);dc=target;bitmap=nullptr;}
    const Rgba page=shown[1].page;
    {HBRUSH b=CreateSolidBrush(RGB(page.r,page.g,page.b));RECT all{0,0,w,h};FillRect(dc,&all,b);DeleteObject(b);}
    Order order;for(int p=0;p<2;++p){if(p==0&&headerFaded)continue;for(size_t i=0;i<shown[p].items.size();++i)order.push_back({p,i});}
    {
        std::unique_ptr<Gdiplus::Graphics> g;
        if(gdiplus()){g=std::make_unique<Gdiplus::Graphics>(dc);g->SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);g->SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);}
        for(const auto& [p,i]:order){
            const auto& it=shown[p].items[i];const RECT r=placed(p,i);const float dpr=float(shown[p].dpr);
            shape(g.get(),dc,r,it.radius*dpr,it.fill,page);
            if(it.lineWidth>0)ring(g.get(),r,it.radius*dpr,it.lineWidth*dpr,it.line);
            // 点中的频道按钮显得按下去了
            if(p==pickedPart&&i==pickedIndex&&!it.text.empty()&&!(p==0&&navRow(i)))shape(g.get(),dc,r,it.radius*dpr,{it.ink.r,it.ink.g,it.ink.b,BYTE(it.ink.a*24/255)},under(order,{(r.left+r.right)/2,(r.top+r.bottom)/2},page));
            glyph(g.get(),dc,it,under(order,{(it.icon.left+it.icon.right)/2,(it.icon.top+it.icon.bottom)/2},page));
        }
    } // GDI+ 画完、交还 DC 以后再用 GDI 写字
    SetBkMode(dc,TRANSPARENT);SetTextAlign(dc,TA_LEFT|TA_BASELINE|TA_NOUPDATECP);
    for(const auto& [p,i]:order){
        const auto& it=shown[p].items[i];if(it.text.empty())continue;
        const float dpr=float(shown[p].dpr);const HFONT f=font(it.font,int(std::lround(it.size*dpr)),it.weight);if(!f)continue;
        Rgba ink=inkOf(p,i);
        if(ink.a<255)ink=over(ink,under(order,{it.tx+1,it.ty-std::max(1,int(it.size*dpr*.3f))},page));
        const HGDIOBJ old=SelectObject(dc,f);SetTextColor(dc,RGB(ink.r,ink.g,ink.b));
        ExtTextOutW(dc,it.tx,it.ty,0,nullptr,it.text.c_str(),UINT(it.text.size()),nullptr);SelectObject(dc,old);
    }
    if(dc!=target){BitBlt(target,0,0,w,h,dc,0,0,SRCCOPY);SelectObject(dc,previous);DeleteObject(bitmap);DeleteDC(dc);}
}
// WM_PAINT；返回 false 表示本地导航已经撤掉，窗口照常绘制
bool paint(HWND hwnd){
    if(!showing)return false;
    try{
        RECT client{};GetClientRect(hwnd,&client);
        if(!painted){
            Context c;
            if(!currentContext(c,false)||!fits(shown[0].ctx,c)||!fits(shown[1].ctx,c)){
                char line[200];snprintf(line,sizeof line,"startup: local navigation skipped (recorded %dx%d %d dpi zoom %d, window %dx%d %d dpi zoom %d)",shown[0].ctx.w,shown[0].ctx.h,shown[0].ctx.dpi,shown[0].ctx.zoom,c.w,c.h,c.dpi,c.zoom);log(line);
                dismiss("window differs");return false;
            }
            matched=c;
        }else if(!within(client.right,matched.w,2)||!within(client.bottom,matched.h,2)||int(windowDpi())!=matched.dpi){dismiss("window changed");return false;}
        PAINTSTRUCT ps{};const HDC dc=BeginPaint(hwnd,&ps);
        if(dc)draw(dc,client.right,client.bottom);
        EndPaint(hwnd,&ps);
        if(!painted){painted=true;log("startup: local navigation interactive");}
        return true;
    }catch(...){dismiss("paint failed");return false;}
}
// 窗口大小或 DPI 变了，记录就不对了：全部交给网页
void moved(UINT msg){
    if(!showing||!painted)return;
    if(msg==WM_DPICHANGED){dismiss("dpi changed");return;}
    RECT r{};GetClientRect(windowHandle,&r);
    if(IsIconic(windowHandle)||!within(r.right,matched.w,2)||!within(r.bottom,matched.h,2))dismiss("window changed");
}
bool timer(WPARAM id){
    if(id==timeout){KillTimer(windowHandle,timeout);revealAll("timeout");return true;}
    if(id==headerWait){KillTimer(windowHandle,headerWait);revealHeader("waited");return true;}
    if(id==contentWait||id==pageFallback){KillTimer(windowHandle,id);revealContent(id==pageFallback?"page loaded":"waited");return true;}
    if(id==fadeDone){fadeFinished();return true;}
    return false;
}

// ---- 点击 ----
bool overHeaderView(POINT p){
    if(!comp::chromeVisible)return false;
    if(comp::chromeModal)return true;
    for(const auto& r:comp::chromeRects)if(PtInRect(&r,p))return true;
    return false;
}
// 这一点现在归本地导航（还是已经交给网页的那一层）。顶栏层还看不见时，它报告过的区域（左下角的悬浮按钮、提示、弹窗）
// 也归本地：页面层先交接以后，点在那里的会被转给不透明度还是 0 的顶栏，点到看不见的按钮或关掉看不见的公告。
bool local(POINT p){
    if(!showing)return false;
    if(headerLive&&overHeaderView(p))return false;
    if(!headerLive&&(p.y<headerBottom||overHeaderView(p)))return true;
    return !contentLive;
}
const Hit* hitAt(POINT p){
    for(const auto& h:hits){if(h.part==0?headerLive:contentLive)continue;if(PtInRect(&h.bounds,p))return &h;}
    return nullptr;
}
// 点了去处：首页还没开始加载就记下，开始加载时直接打开它；已经在加载就马上换过去。同一个地址只打开一次。
void act(const Hit hit){ // 按值：导航的回调不能让它指向的点击区域失效
    if(hit.action==SC_CLOSE){PostMessageW(windowHandle,WM_CLOSE,0,0);return;}
    if(hit.action==SC_MAXIMIZE){PostMessageW(windowHandle,WM_SYSCOMMAND,IsZoomed(windowHandle)?SC_RESTORE:SC_MAXIMIZE,0);return;}
    if(hit.action){PostMessageW(windowHandle,WM_SYSCOMMAND,hit.action,0);return;}
    if(updateRequired||hit.url.empty())return;
    pickedPart=hit.part;pickedIndex=hit.index;InvalidateRect(windowHandle,nullptr,FALSE);
    if(hit.url==current)return;
    current=hit.url;navigated=current!=homeUrl;
    if(requested&&homeTab&&homeTab->view)homeTab->view->Navigate(current.c_str());
    else queued=navigated?current:std::wstring{};
    log(requested?"startup: local navigation opened a page":"startup: local navigation queued a page");
}
bool mouse(HWND hwnd,UINT msg,WPARAM,LPARAM lp){
    if(!showing||comp::capturedTarget||msg<WM_MOUSEFIRST||msg>WM_MOUSELAST)return false;
    POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};if(msg==WM_MOUSEWHEEL||msg==WM_MOUSEHWHEEL)ScreenToClient(hwnd,&p);
    if(!local(p))return false;
    if(msg==WM_LBUTTONDOWN){
        if(const Hit* hit=hitAt(p))act(*hit);
        // 和顶栏一样：顶栏空白处按住可以拖动窗口
        else if(!headerLive&&p.y<headerBottom){ReleaseCapture();SendMessageW(hwnd,WM_NCLBUTTONDOWN,HTCAPTION,0);}
    }
    return true; // 落在本地导航上的其它鼠标消息（移动、滚轮、右键）不交给还看不见的网页
}
bool cursor(HWND hwnd){
    POINT p{};GetCursorPos(&p);ScreenToClient(hwnd,&p);if(!local(p))return false;
    SetCursor(LoadCursorW(nullptr,navigated?IDC_APPSTARTING:hitAt(p)?IDC_HAND:IDC_ARROW));return true;
}
#ifndef BILI_LEGACY_WIN7
bool pointer(HWND hwnd,WPARAM wp){
    POINTER_INFO info{};if(!GetPointerInfo(GET_POINTERID_WPARAM(wp),&info)||info.pointerType==PT_MOUSE)return false;
    POINT p=info.ptPixelLocation;ScreenToClient(hwnd,&p);return local(p);
}
#endif
}

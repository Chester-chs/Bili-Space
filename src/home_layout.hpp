#pragma once
// 启动时本地导航的记录格式和校验（home_start.hpp 用；不依赖窗口和网页视图，tests/home-layout-native.cpp 直接测它）。
// 记录来自网页，B 站页面上的任何脚本都能伪造，一律按不可信输入处理：条数、文字长度和字符、颜色格式、字体、坐标范围、
// 地址（只认 www/t.bilibili.com 的简单路径，不带参数，外加精选的固定地址）逐项校验，有一项不合格整条丢弃。
// 频道记录来自首页，还要大小合理、落在首页顶部，并且整条在顶栏那一条下面（belowHeader），盖不住整个窗口，也盖不住顶栏。
// 需要调用方先提供 json、wide()、utf8() 和 trusted()。
namespace homeStart {
constexpr int formatVersion=1;
constexpr size_t maxItems=48;
// 频道按钮的上限（CSS 像素，乘记录时的 dpr 换成物理像素）：measureHomeChannels 只量顶边在首页顶部 300 像素内的按钮，
// 真实的按钮连大图标频道也不到 80 像素高。每项宽不过窗口一半、高不过 160，整项落在顶部 300+160 以内。
constexpr double channelBand=300,channelTallest=160;
const std::wstring homeUrl=L"https://www.bilibili.com/";
// 允许的字体：页面里的字体名 → GDI 字体名。自带的抖音美好体在 GDI 里叫 DouyinSans，用到时只为本进程临时装上。
constexpr const char* fontKeys[]{"BiliDouyin","Microsoft YaHei UI","Microsoft YaHei","Segoe UI"};
constexpr const wchar_t* fontFaces[]{L"DouyinSans",L"Microsoft YaHei UI",L"Microsoft YaHei",L"Segoe UI"};
constexpr int defaultFont=1;
// 会改变顶栏或频道按钮样子的设置。记录时算成签名一起存，启动时签名不同就不重放。enhance.js 的 HOME_LAYOUT_PREFS 是同一份名单。
constexpr const char* layoutPrefs[]{"theme","accent","font","language","zoom","autoZoom","autoZoomTarget","showChannels","homeBanner","categorySelection","categoryPreset","feedMargin","feedColumns","feedFixedColumns","searchWidth","trafficLights","logoAutoHide","showClock","experimentalFrost","hideAds","slimPages","wallpaper","wallpaperDim","pluginsDisabled","headerHome","headerSwipe","headerDynamic","headerHistory","headerBrand","headerSearch","headerFavorites","headerWatchlater","headerMessages","headerUpload","headerAccount","headerBack"};
const std::set<std::string> languages{"zh-CN","zh-TW","zh-HK","yue","en","ja","ko","es","fr","de","ru","pt-BR","lolcat"};

enum class Kind:unsigned char{box,text,link,minimize,maximize,close};
constexpr const char* kindNames[]{"box","text","link","min","max","close"};
struct Rgba{BYTE r=0,g=0,b=0,a=0;};
struct Item{
    Kind kind=Kind::box;RECT r{};Rgba fill,ink,line;float radius=0,lineWidth=0;bool underline=false; // radius、lineWidth 是 CSS 像素
    std::wstring text;int tx=0,ty=0;float size=0;int weight=400,font=defaultFont;                     // tx、ty 是文字左端和基线
    std::wstring href;bool glyph=false;RECT icon{};float stroke=0;                                     // stroke 是图标自己的单位（16 格）
};
// 记录时窗口的样子：客户区物理像素、DPI、文字缩放（百分比）、页面缩放（千分比）、实际主题、语言和设置签名
struct Context{int w=0,h=0,dpi=0,text=0,zoom=0;std::string theme,lang,sig;};
struct Part{bool valid=false;int w=0,h=0;double dpr=1,ui=1;std::string theme,lang;bool hasPage=false;Rgba page;std::vector<Item> items;Context ctx;};

bool number(const json& j,const char* key,double low,double high,double& out){
    const auto it=j.find(key);if(it==j.end()||!it->is_number())return false;
    const double v=it->get<double>();if(!std::isfinite(v)||v<low||v>high)return false;out=v;return true;
}
bool integer(const json& j,const char* key,int low,int high,int& out){double v=0;if(!number(j,key,low,high,v))return false;out=int(std::lround(v));return true;}
const std::string* str(const json& j,const char* key){const auto it=j.find(key);return it!=j.end()&&it->is_string()?&it->get_ref<const std::string&>():nullptr;}
// 只认 #rgb/#rgba/#rrggbb/#rrggbbaa 和 rgb()/rgba()
bool color(const json& v,Rgba& out){
    if(!v.is_string())return false;const auto& s=v.get_ref<const std::string&>();if(s.size()<4||s.size()>40)return false;
    auto hex=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;};
    if(s[0]=='#'){
        const size_t n=s.size()-1;if(n!=3&&n!=4&&n!=6&&n!=8)return false;int d[8]{};
        for(size_t i=0;i<n;++i)if((d[i]=hex(s[i+1]))<0)return false;
        if(n<=4)out={BYTE(d[0]*17),BYTE(d[1]*17),BYTE(d[2]*17),BYTE(n==4?d[3]*17:255)};
        else out={BYTE(d[0]*16+d[1]),BYTE(d[2]*16+d[3]),BYTE(d[4]*16+d[5]),BYTE(n==8?d[6]*16+d[7]:255)};
        return true;
    }
    static const std::regex functional(R"(rgba?\((\d{1,3}), ?(\d{1,3}), ?(\d{1,3})(?:, ?(0|1|0?\.\d{1,4}|1\.0{1,4}))?\))");
    std::smatch m;if(!std::regex_match(s,m,functional))return false;
    int c[3]{};for(int i=0;i<3;++i){c[i]=std::stoi(m[i+1].str());if(c[i]>255)return false;}
    const double a=m[4].matched?std::stod(m[4].str()):1.0;
    out={BYTE(c[0]),BYTE(c[1]),BYTE(c[2]),BYTE(std::lround(std::clamp(a,0.0,1.0)*255))};return true;
}
// 按钮上的字：最多 16 个 UTF-16 单元，不能有控制字符、方向控制符和零宽字符
bool label(const json& v,std::wstring& out){
    if(!v.is_string())return false;const auto& s=v.get_ref<const std::string&>();if(s.empty()||s.size()>64)return false;
    out=wide(s);if(out.empty()||out.size()>16)return false;
    for(const wchar_t c:out)
        if(c<0x20||(c>=0x7f&&c<=0x9f)||c==0x061c||c==0x200b||c==0x200e||c==0x200f||(c>=0x202a&&c<=0x202e)||(c>=0x2060&&c<=0x206f)||c==0xfeff||c>=0xfff0)return false;
    return out.find_first_not_of(L' ')!=std::wstring::npos;
}
// 去处只认 www/t.bilibili.com 的简单路径，不带参数和片段；精选是唯一的例外，固定写死
bool address(const json& v,std::wstring& out){
    if(!v.is_string())return false;const auto& s=v.get_ref<const std::string&>();if(s.size()>200)return false;
    static const std::regex site(R"(https://(?:www|t)\.bilibili\.com(?:/[A-Za-z0-9/_.\-]*)?)");
    if(s!="https://www.bilibili.com/#swipe"&&(!std::regex_match(s,site)||s.find("//",8)!=std::string::npos||s.find("..")!=std::string::npos))return false;
    out=wide(s);return !out.empty()&&trusted(out);
}
bool item(const json& j,const Part& p,bool header,Item& it){
    if(!j.is_object())return false;
    const auto* kind=str(j,"k");if(!kind)return false;
    const auto at=std::find_if(std::begin(kindNames),std::end(kindNames),[&](const char* name){return *kind==name;});if(at==std::end(kindNames))return false;
    it.kind=Kind(at-std::begin(kindNames));
    // 频道记录里只有链接和图标的彩色底（measureHomeChannels 只发这两种）；窗口按钮和纯文字只属于顶栏。不然首页上的脚本
    // 伪造一条盖满窗口的「关闭」频道项，下次启动时点窗口里哪里都会关掉窗口。
    if(!header&&it.kind!=Kind::link&&it.kind!=Kind::box)return false;
    int x=0,y=0,w=0,h=0;
    if(!integer(j,"x",0,p.w,x)||!integer(j,"y",0,p.h,y)||!integer(j,"w",1,p.w,w)||!integer(j,"h",1,p.h,h)||x+w>p.w+2||y+h>p.h+2)return false;
    // 频道项不能大得离谱、也不能在首页顶部以外：不然一条盖满窗口的伪造链接，下次启动时点窗口里哪里都会打开它
    if(!header&&(w*2>p.w||h>std::lround(channelTallest*p.dpr)||y+h>std::lround((channelBand+channelTallest)*p.dpr)+2))return false;
    it.r={x,y,x+w,y+h};
    double v=0;
    if(j.contains("bg")&&!color(j.at("bg"),it.fill))return false;
    if(j.contains("rad")){if(!number(j,"rad",0,256,v))return false;it.radius=float(v);}
    if(j.contains("bc")||j.contains("bw")){if(!j.contains("bc")||!color(j.at("bc"),it.line)||!number(j,"bw",.25,8,v))return false;it.lineWidth=float(v);}
    if(j.contains("u")){if(it.kind!=Kind::box||!j.at("u").is_boolean())return false;it.underline=j.at("u").get<bool>();}
    if(it.kind==Kind::text||it.kind==Kind::link){
        if(!j.contains("t")||!label(j.at("t"),it.text)||!integer(j,"tx",0,p.w,it.tx)||!integer(j,"ty",0,p.h,it.ty)||!j.contains("c")||!color(j.at("c"),it.ink)||!number(j,"fs",8,40,v))return false;
        it.size=float(v);
        if(j.contains("fw")&&!integer(j,"fw",100,1000,it.weight))return false;
        if(j.contains("ff")){const auto* family=str(j,"ff");if(!family)return false;for(int i=0;i<int(std::size(fontKeys));++i)if(*family==fontKeys[i])it.font=i;}
    }else if(j.contains("t"))return false;
    if(j.contains("href")&&(it.kind!=Kind::link||!address(j.at("href"),it.href)))return false;
    const bool button=it.kind==Kind::minimize||it.kind==Kind::maximize||it.kind==Kind::close;
    if(j.contains("ix")){
        int ix=0,iy=0,iw=0,ih=0;
        if(!button||!integer(j,"ix",0,p.w,ix)||!integer(j,"iy",0,p.h,iy)||!integer(j,"iw",2,256,iw)||!integer(j,"ih",2,256,ih))return false;
        if(ix<it.r.left-2||iy<it.r.top-2||ix+iw>it.r.right+2||iy+ih>it.r.bottom+2)return false;
        if(!j.contains("c")||!color(j.at("c"),it.ink)||!number(j,"sw",.25,6,v))return false;
        it.glyph=true;it.icon={ix,iy,ix+iw,iy+ih};it.stroke=float(v);
    }
    if(it.kind==Kind::box&&!it.fill.a&&!(it.lineWidth>0&&it.line.a))return false;
    return true;
}
// 一条记录（顶栏或频道）。w、h 是网页量的时候它自己的物理像素大小，所有坐标都不能超出它。
bool part(const json& j,bool header,Part& p){
    if(!j.is_object())return false;
    int version=0;if(!integer(j,"v",formatVersion,formatVersion,version))return false;
    if(!integer(j,"w",200,16384,p.w)||!integer(j,"h",150,16384,p.h)||!number(j,"dpr",.5,8,p.dpr))return false;
    if(j.contains("ui")&&!number(j,"ui",.5,3,p.ui))return false;
    const auto* theme=str(j,"theme");const auto* lang=str(j,"lang");
    if(!theme||(*theme!="dark"&&*theme!="light")||!lang||!languages.count(*lang))return false;
    p.theme=*theme;p.lang=*lang;
    if(!header){if(!j.contains("page")||!color(j.at("page"),p.page)||p.page.a!=255)return false;p.hasPage=true;}
    const auto list=j.find("items");if(list==j.end()||!list->is_array()||list->size()>maxItems)return false;
    p.items.clear();p.items.reserve(list->size());
    for(const auto& entry:*list){Item it;if(!item(entry,p,header,it))return false;p.items.push_back(std::move(it));}
    // 顶栏总得有能点的导航
    if(header&&std::none_of(p.items.begin(),p.items.end(),[](const Item& it){return it.kind==Kind::link&&!it.href.empty();}))return false;
    p.valid=true;return true;
}
// 顶栏那一条的下沿：顶栏记录里最低的一项。本地导航在这一条上接住顶栏的点击、空白处拖动窗口，页面层先露出时也裁掉这一条。
long stripBottom(const Part& header){long bottom=0;for(const auto& it:header.items)bottom=std::max<long>(bottom,it.r.bottom);return bottom;}
// 频道记录整条在顶栏那一条下面：每一项的框和字（基线往上一个字号）都不伸进去，差 2 像素以内算贴着。顶栏记录只来自顶栏层，
// 频道记录首页上的脚本也能伪造：伸进顶栏的频道项会画在本地顶栏上面，还会抢走顶栏空白处的拖动。
bool belowHeader(const Part& header,const Part& channels){
    const long strip=stripBottom(header)-2;
    for(const auto& it:channels.items){
        if(it.r.top<strip)return false;
        if(!it.text.empty()&&it.ty-std::lround(it.size*channels.dpr)<strip)return false;
    }
    return true;
}
bool context(const json& j,Context& c){
    if(!j.is_object())return false;
    if(!integer(j,"w",200,16384,c.w)||!integer(j,"h",150,16384,c.h)||!integer(j,"dpi",48,960,c.dpi)||!integer(j,"text",100,225,c.text)||!integer(j,"zoom",250,5000,c.zoom))return false;
    const auto* theme=str(j,"theme");const auto* lang=str(j,"lang");const auto* sig=str(j,"sig");
    if(!theme||(*theme!="dark"&&*theme!="light")||!lang||!languages.count(*lang)||!sig||sig->size()!=16||sig->find_first_not_of("0123456789abcdef")!=std::string::npos)return false;
    c.theme=*theme;c.lang=*lang;c.sig=*sig;return true;
}
std::string hexColor(Rgba c){char b[12];snprintf(b,sizeof b,"#%02x%02x%02x%02x",c.r,c.g,c.b,c.a);return b;}
double tidy(double v){return std::round(v*100)/100;}
// 存盘的格式就是消息的格式加上 ctx，读回来时走同一套校验
json serialize(const Part& p){
    json items=json::array();
    for(const auto& it:p.items){
        json o{{"k",kindNames[int(it.kind)]},{"x",it.r.left},{"y",it.r.top},{"w",it.r.right-it.r.left},{"h",it.r.bottom-it.r.top}};
        if(it.fill.a)o["bg"]=hexColor(it.fill);
        if(it.radius>0)o["rad"]=tidy(it.radius);
        if(it.lineWidth>0){o["bc"]=hexColor(it.line);o["bw"]=tidy(it.lineWidth);}
        if(it.underline)o["u"]=true;
        if(!it.text.empty()){o["t"]=utf8(it.text);o["tx"]=it.tx;o["ty"]=it.ty;o["c"]=hexColor(it.ink);o["fs"]=tidy(it.size);o["fw"]=it.weight;o["ff"]=fontKeys[it.font];}
        if(!it.href.empty())o["href"]=utf8(it.href);
        if(it.glyph){o["ix"]=it.icon.left;o["iy"]=it.icon.top;o["iw"]=it.icon.right-it.icon.left;o["ih"]=it.icon.bottom-it.icon.top;o["c"]=hexColor(it.ink);o["sw"]=tidy(it.stroke);}
        items.push_back(std::move(o));
    }
    json j{{"v",formatVersion},{"w",p.w},{"h",p.h},{"dpr",std::round(p.dpr*10000)/10000},{"ui",std::round(p.ui*1000)/1000},{"theme",p.theme},{"lang",p.lang},{"items",std::move(items)},
        {"ctx",{{"w",p.ctx.w},{"h",p.ctx.h},{"dpi",p.ctx.dpi},{"text",p.ctx.text},{"zoom",p.ctx.zoom},{"theme",p.ctx.theme},{"lang",p.ctx.lang},{"sig",p.ctx.sig}}}};
    if(p.hasPage)j["page"]=hexColor(p.page);
    return j;
}
// 相关设置的签名（FNV-1a）；缺的键记成 null
std::string signatureOf(const json& settings){
    json values=json::object();for(const char* key:layoutPrefs){const auto it=settings.find(key);values[key]=it==settings.end()?json():*it;}
    const auto text=values.dump();unsigned long long h=1469598103934665603ull;for(const unsigned char c:text){h^=c;h*=1099511628211ull;}
    char out[20];snprintf(out,sizeof out,"%016llx",h);return out;
}
bool within(long a,long b,long d){return std::abs(a-b)<=d;}
// 窗口和记录时一样：客户区差 2 像素以内，DPI、文字缩放、主题、语言、设置签名都相同，页面缩放差千分之一以内
bool fits(const Context& a,const Context& b){return within(a.w,b.w,2)&&within(a.h,b.h,2)&&a.dpi==b.dpi&&a.text==b.text&&within(a.zoom,b.zoom,1)&&a.theme==b.theme&&a.lang==b.lang&&a.sig==b.sig;}
bool sameColor(Rgba a,Rgba b){return within(a.r,b.r,3)&&within(a.g,b.g,3)&&within(a.b,b.b,3)&&within(a.a,b.a,8);}
bool sameRect(const RECT& a,const RECT& b){return within(a.left,b.left,2)&&within(a.top,b.top,2)&&within(a.right,b.right,2)&&within(a.bottom,b.bottom,2);}
// 网页量出来的和正在画的是不是一回事（位置差 2 像素、颜色差一点点以内）
bool sameLayout(const Part& a,const Part& b){
    if(a.items.size()!=b.items.size()||a.hasPage!=b.hasPage||(a.hasPage&&!sameColor(a.page,b.page)))return false;
    for(size_t i=0;i<a.items.size();++i){
        const auto& x=a.items[i];const auto& y=b.items[i];
        if(x.kind!=y.kind||x.text!=y.text||x.href!=y.href||x.underline!=y.underline||x.glyph!=y.glyph||!sameRect(x.r,y.r)||!sameColor(x.fill,y.fill))return false;
        if(!x.text.empty()&&(x.font!=y.font||x.weight!=y.weight||std::abs(x.size-y.size)>.5f||!within(x.tx,y.tx,2)||!within(x.ty,y.ty,2)||!sameColor(x.ink,y.ink)))return false;
        if(x.glyph&&(!sameRect(x.icon,y.icon)||!sameColor(x.ink,y.ink)))return false;
    }
    return true;
}
bool homePage(const std::wstring& uri){
    static const std::wregex home(LR"(https://www\.bilibili\.com/(?:zh-Hans/?)?(?:index\.html)?(?:\?[^#]*)?)");
    return uri.size()<=2048&&std::regex_match(uri,home);
}
}

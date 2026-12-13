// 启动时本地导航的记录校验：网页（包括伪造的）交来的 home-layout 必须逐项合格，存盘格式读回来不变。
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <regex>
#include <set>
#include <string>
#include <vector>
#include "json.hpp"
using json=nlohmann::json;
std::wstring wide(const std::string& value){
    if(value.empty())return {};
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),nullptr,0);
    std::wstring s(n,0);if(n)MultiByteToWideChar(CP_UTF8,0,value.data(),int(value.size()),s.data(),n);return s;
}
std::string utf8(const std::wstring& s){
    int n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);
    std::string v(n,0);if(n)WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),v.data(),n,nullptr,nullptr);return v;
}
// 和 main.cpp 的 trusted() 一样只认 B 站自己的域名
bool trusted(const std::wstring& uri){for(auto host:{L"https://www.bilibili.com/",L"https://t.bilibili.com/"})if(uri.rfind(host,0)==0)return true;return uri==L"https://t.bilibili.com";}
#include "../src/home_layout.hpp"
using namespace homeStart;

json header(){
    return json{{"part","header"},{"v",1},{"w",1920},{"h",1047},{"dpr",1.1},{"theme","dark"},{"lang","zh-CN"},{"ui",1},{"items",json::array({
        json{{"k","box"},{"x",0},{"y",0},{"w",1920},{"h",70},{"bg","rgba(32,32,35,1)"}},
        json{{"k","text"},{"x",59},{"y",24},{"w",60},{"h",22},{"t","Bili-"},{"tx",59},{"ty",41},{"c","rgba(238,238,240,1)"},{"fs",17.6},{"fw",700},{"ff","BiliDouyin"}},
        json{{"k","link"},{"x",188},{"y",15},{"w",58},{"h",39},{"t","首页"},{"tx",200},{"ty",40},{"c","rgba(238,238,240,1)"},{"fs",15.4},{"ff","BiliDouyin"},{"href","https://www.bilibili.com/"},{"rad",11}},
        json{{"k","box"},{"u",true},{"x",203},{"y",62},{"w",28},{"h",2},{"bg","rgba(251,114,153,1)"},{"rad",2.2}},
        json{{"k","link"},{"x",251},{"y",15},{"w",58},{"h",39},{"t","动态"},{"tx",263},{"ty",40},{"c","rgba(238,238,240,0.6)"},{"fs",15.4},{"href","https://t.bilibili.com/"}},
        json{{"k","link"},{"x",314},{"y",15},{"w",58},{"h",39},{"t","精选"},{"tx",326},{"ty",40},{"c","rgba(238,238,240,0.6)"},{"fs",15.4},{"href","https://www.bilibili.com/#swipe"}},
        json{{"k","box"},{"x",1070},{"y",13},{"w",460},{"h",43},{"bg","rgba(238,238,240,0.06)"},{"bc","rgba(238,238,240,0.13)"},{"bw",1},{"rad",9.9}},
        json{{"k","min"},{"x",1767},{"y",15},{"w",31},{"h",39},{"rad",6.6},{"ix",1775},{"iy",27},{"iw",15},{"ih",15},{"c","rgba(238,238,240,1)"},{"sw",1.5}},
        json{{"k","max"},{"x",1801},{"y",15},{"w",31},{"h",39}},
        json{{"k","close"},{"x",1835},{"y",15},{"w",31},{"h",39}}
    })}};
}
// 首页量出来的频道按钮：只有链接和大图标频道的彩色圆底
json channels(){
    return json{{"part","channels"},{"v",1},{"w",1920},{"h",1047},{"dpr",1.1},{"theme","dark"},{"lang","zh-CN"},{"ui",1},{"page","#161618"},{"items",json::array({
        json{{"k","link"},{"x",135},{"y",88},{"w",45},{"h",70},{"t","动态"},{"tx",143},{"ty",150},{"c","rgba(230,230,235,1)"},{"fs",13},{"href","https://t.bilibili.com/"}},
        json{{"k","box"},{"x",141},{"y",88},{"w",35},{"h",35},{"bg","rgba(255,106,33,1)"},{"rad",16}},
        json{{"k","link"},{"x",308},{"y",96},{"w",85},{"h",35},{"t","番剧"},{"tx",332},{"ty",119},{"c","rgba(230,230,235,1)"},{"fs",14},{"bg","rgba(41,41,46,1)"},{"rad",6},{"href","https://www.bilibili.com/anime/"}}
    })}};
}
bool accepts(const json& j,bool isHeader=true){Part p;return part(j,isHeader,p);}
json with(json j,size_t index,const char* key,const json& value){j["items"][index][key]=value;return j;}
json without(json j,size_t index,const char* key){j["items"][index].erase(key);return j;}

int wmain(){
    const auto base=header();
    Part p;assert(part(base,true,p));assert(p.items.size()==10);assert(p.items[3].underline);assert(p.items[7].glyph);
    assert(p.items[1].font==0&&p.items[1].weight==700);assert(p.items[4].ink.a==153);assert(p.items[5].href==L"https://www.bilibili.com/#swipe");
    // 地址：只认 www/t.bilibili.com 的简单路径和精选
    for(const char* ok:{"https://www.bilibili.com/","https://www.bilibili.com/history","https://www.bilibili.com/c/douga/","https://www.bilibili.com/v/popular/all","https://t.bilibili.com/"})assert(accepts(with(base,2,"href",ok)));
    for(const char* bad:{"https://evil.example/","https://www.bilibili.com.evil.example/","https://evil.example/www.bilibili.com/","http://www.bilibili.com/","javascript:alert(1)","https://www.bilibili.com/?spm_id_from=1","https://www.bilibili.com/anime/#top",
        "https://live.bilibili.com/","https://www.bilibili.com//evil.example/","https://www.bilibili.com/../x","https://www.bilibili.com/a b","https://user@www.bilibili.com/","https://www.bilibili.com:8443/","data:text/html,1","https://www.bilibili.com/%2e%2e/"})
        assert(!accepts(with(base,2,"href",bad)));
    assert(!accepts(with(base,1,"href","https://www.bilibili.com/"))); // 只有链接能带地址
    // 文字：最多 16 个 UTF-16 单元，不能有控制、方向和零宽字符，不能是空白
    assert(accepts(with(base,2,"t","1234567890123456")));
    assert(!accepts(with(base,2,"t","12345678901234567")));
    for(const char* bad:{"\x01\xE9\xA6\x96","\xE9\xA6\x96\x0A","\xE2\x80\xAE" "abc","a\xE2\x80\x8B" "b","\xEF\xBB\xBF" "x","   ",""})assert(!accepts(with(base,2,"t",bad)));
    assert(!accepts(without(base,2,"t")));assert(!accepts(with(base,2,"t",12)));
    // 位置：整数或数字，不能出窗口（量的时候的 w、h）
    assert(!accepts(with(base,0,"w",1921)));{auto j=with(base,0,"x",2);assert(accepts(j));j["items"][0]["x"]=3;assert(!accepts(j));}
    assert(!accepts(with(base,2,"x",-1)));assert(!accepts(with(base,2,"y",1047)));assert(!accepts(with(base,2,"h",0)));
    assert(!accepts(with(base,2,"x","188")));assert(!accepts(with(base,2,"x",1e300)));assert(!accepts(with(base,2,"tx",1921)));assert(!accepts(with(base,2,"ty",-3)));
    assert(!accepts(with(base,7,"ix",1700)));assert(!accepts(with(base,7,"iw",1)));assert(!accepts(with(base,8,"ix",1810))); // 图标要在按钮里、要有颜色和线宽
    // 条数
    {auto many=base;while(many["items"].size()<maxItems)many["items"].push_back(base["items"][9]);assert(accepts(many));many["items"].push_back(base["items"][9]);assert(!accepts(many));}
    // 颜色只认 rgb()/rgba()/#hex
    for(const char* ok:{"#fff","#ffff","#202023","#202023ff","rgb(1,2,3)","rgba(1, 2, 3, 0.5)","rgba(1,2,3,1)"})assert(accepts(with(base,0,"bg",ok)));
    for(const char* bad:{"color(srgb 1 1 1)","rgb(256,0,0)","rgba(1,2,3,2)","rgba(1,2,3,-1)","#12345","red","rgb(1,2,3);x","url(x)",""})assert(!accepts(with(base,0,"bg",bad)));
    // 字号、字重、字体
    assert(!accepts(with(base,2,"fs",41)));assert(!accepts(with(base,2,"fs",7)));assert(!accepts(with(base,2,"fw",1001)));
    {Part q;assert(part(with(base,2,"ff","Comic Sans MS"),true,q));assert(q.items[2].font==defaultFont);}
    // 类别、空盒子、下划线只能在盒子上、顶栏要有能点的导航
    assert(!accepts(with(base,0,"k","script")));assert(!accepts(without(base,0,"bg")));assert(!accepts(with(base,2,"u",true)));
    {auto none=base;for(auto& item:none["items"])item.erase("href");assert(!accepts(none));}
    assert(!accepts(with(base,6,"bw",9)));assert(!accepts(without(base,6,"bc")));
    // 整条：版本、尺寸、主题、语言
    {auto j=base;j["v"]=2;assert(!accepts(j));j=base;j["theme"]="sepia";assert(!accepts(j));j=base;j["lang"]="xx";assert(!accepts(j));j=base;j["w"]=199;assert(!accepts(j));j=base;j["dpr"]=0;assert(!accepts(j));j=base;j["items"]="x";assert(!accepts(j));}
    // 频道：页面底色必须有，而且不透明
    {auto c=channels();assert(accepts(c,false));c["page"]="rgba(22,22,24,0.5)";assert(!accepts(c,false));c.erase("page");assert(!accepts(c,false));}
    // 频道里只能有链接和彩色底：窗口按钮和纯文字（只有顶栏才有）整条不收，盖满窗口的「关闭」也一样；同样的项顶栏照收
    {const auto c=channels();
     for(const char* kind:{"min","max","close"}){
         const json cover{{"k",kind},{"x",0},{"y",0},{"w",1920},{"h",1047}};
         auto j=c;j["items"].push_back(cover);assert(!accepts(j,false));
         auto h=base;h["items"].push_back(cover);assert(accepts(h,true));
     }
     auto j=c;j["items"].push_back(base["items"][1]);assert(!accepts(j,false));
     assert(!accepts(with(c,1,"k","close"),false));
     auto asChannels=base;asChannels["page"]="#161618";assert(!accepts(asChannels,false));}
    // 频道项的大小和位置有上限（dpr 1.1）：宽不过窗口一半（960）、高不过 160×1.1=176，整项在顶部 460×1.1=506（差 2）以内。
    // 盖满窗口的链接整条不收，同样大的顶栏项照收；彩色底也一样
    {const auto c=channels();
     const json cover{{"k","link"},{"x",0},{"y",0},{"w",1920},{"h",1047},{"t","x"},{"tx",20},{"ty",40},{"c","#fff"},{"fs",14},{"href","https://www.bilibili.com/"}};
     auto j=c;j["items"].push_back(cover);assert(!accepts(j,false));
     auto h=base;h["items"].push_back(cover);assert(accepts(h,true));
     assert(accepts(with(c,2,"w",960),false));assert(!accepts(with(c,2,"w",961),false));
     assert(accepts(with(c,2,"h",176),false));assert(!accepts(with(c,2,"h",177),false));
     assert(accepts(with(c,2,"y",473),false));assert(!accepts(with(c,2,"y",474),false));
     assert(!accepts(with(c,1,"w",961),false));assert(!accepts(with(c,1,"h",177),false));assert(!accepts(with(c,1,"y",500),false));
     // 存盘的记录读回来走同一套校验
     Part ok;assert(part(c,false,ok));ok.items[2].r.right=ok.items[2].r.left+961;ok.ctx={1920,1047,106,100,1100,"dark","zh-CN","0123456789abcdef"};
     Part back;assert(!part(serialize(ok),false,back));}
    // 频道记录整条在顶栏那一条（顶栏最低的一项，这里是 70）下面：框伸进去、或者框在下面字写进去（基线往上一个字号，14×1.1≈15）都不行；
    // 贴边差 2 像素以内照常
    {Part h;assert(part(base,true,h));assert(stripBottom(h)==70);
     auto below=[&](const json& j){Part q;assert(part(j,false,q));return belowHeader(h,q);};
     const auto c=channels();assert(below(c));
     assert(below(with(c,2,"y",68)));assert(!below(with(c,2,"y",67)));
     assert(!below(with(c,1,"y",0)));
     assert(below(with(c,2,"ty",83)));assert(!below(with(c,2,"ty",82)));
     // 大小合规、但横在顶栏上的伪造链接：整条不重放
     auto j=c;j["items"].push_back(json{{"k","link"},{"x",0},{"y",0},{"w",900},{"h",70},{"t","x"},{"tx",20},{"ty",40},{"c","#fff"},{"fs",14},{"href","https://www.bilibili.com/"}});
     assert(accepts(j,false));assert(!below(j));}
    // 存盘再读回来完全一样，比对算一致
    {Part a;assert(part(base,true,a));a.ctx={1920,1047,106,100,1100,"dark","zh-CN","0123456789abcdef"};const auto saved=serialize(a);
     Part b;assert(part(saved,true,b));assert(context(saved.at("ctx"),b.ctx));assert(serialize(b).dump()==saved.dump());assert(sameLayout(a,b));
     auto moved=base;moved["items"][2]["x"]=192;Part c;assert(part(moved,true,c));assert(!sameLayout(a,c));
     moved=base;moved["items"][2]["x"]=190;Part d;assert(part(moved,true,d));assert(sameLayout(a,d)); // 2 像素以内算一样
     moved=base;moved["items"][4]["t"]="历史";Part e;assert(part(moved,true,e));assert(!sameLayout(a,e));
     auto ctx=saved.at("ctx");ctx["sig"]="nothex!!nothex!!";Context bad;assert(!context(ctx,bad));}
    // 窗口要和记录时一样
    {const Context a{1920,1047,106,100,1100,"dark","zh-CN","0123456789abcdef"};Context b=a;assert(fits(a,b));b.w=1922;assert(fits(a,b));b.w=1923;assert(!fits(a,b));
     b=a;b.dpi=96;assert(!fits(a,b));b=a;b.text=125;assert(!fits(a,b));b=a;b.zoom=1102;assert(!fits(a,b));b=a;b.theme="light";assert(!fits(a,b));b=a;b.lang="en";assert(!fits(a,b));b=a;b.sig="fedcba9876543210";assert(!fits(a,b));}
    // 设置签名：同样的设置同样的签名，相关设置一改就变，无关设置不影响
    {json s{{"theme","dark"},{"showChannels",true},{"volumeBoost",100}};const auto first=signatureOf(s);assert(first.size()==16&&first==signatureOf(s));
     s["volumeBoost"]=150;assert(signatureOf(s)==first);s["showChannels"]=false;assert(signatureOf(s)!=first);}
    // 只有首页本身算首页
    assert(homePage(L"https://www.bilibili.com/"));assert(homePage(L"https://www.bilibili.com/?spm_id_from=333"));assert(homePage(L"https://www.bilibili.com/index.html"));assert(homePage(L"https://www.bilibili.com/zh-Hans/"));
    assert(!homePage(L"https://www.bilibili.com/#swipe"));assert(!homePage(L"https://www.bilibili.com/video/BV1xx411c7mD"));assert(!homePage(L"https://t.bilibili.com/"));
    std::cout<<"Home layout validation tests passed\n";return 0;
}

#define wWinMain testedApplicationMain
#ifndef TARGET_CPP
#define TARGET_CPP "../src/main.cpp"
#endif
#include TARGET_CPP
#undef wWinMain
#include <iostream>

int wmain(){
    const std::wstring a=L"https://www.bilibili.com/video/BV1cjHK6GEJE/#bs-prewarm";
    const std::wstring b=L"https://www.bilibili.com/video/BV1xx411c7mD/#bs-prewarm";
    Tab t;
    auto begin=[&](const std::wstring& url,UINT64 id){
        clearPrewarm(&t);
        t.prewarmKey=videoTabKey(url);
        startPrewarmNavigation(&t,id,url,false);
    };
    // A is superseded by B. An old completion must neither mark B ready nor clear it.
    begin(a,1);begin(b,2);
    if(finishPrewarmNavigation(&t,1,false,0,b)||t.prewarmKey!=videoTabKey(b))return 1;
    if(finishPrewarmNavigation(&t,1,true,200,b)||t.prewarmNavigation!=2)return 2;
    startPrewarmNavigation(&t,1,a,true);
    if(!finishPrewarmNavigation(&t,2,true,200,b)||t.prewarmKey!=videoTabKey(b))return 3;
    if(finishPrewarmNavigation(&t,2,true,200,b))return 4;
    // Going back to the same BV cannot make the old A completion valid again.
    begin(a,3);begin(b,4);begin(a,5);
    if(finishPrewarmNavigation(&t,3,true,200,a)||t.prewarmNavigation!=5)return 5;
    if(finishPrewarmNavigation(&t,5,false,0,a)||!t.prewarmKey.empty())return 6;
    begin(a,6);
    if(finishPrewarmNavigation(&t,6,true,503,a)||!t.prewarmKey.empty())return 7;
    begin(a,7);
    if(finishPrewarmNavigation(&t,7,true,200,b)||!t.prewarmKey.empty())return 8;
    begin(a,8);
    startPrewarmNavigation(&t,8,a,true);
    if(!finishPrewarmNavigation(&t,8,true,0,a))return 9; // no HTTP status on older runtimes
    checkPrewarmSource(&t,a);
    if(!t.prewarmReady||t.prewarmKey.empty())return 10;
    checkPrewarmSource(&t,L"https://passport.bilibili.com/login");
    if(t.prewarmReady||t.prewarmNavigation||!t.prewarmKey.empty())return 11;
    begin(b,9);
    checkPrewarmSource(&t,a);
    if(t.prewarmNavigation!=9||t.prewarmKey!=videoTabKey(b))return 12;
    // Retrying the page an HTTP error left in the spare must reload it: navigating there only moves to the #fragment,
    // so no new load starts and the retry could never be confirmed.
    if(prewarmLoad(a,a)!=PrewarmLoad::reload)return 13;
    if(prewarmLoad(b,a)!=PrewarmLoad::navigate||prewarmLoad(L"",a)!=PrewarmLoad::navigate)return 14;
    if(prewarmLoad(L"https://www.bilibili.com/video/BV1cjHK6GEJE",a)!=PrewarmLoad::navigate)return 15;
    // Reloading a copy of the page that lost #bs-prewarm would start the video playing in the background.
    if(prewarmLoad(L"https://www.bilibili.com/video/BV1cjHK6GEJE/",a)!=PrewarmLoad::none)return 16;
    if(prewarmLoad(L"https://www.bilibili.com/video/BV1cjHK6GEJE/#reply",a)!=PrewarmLoad::none)return 17;
    std::cout<<"prewarm navigation checks passed\n";
    return 0;
}

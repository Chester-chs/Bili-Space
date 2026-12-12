#define wWinMain testedApplicationMain
#include TARGET_CPP
#undef wWinMain
#include <iostream>
int wmain(){
 json result;const std::wstring samples[]={L"BV1cjHK6GEJE",L"https://www.bilibili.com/video/BV1cjHK6GEJE?t=4.4",L"https://evilbilibili.com/video/BV1cjHK6GEJE",L"https://www.bilibili.com/video/BV1cjHK6GEJEx",L"https://evil.com/BV1cjHK6GEJE",L"not a video"};
 for(const auto& value:samples){
#if HAS_LINKS
 result[utf8(value)]=utf8(clipboardVideoUrl(value));
#else
 result[utf8(value)]="not implemented";
#endif
 }
#if HAS_LINKS
 if(clipboardVideoUrl(samples[0])!=L"https://www.bilibili.com/video/BV1cjHK6GEJE")return 1;
 if(clipboardVideoUrl(samples[1])!=samples[1])return 2;
 for(int i=2;i<6;i++)if(!clipboardVideoUrl(samples[i]).empty())return 3;
 if(externalWebUrl(L"javascript:alert(1)")||externalWebUrl(L"https://user:pass@example.com/"))return 4;
 if(!externalWebUrl(L"https://wwem.lanzouq.com/iSzsD2vewxad"))return 5;
 const std::wstring bv=L"https://www.bilibili.com/video/BV1cjHK6GEJE";
 auto target=[](const std::wstring& uri){return videoNavigationUrl(uri,videoTabKey(uri));};
 if(target(bv)!=bv+L"/")return 6;
 for(const auto* suffix:{L"?p=2&t=4.4&x=a%2Fb#reply",L"#bs-prewarm",L"?p=2#bs-prewarm"}){
  if(target(bv+suffix)!=bv+L"/"+suffix||target(bv+L"/"+suffix)!=bv+L"/"+suffix)return 7;
 }
 for(const auto* unchanged:{L"https://www.bilibili.com/zh-Hans/video/BV1cjHK6GEJE",L"https://www.bilibili.com/bangumi/play/ep123",
                            L"https://live.bilibili.com/123",L"https://www.bilibili.com/video/BV1cjHK6GEJE/extra",L"https://evilbilibili.com/video/BV1cjHK6GEJE"}){
  if(target(unchanged)!=unchanged)return 8;
 }
 const auto limit=bv+L"?"+std::wstring(4095-bv.size(),L'a');
 if(target(limit)!=limit)return 9;
 const auto fits=limit.substr(0,4095);
 if(target(fits)!=bv+L"/"+fits.substr(bv.size()))return 10;
#endif
 std::cout<<result.dump()<<std::endl;return 0;
}

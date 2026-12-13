const test=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const {app}=require('./ui-harness.cjs');
const main=fs.readFileSync('src/main.cpp','utf8');
const startup=fs.readFileSync('src/home_start.hpp','utf8');
const layout=fs.readFileSync('src/home_layout.hpp','utf8');
const composition=fs.readFileSync('src/composition56.hpp','utf8');
const enhance=fs.readFileSync('assets/enhance.js','utf8');
const wait=ms=>new Promise(r=>setTimeout(r,ms));
// 机器忙的时候 jsdom 建页面要好几秒、文档迟迟不到 complete：等到有了再比
const until=async(check,ms=20000)=>{const end=Date.now()+ms;while(!check()){if(Date.now()>end)throw Error('timed out');await wait(25);}};
const runtime={chromeHost:true,platform:'windows'};
const config={onboardingSeen:true,languageChosen:true};
// 消息来自 jsdom 的窗口：换成本进程的普通对象再比
const sent=a=>a.messages.filter(m=>m.type==='home-layout').map(m=>JSON.parse(JSON.stringify(m)));

// jsdom 不排版：按元素给出位置和计算样式，让记录逻辑量到一个确定的「真实页面」
function stage(w,{rects,styles,dpr=1.25}){
  w.devicePixelRatio=dpr;
  const find=(table,el,pseudo)=>{for(const [match,value] of table)if(match(el,pseudo))return value;return null;};
  w.Element.prototype.getBoundingClientRect=function(){const r=find(rects,this)||[0,0,0,0];return {left:r[0],top:r[1],width:r[2],height:r[3],right:r[0]+r[2],bottom:r[1]+r[3],x:r[0],y:r[1]};};
  const base={display:'block',visibility:'visible',opacity:'1',backgroundColor:'rgba(0, 0, 0, 0)',color:'rgb(160, 160, 170)',fontSize:'14px',fontFamily:'BiliDouyin, "Microsoft YaHei UI", sans-serif',fontWeight:'400',fontStyle:'normal',
    borderTopLeftRadius:'0px',borderTopWidth:'0px',borderRightWidth:'0px',borderBottomWidth:'0px',borderLeftWidth:'0px',borderTopStyle:'none',borderRightStyle:'none',borderBottomStyle:'none',borderLeftStyle:'none',
    borderTopColor:'rgb(0, 0, 0)',borderRightColor:'rgb(0, 0, 0)',borderBottomColor:'rgb(0, 0, 0)',borderLeftColor:'rgb(0, 0, 0)',boxShadow:'none',zoom:'1',stroke:'none',strokeWidth:'1px',transform:'none',content:'none',backgroundImage:'none',
    paddingLeft:'0px',paddingRight:'0px',paddingTop:'0px',paddingBottom:'0px',left:'auto',top:'auto',right:'auto',bottom:'auto',width:'auto',height:'auto'};
  const real=w.getComputedStyle.bind(w);
  w.getComputedStyle=(el,pseudo)=>{
    const own={...base,...(find(styles,el,pseudo||'')||{})};
    if(pseudo)return {...own,getPropertyValue:()=>''};
    const look=real(el);
    return new Proxy(look,{get(target,key){if(key==='getPropertyValue')return name=>name==='--bs-ui-scale'?'1':target.getPropertyValue(name);if(key in own)return own[key];const v=target[key];return typeof v==='function'?v.bind(target):v;}});
  };
}
const headerHtml='<!doctype html><html lang="zh-CN" data-bs-chrome-view="true"><head></head><body></body></html>';
function headerStage(w){
  const s=w.document.querySelector('#bili-space-root').shadowRoot;
  const route=name=>el=>el.matches?.(`.primary-nav a[data-route="${name}"]`);
  const routeText=name=>el=>el.matches?.('.route-text')&&el.parentElement?.matches(`[data-route="${name}"]`);
  const button=name=>el=>el.matches?.(`.window-actions [data-window="${name}"]`);
  const icon=name=>el=>el.tagName?.toLowerCase()==='svg'&&el.parentElement?.matches?.(`.window-actions [data-window="${name}"]`);
  const nav={home:150,swipe:202,dynamic:254,history:306};
  const rects=[[el=>el.id==='chrome',[0,0,1024,56]],[el=>el.matches?.('.brand-label'),[40,12,40,32]],[el=>el.matches?.('.brand-label b'),[62,12,40,32]],
    ...Object.entries(nav).flatMap(([name,x])=>[[route(name),[x,12,48,32]],[routeText(name),[x+10,18,28,20]]]),
    [el=>el.matches?.('.header-right>.search'),[560,10,280,36]],[el=>el.matches?.('.header-right>.search input'),[560,10,250,36]],
    [el=>el.matches?.('.account-wrap>.account'),[860,14,60,28]],
    ...['minimize','maximize','close'].flatMap((name,i)=>[[button(name),[930+i*31,12,28,32]],[icon(name),[937+i*31,21,14,14]]])];
  const styles=[[(el,p)=>el.id==='chrome'&&!p,{backgroundColor:'rgb(32, 32, 35)'}],
    [(el,p)=>el.matches?.('nav a[aria-current=page]')&&p==='::after',{content:'""',left:'12px',top:'40px',width:'24px',height:'2px',backgroundColor:'rgb(251, 114, 153)',borderTopLeftRadius:'2px'}],
    [(el,p)=>el.matches?.('.route-text')&&el.parentElement?.getAttribute('aria-current')==='page'&&!p,{color:'rgb(238, 238, 240)'}],
    [(el,p)=>el.matches?.('.header-right>.search')&&!p,{backgroundColor:'color(srgb 0.933 0.933 0.941 / 0.06)',borderTopLeftRadius:'9px',boxShadow:'rgba(238, 238, 240, 0.13) 0px 0px 0px 1px inset, rgba(0, 0, 0, 0.04) 0px 3px 14px 0px'}],
    [(el,p)=>el.matches?.('.header-right>.search input')&&p==='::placeholder',{color:'rgb(140, 140, 150)'}],
    [(el,p)=>el.matches?.('.header-right>.search input')&&!p,{paddingLeft:'14px'}],
    [(el,p)=>el.matches?.('.window-actions [data-window]')&&!p,{borderTopLeftRadius:'6px'}],
    [(el,p)=>el.tagName?.toLowerCase()==='svg'&&el.closest?.('.window-actions')&&!p,{stroke:'rgb(238, 238, 240)',strokeWidth:'1.5px'}]];
  stage(w,{rects,styles});
  return s;
}

test('header view records what it really draws: physical rects, text, colours, fonts and safe destinations',async()=>{
  const a=app({url:'https://www.bilibili.com/__bili_space_chrome__',html:headerHtml,runtime,config});
  try{
    const s=headerStage(a.w);
    a.w.BiliSpace.chromeActive({url:'https://www.bilibili.com/'});
    await until(()=>sent(a).length>0);
    assert.equal(sent(a).length,1);const m=sent(a)[0];
    assert.equal(m.part,'header');assert.equal(m.v,1);assert.equal(m.dpr,1.25);assert.equal(m.w,Math.round(a.w.innerWidth*1.25));assert.equal(m.h,Math.round(a.w.innerHeight*1.25));
    assert.equal(m.theme,'dark');assert.equal(m.lang,'zh-CN');assert.ok(m.items.length<=48);
    for(const item of m.items){
      for(const k of ['x','y','w','h'])assert.ok(Number.isInteger(item[k])&&item[k]>=0,k);
      assert.ok(item.x+item.w<=m.w&&item.y+item.h<=m.h);
      for(const k of ['bg','c','bc'])if(item[k]!==undefined)assert.match(item[k],/^rgba\(\d{1,3},\d{1,3},\d{1,3},(?:0|1|0?\.\d{1,3})\)$/);
      if(item.t!==undefined){assert.ok([...item.t].length<=12);assert.ok(item.fs>=8&&item.fs<=40);assert.ok(['BiliDouyin','Microsoft YaHei UI','Microsoft YaHei','Segoe UI'].includes(item.ff));}
      if(item.href!==undefined)assert.match(item.href,/^https:\/\/(?:www|t)\.bilibili\.com(?:\/[A-Za-z0-9/_.-]*)?(?:#swipe)?$/);
    }
    assert.deepEqual(m.items[0],{k:'box',x:0,y:0,w:1280,h:70,bg:'rgba(32,32,35,1)'});
    const links=m.items.filter(i=>i.k==='link'&&i.href);
    assert.deepEqual(links.map(i=>[i.t,i.href]),[['首页','https://www.bilibili.com/'],['精选','https://www.bilibili.com/#swipe'],['动态','https://t.bilibili.com/'],['历史','https://www.bilibili.com/history']]);
    const home=links[0];assert.deepEqual([home.x,home.y,home.w,home.h,home.tx],[188,15,60,40,200]);assert.equal(home.c,'rgba(238,238,240,1)');assert.equal(home.fs,14);assert.equal(home.ff,'BiliDouyin');
    // jsdom 没有字体度量：基线按文字框高度的 0.8 估
    assert.equal(home.ty,Math.round((18+20*.8)*1.25));
    // 当前页下划线：::after 的位置按链接的内容区算，物理像素
    const line=m.items.find(i=>i.u);assert.deepEqual(line,{k:'box',u:true,x:203,y:65,w:30,h:3,bg:'rgba(251,114,153,1)',rad:2});
    assert.equal(m.items.indexOf(line),m.items.indexOf(home)+1);
    // 搜索框：color-mix 的结果换成 rgba，inset 1px 阴影当描边；提示文字单独一项
    const search=m.items.find(i=>i.k==='box'&&i.bc);assert.deepEqual(search,{k:'box',x:700,y:13,w:350,h:45,bg:'rgba(238,238,240,0.06)',rad:9,bc:'rgba(238,238,240,0.13)',bw:1});
    const hint=m.items.find(i=>i.k==='text'&&i.t==='搜索你感兴趣的内容');assert.ok(hint);assert.equal(hint.tx,Math.round((560+14)*1.25));assert.equal(hint.c,'rgba(140,140,150,1)');
    // 没登录的「登录」入口画出来但不能点（不是允许的去处），登录地址也不会出现在记录里
    const account=m.items.find(i=>i.k==='link'&&!i.href);assert.ok(account&&account.t.includes('登录'));
    assert.ok(!JSON.stringify(m).includes('passport'));
    // 窗口按钮：哪个是哪个看 data-window，图标框和线宽一起记
    const buttons=m.items.filter(i=>['min','max','close'].includes(i.k));
    assert.deepEqual(buttons.map(b=>b.k),['min','max','close']);
    assert.deepEqual(buttons[0],{k:'min',x:1163,y:15,w:35,h:40,rad:6,ix:1171,iy:26,iw:18,ih:18,c:'rgba(238,238,240,1)',sw:1.5});

    // 同样的布局只发一次：路由、窗口大小事件、无关设置的回显都不会重复发
    a.w.BiliSpace.chromeActive({url:'https://www.bilibili.com/'});a.w.dispatchEvent(new a.w.Event('resize'));a.w.BiliSpace.acceptConfig({volumeBoost:120},0,'');
    await wait(1000);
    assert.equal(sent(a).length,1);
    // 离开首页、页面滚下去以后都不量
    a.w.BiliSpace.chromeActive({url:'https://www.bilibili.com/video/BV1xx411c7mD'});await wait(1000);
    assert.equal(sent(a).length,1);
    a.w.BiliSpace.chromeActive({url:'https://www.bilibili.com/'});a.w.BiliSpace.setPageScrolled(true);await wait(1000);
    assert.equal(sent(a).length,1);
    // 相关设置变了、布局跟着变才再发一次
    a.w.BiliSpace.setPageScrolled(false);a.w.BiliSpace.acceptConfig({headerSwipe:false},0,'');await until(()=>sent(a).length>1);
    assert.equal(sent(a).length,2);assert.ok(!sent(a)[1].items.some(i=>i.t==='精选'));
    assert.ok(s.querySelector('#chrome'));
  }finally{a.w.requestAnimationFrame=()=>0;await wait(30);a.close();}
});

test('home page records its channel buttons once, strips queries and leaves foreign hosts unclickable',async()=>{
  const html=`<!doctype html><html><head></head><body><div id="i_cecream"><div class="bili-header"><div class="bili-header__channel">
    <div class="channel-icons"><a class="channel-icons__item" href="//t.bilibili.com/?spm_id_from=333.1007.0.0"><div class="icon-bg"><svg viewBox="0 0 1 1"><path d="M0 0h1"/></svg></div><span class="icon-title">动态</span></a></div>
    <div class="channel-items__left"><a class="channel-link" href="//www.bilibili.com/anime/?spm_id_from=1">番剧</a><a class="channel-link" href="//live.bilibili.com/">直播</a><a class="channel-link" href="javascript:alert(1)">恶意</a><a class="channel-link" href="//www.bilibili.com/c/game/">游戏</a></div>
  </div></div></div></body></html>`;
  const a=app({html,runtime,config:{...config,homeBanner:false}});
  try{
    const w=a.w,link=t=>el=>el.matches?.('a')&&el.textContent.trim()===t;
    const rects=[[el=>el===w.document.documentElement,[0,0,1024,2000]],[link('动态'),[123,80,41,64]],[el=>el.matches?.('.icon-bg'),[128,80,32,32]],[el=>el.matches?.('.icon-title'),[130,120,28,20]],
      [link('番剧'),[280,87,77,32]],[link('直播'),[367,87,77,32]],[link('恶意'),[454,87,77,32]],[link('游戏'),[280,320,77,32]]];
    const styles=[[(el,p)=>el===w.document.body&&!p,{backgroundColor:'rgb(22, 22, 24)'}],[(el,p)=>el.matches?.('.icon-bg')&&!p,{backgroundColor:'rgb(255, 106, 33)',borderTopLeftRadius:'50%'}],
      [(el,p)=>el.matches?.('.channel-link')&&!p,{backgroundColor:'rgb(41, 41, 46)',borderTopLeftRadius:'6px',color:'rgb(230, 230, 235)'}]];
    stage(w,{rects,styles,dpr:1.1});
    await until(()=>sent(a).length>0);
    assert.equal(sent(a).length,1);const m=sent(a)[0];
    assert.equal(m.part,'channels');assert.equal(m.page,'rgba(22,22,24,1)');assert.equal(m.dpr,1.1);
    // 300 像素以下的（游戏）不记；去处去掉参数；直播不是允许的去处，画但不能点；javascript: 地址永远不会出现
    assert.deepEqual(m.items.filter(i=>i.k==='link').map(i=>[i.t,i.href]),[['动态','https://t.bilibili.com/'],['番剧','https://www.bilibili.com/anime/'],['直播',undefined],['恶意',undefined]]);
    assert.ok(!JSON.stringify(m).includes('javascript')&&!JSON.stringify(m).includes('spm_id_from'));
    // 频道记录里只有链接和彩色底：原生端对频道只收这两种（窗口按钮、纯文字只属于顶栏）
    assert.ok(m.items.every(i=>i.k==='link'||i.k==='box'));
    // 真实量出来的频道项都在原生收的大小和位置以内：宽不过窗口一半、高不过 channelTallest、整项在顶部 channelBand+channelTallest 以内
    const [band,tallest]=layout.match(/constexpr double channelBand=(\d+),channelTallest=(\d+);/).slice(1).map(Number);
    for(const i of m.items)assert.ok(i.w*2<=m.w&&i.h<=Math.round(tallest*m.dpr)&&i.y+i.h<=Math.round((band+tallest)*m.dpr)+2,JSON.stringify(i));
    // 大图标频道的彩色圆底紧跟在它的链接后面，圆角按百分比换算
    const icon=m.items.findIndex(i=>i.k==='box');assert.equal(m.items[icon-1].t,'动态');assert.deepEqual(m.items[icon],{k:'box',x:141,y:88,w:35,h:35,bg:'rgba(255,106,33,1)',rad:16});
    const anime=m.items.find(i=>i.t==='番剧');assert.deepEqual([anime.x,anime.y,anime.w,anime.h,anime.bg,anime.rad,anime.c],[308,96,85,35,'rgba(41,41,46,1)',6,'rgba(230,230,235,1)']);
    // 再来几次触发也不重复发；页面滚下去时不量，回到顶部才量
    w.dispatchEvent(new w.Event('load'));w.dispatchEvent(new w.Event('resize'));await wait(1000);
    assert.equal(sent(a).length,1);
    w.scrollY=400;w.BiliSpace.acceptConfig({showChannels:false},0,'');await wait(1000);
    assert.equal(sent(a).length,1);
    w.scrollY=0;w.dispatchEvent(new w.Event('scroll'));await until(()=>sent(a).length>1);
    assert.equal(sent(a).length,2,'a settings change is re-recorded once back at the top');
  }finally{a.close();}
});

test('recorder is off outside the Windows composition host, on other pages and with a wallpaper',async()=>{
  // 每种情况都用同一个有真实频道链接、量得出来的首页：对照组在同样的等待里一定会发一条，所以其它情况发不出来只能是开关挡住的，
  // 而不是页面上没有频道、还在等频道出现（没有频道链接时前 6 秒只会重试，什么开关都不用就不发）。
  const html=`<!doctype html><html><head></head><body><div id="i_cecream"><div class="bili-header"><div class="bili-header__channel"><div class="channel-items__left">
    <a class="channel-link" href="//www.bilibili.com/anime/">番剧</a><a class="channel-link" href="//www.bilibili.com/c/game/">游戏</a></div></div></div></div></body></html>`;
  const cases=[['control',{runtime},1],['no composition host',{runtime:{chromeHost:false,platform:'windows'}},0],['macOS',{runtime:{chromeHost:true,platform:'macos'}},0],
    ['Windows 7',{runtime:{...runtime,legacyWin7:true}},0],['video page',{runtime,url:'https://www.bilibili.com/video/BV1xx411c7mD'},0],
    // 首页用了壁纸（图片，原生画不出来）时也不记
    ['wallpaper',{runtime,wallpaper:true},0]];
  for(const [name,{wallpaper,...options},expected] of cases){
    const a=app({html,config:{...config,homeBanner:false},...options});if(wallpaper)a.w.document.documentElement.dataset.bsWallpaper='true';
    try{
      const w=a.w,link=t=>el=>el.matches?.('a')&&el.textContent.trim()===t;
      stage(w,{rects:[[el=>el===w.document.documentElement,[0,0,1024,2000]],[link('番剧'),[280,87,77,32]],[link('游戏'),[367,87,77,32]]],
        styles:[[(el,p)=>el===w.document.body&&!p,{backgroundColor:'rgb(22, 22, 24)'}],[(el,p)=>el.matches?.('.channel-link')&&!p,{backgroundColor:'rgb(41, 41, 46)',borderTopLeftRadius:'6px',color:'rgb(230, 230, 235)'}]]});
      // 等文档加载完、所有定时的测量都跑过以后再看
      await until(()=>w.document.readyState==='complete');await wait(1200);
      assert.equal(sent(a).length,expected,name);
      if(expected)assert.deepEqual(sent(a)[0].items.map(i=>i.t),['番剧','游戏']);
    }finally{a.close();}
  }
});

test('native side validates the recording before it is stored or drawn',()=>{
  // 地址、颜色的正则（std::regex 默认就是 ECMAScript 语法）在这里直接跑一遍；整套校验另有 tests/home-layout-native.cpp
  const site=new RegExp('^(?:'+layout.match(/static const std::regex site\(R"\((.*?)\)"\);/)[1]+')$');
  const color=new RegExp('^(?:'+layout.match(/static const std::regex functional\(R"\((.*?)\)"\);/)[1]+')$');
  for(const ok of ['https://www.bilibili.com/','https://www.bilibili.com/c/douga/','https://t.bilibili.com/','https://www.bilibili.com/history'])assert.match(ok,site);
  for(const bad of ['https://evil.example/','https://www.bilibili.com.evil.example/','http://www.bilibili.com/','javascript:alert(1)','https://www.bilibili.com/?a=1','https://www.bilibili.com/x#y','https://live.bilibili.com/','https://user@www.bilibili.com/','https://www.bilibili.com:8443/'])assert.doesNotMatch(bad,site);
  assert.match(layout,/s!="https:\/\/www\.bilibili\.com\/#swipe"&&\(!std::regex_match\(s,site\)\|\|s\.find\("\/\/",8\)!=std::string::npos\|\|s\.find\("\.\."\)!=std::string::npos\)/);
  assert.match(layout,/out=wide\(s\);return !out\.empty\(\)&&trusted\(out\);/);
  for(const ok of ['rgb(1,2,3)','rgba(1, 2, 3, 0.5)','rgba(255,255,255,1)'])assert.match(ok,color);
  for(const bad of ['color(srgb 1 1 1)','rgba(1,2,3,2)','rgb(1,2,3);x','url(x)'])assert.doesNotMatch(bad,color);
  // 文字长度和字符、条数、坐标出窗、字号
  assert.match(layout,/out\.empty\(\)\|\|out\.size\(\)>16/);assert.match(layout,/c<0x20\|\|\(c>=0x7f&&c<=0x9f\)/);assert.match(layout,/c>=0x202a&&c<=0x202e/);
  assert.match(layout,/constexpr size_t maxItems=48;/);assert.match(layout,/list->size\(\)>maxItems/);
  assert.match(layout,/x\+w>p\.w\+2\|\|y\+h>p\.h\+2/);assert.match(layout,/number\(j,"fs",8,40,v\)/);
  // 每一项按它属于哪条记录查类别：频道只收链接和彩色底（measureHomeChannels 只发这两种），窗口按钮、纯文字只属于顶栏。
  // 不然首页上的脚本伪造一条盖满窗口的「关闭」频道项，下次启动时 prepare 会把它变成整窗的关闭点击区域。
  const itemCheck=layout.slice(layout.indexOf('bool item('),layout.indexOf('int x=0,y=0,w=0,h=0;'));
  assert.match(itemCheck,/^bool item\(const json& j,const Part& p,bool header,Item& it\)\{/);
  assert.match(itemCheck,/it\.kind=Kind\(at-std::begin\(kindNames\)\);[\s\S]*if\(!header&&it\.kind!=Kind::link&&it\.kind!=Kind::box\)return false;/);
  assert.match(layout,/Item it;if\(!item\(entry,p,header,it\)\)return false;/);
  // 频道项的大小和位置有上限：宽不过窗口一半、高不过 160 CSS 像素、整项在首页顶部 300+160 以内（300 和 measureHomeChannels 量的范围同一个数）。
  // 不然伪造一条盖满窗口的频道链接，下次启动时网页出来之前点窗口里哪里（包括顶栏空白处）都会打开它。
  assert.match(layout,/constexpr double channelBand=300,channelTallest=160;/);assert.match(enhance,/r\.top>=300\)continue;/);
  const geometry=layout.slice(layout.indexOf('int x=0,y=0,w=0,h=0;'),layout.indexOf('it.r={x,y,x+w,y+h};'));
  assert.match(geometry,/if\(!header&&\(w\*2>p\.w\|\|h>std::lround\(channelTallest\*p\.dpr\)\|\|y\+h>std::lround\(\(channelBand\+channelTallest\)\*p\.dpr\)\+2\)\)return false;/);
  // 频道记录还要整条在顶栏那一条下面（框和字都算）：收记录时和同样窗口下的顶栏比，启动时读回来再比一次，对不上就不重放
  assert.match(layout,/long stripBottom\(const Part& header\)\{long bottom=0;for\(const auto& it:header\.items\)bottom=std::max<long>\(bottom,it\.r\.bottom\);return bottom;\}/);
  const below=layout.slice(layout.indexOf('bool belowHeader('),layout.indexOf('bool context('));
  assert.match(below,/const long strip=stripBottom\(header\)-2;/);
  assert.match(below,/if\(it\.r\.top<strip\)return false;\s*if\(!it\.text\.empty\(\)&&it\.ty-std::lround\(it\.size\*channels\.dpr\)<strip\)return false;/);
  const accept=startup.slice(startup.indexOf('void accept('),startup.indexOf('// ---- 绘制 ----'));
  assert.match(accept,/p\.ctx=c;load\(\);\s*\/\/[^\n]*\n\s*if\(!header&&stored\[0\]\.valid&&fits\(stored\[0\]\.ctx,c\)&&!belowHeader\(stored\[0\],p\)\)\{rejected\(\);return;\}\s*arrived\(header,p\);/);
  const begin=startup.slice(startup.indexOf('void begin('),startup.indexOf('void hold('));
  assert.match(begin,/load\(\);if\(!stored\[0\]\.valid\|\|!stored\[1\]\.valid\)return;\s*\/\/[^\n]*\n\s*if\(!belowHeader\(stored\[0\],stored\[1\]\)\)\{log\("[^"]*"\);return;\}/);
  assert.ok(begin.indexOf('belowHeader(')<begin.indexOf('shown[0]=stored[0]'));
  // 点击区域、拖动窗口和页面层的裁剪用的是同一个顶栏下沿；频道的点击区域连贴边的 2 像素也不伸进去
  const prepare=startup.slice(startup.indexOf('void prepare('),startup.indexOf('void begin('));
  assert.match(prepare,/headerBottom=int\(stripBottom\(shown\[0\]\)\);/);
  assert.match(prepare,/RECT r=it\.r;if\(p==1\)r\.top=std::max<LONG>\(r\.top,headerBottom\);/);
  assert.doesNotMatch(prepare,/hits\.push_back\(\{it\.r,/);
  // 设置名单和字体名单两边一致
  const nativePrefs=[...layout.match(/layoutPrefs\[\]\{([^}]*)\}/)[1].matchAll(/"([A-Za-z]+)"/g)].map(m=>m[1]),jsPrefs=JSON.parse(enhance.match(/const HOME_LAYOUT_PREFS=(\[[^\]]*\])/)[1].replace(/'/g,'"'));
  assert.deepEqual([...nativePrefs].sort(),[...jsPrefs].sort());
  for(const key of ['showChannels','homeBanner','categorySelection','theme','language','zoom','wallpaper','headerHome'])assert.ok(jsPrefs.includes(key),key);
  const nativeFonts=[...layout.match(/fontKeys\[\]\{([^}]*)\}/)[1].matchAll(/"([^"]+)"/g)].map(m=>m[1]);
  assert.deepEqual(nativeFonts,JSON.parse(enhance.match(/const HOME_LAYOUT_FONTS=(\[[^\]]*\])/)[1].replace(/'/g,'"')));
  // 消息在 receive 的 try 里交给 accept；顶栏的只收顶栏层、频道的只收正显示的首页
  assert.match(main,/type=="home-layout"\)\{homeStart::accept\(m,uri\);/);
  assert.match(startup,/if\(header\)\{if\(!chromeHost::view\|\|webview!=chromeHost::view\|\|uri\.rfind\(chromeHost::address,0\)!=0\)return;\}/);
  assert.match(startup,/else if\(!homeTab\|\|webview!=homeTab->view\|\|!viewScopeActive\|\|!homePage\(uri\)\)return;/);
  // 存在数据目录自己的文件里，不进 settings.json（不触发保存设置、不重建页面脚本）
  assert.match(startup,/dataPath\/L"home-start\.json"/);assert.doesNotMatch(startup,/flushConfig|refreshInjection|config\[/);
  // 读回来走同一套校验，文件太大不读
  assert.match(startup,/size>256\*1024/);assert.match(startup,/part\(\*at,i==0,p\)&&at->contains\("ctx"\)&&context\(at->at\("ctx"\),p\.ctx\)/);
});

test('a new recording is written to disk once it settles, not on every message',()=>{
  // 首页上的脚本也能发 home-layout：不同的记录先放在内存里，2 秒内没有新的才写一次（新记录重新计时），界面线程上不会每条都替换一次文件
  const accept=startup.slice(startup.indexOf('void accept('),startup.indexOf('// ---- 绘制 ----'));
  assert.match(accept,/if\(slot\.valid&&serialize\(slot\)\.dump\(\)==serialize\(p\)\.dump\(\)\)return;\s*slot=std::move\(p\);saveSoon\(\);\s*\}\s*$/);
  assert.doesNotMatch(accept,/persist\(/);
  assert.match(startup,/void saveSoon\(\)\{unsaved=true;if\(!SetTimer\(windowHandle,saveTimer,2000,nullptr\)\)saveNow\(\);\}/);
  assert.match(startup,/void saveNow\(\)\{KillTimer\(windowHandle,saveTimer\);if\(!unsaved\)return;unsaved=false;persist\(\);\}/);
  // 计时器在本地导航结束以后也要照常响（平时就在记录），所以不归 homeStart::timer 管，也不在 finish 里停掉；它的编号别处没用
  assert.match(startup,/constexpr UINT_PTR [^;]*\bsaveTimer=7784;/);
  const ids=fs.readdirSync('src').filter(f=>/\.(?:cpp|hpp)$/.test(f)).flatMap(f=>[...fs.readFileSync('src/'+f,'utf8').matchAll(/\b7784\b/g)]);
  assert.equal(ids.length,1);
  assert.doesNotMatch(startup.slice(startup.indexOf('void finish('),startup.indexOf('void dismiss(')),/saveTimer/);
  assert.match(main,/case WM_TIMER:[^\n]*if\(wp==homeStart::saveTimer\)\{homeStart::saveNow\(\);return 0;\}/);
  // 退出、关机时还没写的马上写
  assert.match(main,/case WM_QUERYENDSESSION:savePendingConfig\(\);homeStart::saveNow\(\);/);
  assert.match(main,/case WM_DESTROY:[^\n]*\n[^\n]*savePendingConfig\(\);homeStart::saveNow\(\);/);
});

test('replay only when the window matches the recording, otherwise the old start page path',()=>{
  const start=main.indexOf('homeStart::begin(resumeUrl.empty())');
  assert.ok(start>0&&start<main.indexOf('ShowWindow(windowHandle,restoreWindow()'));
  assert.match(startup,/!ordinary\|\|testing\|\|lifecyclePreview\|\|firstRun\|\|updateRequired\|\|!config\.value\("onboardingSeen",false\)/);
  // 主题、语言、设置在显示窗口前比；客户区大小、DPI、文字缩放、页面缩放在第一次绘制时比，对不上就撤掉、照常绘制
  assert.match(startup,/p\.ctx\.theme!=theme\|\|p\.ctx\.lang!=lang\|\|p\.ctx\.sig!=sig/);
  assert.match(startup,/!currentContext\(c,false\)\|\|!fits\(shown\[0\]\.ctx,c\)\|\|!fits\(shown\[1\]\.ctx,c\)/);
  assert.match(layout,/within\(a\.w,b\.w,2\)&&within\(a\.h,b\.h,2\)&&a\.dpi==b\.dpi&&a\.text==b\.text&&within\(a\.zoom,b\.zoom,1\)&&a\.theme==b\.theme&&a\.lang==b\.lang&&a\.sig==b\.sig/);
  // 启动时比的缩放和 applyZoom 用同一个算法
  assert.match(main,/double baseZoom\(\)\{/);assert.match(main,/void applyZoom\(\)\{\s*if\(!controller\)return;\s*double z=baseZoom\(\);/);
  assert.match(startup,/std::clamp\(recording\?zoomApplied:baseZoom\(\),\.25,5\.0\)/);
  // 不画的时候启动页那条路完全不变
  assert.match(main,/if\(homeStart::showing\|\|!homeStart::queued\.empty\(\)\)\{[\s\S]{0,400}?webview->Navigate\(target\.c_str\(\)\);\s*\}else if\(testing&&!lifecyclePreview\)webview->Navigate\(target\.c_str\(\)\);else\{startupTarget=target;auto splash=read\(root\/L"assets\/startup\.html"\)/);
  assert.match(main,/SetTimer\(windowHandle,73,2500,nullptr\);/);
  // 没有写死的频道或像素布局
  for(const fixed of ['番剧','anime/','c/douga','px(96)','96+46','groups[]','L"首页"','L"动态"','L"历史"','w*.16'])assert.ok(!startup.includes(fixed)&&!layout.includes(fixed),fixed);
  assert.doesNotMatch(startup,/RECT box\{[^}]*\d{2,}/);
});

test('hand-over waits for the web layers to show the same thing and never leaves a blank frame',()=>{
  // 两层网页一建好就由 DirectComposition 隐藏（不透明度 0），网页本身照常加载
  assert.match(main,/comp::createController\(env,h\);h->Release\(\);homeStart::hold\(\);return S_OK;/);
  // 不画本地导航时，顶栏层照旧等首页视图建好以后再建（和以前一样）；画本地导航时等首页的脚本注册完再建，两个视图一起建首页视图要多等约 0.1 秒
  assert.match(main,/const bool headerFirst=homeStart::showing;/);assert.match(main,/wireView\(controller,webview,env(?:,[a-z]+)?\);if\(!headerFirst\)chromeHost::create\(env\);/);
  assert.match(main,/\[resumeUrl,env,headerFirst\]\(HRESULT hr,LPCWSTR id\)\{[^\n]*injectionId=id;\r?\n(?:[^\n]*\r?\n){2}\s*if\(headerFirst\)chromeHost::create\(env\);/);
  assert.doesNotMatch(main,/homeStart::hold\(\);if\(headerFirst\)chromeHost::create/);
  // 全屏过渡用的 Direct3D 设备设置一读完就在工作线程上建，合成层初始化到时只等剩下的部分，不再卡在环境就绪和首页视图之间
  assert.match(main,/log\("startup: settings loaded"\);\r?\n\s*comp::prepareRenderingDevice\(\);/);
  assert.match(composition,/void prepareRenderingDevice\(\)\{\r?\n\s*if\(renderingThread\|\|d3d\|\|ready\|\|failed\|\|!hostingWanted\(\)\|\|!renderingWanted\(\)\)return;\r?\n\s*renderingThread=CreateThread\(nullptr,0,createRenderingDevice,nullptr,0,nullptr\);/);
  assert.match(composition,/IUnknown\* renderingDevice\(\)\{\r?\n\s*if\(renderingThread\)awaitRenderingDevice\(\);else if\(!d3d&&renderingWanted\(\)\)createRenderingDevice\(nullptr\);/);
  // 全屏动画实验选项关着（默认）时根本不建这块设备：过渡图片那条路没有设备本来就退回普通切换
  assert.match(composition,/bool renderingWanted\(\)\{return config\.value\("experimentalFullscreenMotion",false\);\}/);assert.match(main,/bool animate=windowAnimations\(\)&&fullMotion\(\)&&takeScreenShot\(shot,pageMonitor\)&&comp::stagePage\(/);
  assert.match(composition,/void shutdown\(\)\{awaitRenderingDevice\(\);/);
  assert.match(startup,/if\(!comp::ready\|\|!comp::hideContent\(\)\)\{dismiss\("windowed web view"\);return;\}/);
  assert.match(composition,/bool hideChrome\(\)\{[^\n]*return true;\}/);
  assert.match(composition,/void clipContentTop\(float top\)/);assert.match(composition,/SetClip\(static_cast<IDCompositionClip\*>\(nullptr\)\)/);
  // 量出来一样才交接；不一样等 600ms；首页文档好了 1.5s 没有记录、加载失败、4.5s 总超时也交
  assert.match(startup,/if\(sameLayout\(shown\[header\?0:1\],p\)\)\{if\(header\)revealHeader\("same layout"\);else revealContent\("same layout"\);return;\}/);
  assert.match(startup,/SetTimer\(windowHandle,header\?headerWait:contentWait,600,nullptr\)/);
  assert.match(startup,/SetTimer\(windowHandle,pageFallback,1500,nullptr\)/);assert.match(startup,/SetTimer\(windowHandle,timeout,4500,nullptr\)/);
  assert.match(startup,/status!=COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED\)revealAll\("page failed"\)/);
  assert.match(main,/\[\]\(ICoreWebView2\* sender,auto\)\{homeStart::documentReady\(sender\);syncTabMemoryPressure/);
  assert.match(main,/homeStart::navigationDone\(sender,args\)/);
  // 页面层先好时只露出顶栏以下；淡入结束才去掉裁剪和本地顶栏，透明顶栏下不会叠两份
  assert.match(startup,/if\(!headerLive&&headerBottom>0\)\{comp::clipContentTop\(float\(headerBottom\)\);clipped=true;\}/);
  assert.match(startup,/if\(headerLive\)\{comp::settleChrome\(\);if\(clipped\)\{comp::unclipContent\(\);clipped=false;\}if\(!headerFaded\)/);
  // 本地绘制期间不擦背景（双缓冲一次画完），窗口大小或 DPI 一变全部交还
  assert.match(main,/if\(msg==WM_ERASEBKGND\)return 1;/);assert.match(main,/if\(msg==WM_SIZE\|\|msg==WM_DPICHANGED\)homeStart::moved\(msg\);/);
  assert.match(startup,/if\(msg==WM_DPICHANGED\)\{dismiss\("dpi changed"\);return;\}/);
  assert.match(main,/if\(loadRequiredUpdate\(\)\)\{homeStart::dismiss\(\)/);
  // 减少动态效果时直接切换
  assert.match(startup,/SPI_GETCLIENTAREAANIMATION,0,&animate,0\);return animate\?\.15:0;/);
});

test('clicks on the local navigation are queued once and never reach the hidden pages',()=>{
  // 首页还没开始加载：记下，开始加载时直接打开（不经过启动页）；已经在加载：马上换过去。同一地址只打开一次。
  assert.match(startup,/if\(hit\.url==current\)return;\s*current=hit\.url;navigated=current!=homeUrl;\s*if\(requested&&homeTab&&homeTab->view\)homeTab->view->Navigate\(current\.c_str\(\)\);\s*else queued=navigated\?current:std::wstring\{\};/);
  assert.match(main,/homeStart::requested=true;\s*if\(!homeStart::queued\.empty\(\)\)target=homeStart::queued;/);
  // 打开别的页以后不再等记录，那个页的 DOMContentLoaded 就交接
  assert.match(startup,/if\(navigated\|\|!homePage\(uri\)\)\{revealAll\("page opened"\);return;\}/);
  assert.match(startup,/if\(!showing\|\|navigated\|\|\(header\?headerLive:contentLive\)\)return;/);
  // 窗口按钮和顶栏一样：最小化、最大化/还原、关闭；顶栏空白处拖动窗口
  assert.match(startup,/hit\.action==SC_CLOSE\)\{PostMessageW\(windowHandle,WM_CLOSE,0,0\)/);
  assert.match(startup,/IsZoomed\(windowHandle\)\?SC_RESTORE:SC_MAXIMIZE/);
  assert.match(startup,/SendMessageW\(hwnd,WM_NCLBUTTONDOWN,HTCAPTION,0\)/);
  // 本地区域里的鼠标、滚轮、触摸都不交给还看不见的网页；已交接的区域照常转发
  assert.match(main,/if\(homeStart::mouse\(hwnd,msg,wp,lp\)\)return 0;/);
  assert.ok(main.indexOf('homeStart::mouse(hwnd,msg,wp,lp)')<main.indexOf('comp::forwardMouse(hwnd,msg,wp,lp)'));
  assert.match(main,/homeStart::pointer\(hwnd,wp\)\)return DefWindowProcW\(hwnd,msg,wp,lp\);/);
  // 顶栏层还看不见（不透明度 0）时，顶栏那一条和它报告过的区域（左下角悬浮按钮、提示、弹窗）都归本地：页面层先交接以后，
  // 那里的点击不能转给看不见的顶栏（点到看不见的按钮、关掉看不见的公告）
  assert.match(startup,/if\(headerLive&&overHeaderView\(p\)\)return false;\s*if\(!headerLive&&\(p\.y<headerBottom\|\|overHeaderView\(p\)\)\)return true;\s*return !contentLive;/);
  // overHeaderView 和转发点击的 comp::targetAt 判断的是同一件事：顶栏看得见时的弹窗或报告过的区域
  assert.match(startup,/bool overHeaderView\(POINT p\)\{\s*if\(!comp::chromeVisible\)return false;\s*if\(comp::chromeModal\)return true;\s*for\(const auto& r:comp::chromeRects\)if\(PtInRect\(&r,p\)\)return true;/);
  assert.match(composition,/if\(chromeController&&chromeVisible\)\{if\(chromeModal\)return chromeController;for\(auto& r:chromeRects\)if\(PtInRect\(&r,client\)\)return chromeController;\}/);
  // 顶栏层还没显示就弹了窗（远程公告、更新提示）：量出来的顶栏不会再和记录一致，收到 chrome-layout 就马上显示它
  const chrome=fs.readFileSync('src/chrome56.hpp','utf8');
  assert.match(chrome,/if\(type=="chrome-layout"\)\{\s*comp::chromeModal=m\.value\("modal",false\);[^\n]*\n[^\n]*comp::chromeRects\.push_back[^\n]*\n\s*homeStart::headerLayout\(\);[^\n]*\n\s*return;/);
  assert.match(startup,/void headerLayout\(\)\{if\(showing&&!headerLive&&comp::chromeModal\)revealHeader\("modal"\);\}/);
  assert.match(main,/namespace homeStart\{[^}\n]*void headerLayout\(\);\}/);
  assert.ok(main.indexOf('namespace homeStart{')<main.indexOf('#include "chrome56.hpp"'));
});

test('page flags that shape the home layout are set when the document starts, not at DOMContentLoaded',()=>{
  // 首页 feed 的宽度、边距和卡片规则都挂在 data-bs-page=home 等标记上。以前这些标记在 DOMContentLoaded 的 applyPreferences 里才设，
  // 直出的首屏先按 B 站原版排一遍、再整体重排一遍（实测 feed 从 1745 像素缩到 1649），本地导航也要等这次重排后才交接。
  let early=null;
  const a=app({url:'https://www.bilibili.com/',runtime,config:{...config,homeBanner:false,feedMargin:'32',hideAds:true,showChannels:true},before(w){
    Object.defineProperty(w.document,'readyState',{get:()=>'loading',configurable:true});
    const dispatch=w.document.dispatchEvent.bind(w.document);
    w.document.dispatchEvent=e=>{if(e.type==='DOMContentLoaded'&&!early)early={...w.document.documentElement.dataset,margin:w.document.documentElement.style.getPropertyValue('--bs-feed-margin')};return dispatch(e);};
  }});
  try{
    assert.ok(early,'DOMContentLoaded was dispatched');
    assert.equal(early.bsPage,'home');assert.equal(early.bsHomeBanner,'false');assert.equal(early.bsFeedMargin,'32');assert.equal(early.margin,'32px');
    assert.equal(early.bsAds,'true');assert.equal(early.bsChannels,'true');assert.equal(early.bsTheme,'dark');
    // boot 之后的值一样：applyPreferences 走同一个函数
    const now=a.w.document.documentElement.dataset;assert.equal(now.bsPage,'home');assert.equal(now.bsFeedMargin,'32');assert.equal(now.bsHomeBanner,'false');
    assert.match(enhance,/function prepareShell\(\)\{[^\n]*document\.documentElement\.append\(style\);applyPageFlags\(\);mountShell\(\);/);
  }finally{a.close();}
});

test('channel recording waits for the fonts its own text uses, not for every font the page loads',async()=>{
  const html=`<!doctype html><html><head></head><body><div id="i_cecream"><div class="bili-header"><div class="bili-header__channel"><div class="channel-items__left">
    <a class="channel-link" href="//www.bilibili.com/anime/">番剧</a><a class="channel-link" href="//www.bilibili.com/guochuang/">国创</a></div></div></div></body></html>`;
  // 像 B 站首页那样：几十片 HarmonyOS 字体一直在加载，另外声明了一个永远用不到（unloaded）的字体族；用 check() 的话后者永远是 false
  const fonts=()=>{const listeners=[],faces=[{family:'HarmonyOS_Regular',status:'loading',unicodeRange:'U+4E00-9FFF'},{family:'HarmonyOS_Regular',status:'loading',unicodeRange:'U+0-FF'},{family:'"Unused Web Font"',status:'unloaded',unicodeRange:'U+0-10FFFF'}];
    return {status:'loading',faces,listeners,[Symbol.iterator](){return faces[Symbol.iterator]();},check(){throw Error('check() must not be used');},addEventListener(type,fn){if(type==='loadingdone')listeners.push(fn);},ready:new Promise(()=>{})};};
  const setup=(w,family)=>{const link=t=>el=>el.matches?.('a')&&el.textContent.trim()===t;
    stage(w,{rects:[[el=>el===w.document.documentElement,[0,0,1024,2000]],[link('番剧'),[280,87,77,32]],[link('国创'),[367,87,77,32]]],
      styles:[[(el,p)=>el===w.document.body&&!p,{backgroundColor:'rgb(22, 22, 24)'}],[(el,p)=>el.matches?.('.channel-link')&&!p,{backgroundColor:'rgb(41, 41, 46)',color:'rgb(230, 230, 235)',fontFamily:family}]],dpr:1});};
  // 系统字体：整页的 document.fonts 还在加载（B 站的分片字体）也立刻记录，不再等
  let a=app({html,runtime,config,before(w){w.document.fonts=fonts();}});
  try{
    setup(a.w,'"Unused Web Font", "Microsoft YaHei", sans-serif');a.w.dispatchEvent(new a.w.Event('load'));
    await until(()=>sent(a).length>0,3000);
    assert.equal(sent(a)[0].part,'channels');
  }finally{a.close();}
  // 这段文字自己用的网页字体还没到：先不记，字体到了（loadingdone）马上记
  a=app({html,runtime,config,before(w){w.document.fonts=fonts();}});
  try{
    setup(a.w,'HarmonyOS_Regular, "Microsoft YaHei", sans-serif');a.w.dispatchEvent(new a.w.Event('load'));
    await wait(700);assert.equal(sent(a).length,0,'waits for the channel font');
    for(const face of a.w.document.fonts.faces)if(face.status==='loading')face.status='loaded';a.w.document.fonts.status='loaded';for(const fn of a.w.document.fonts.listeners)fn();
    await until(()=>sent(a).length>0,3000);assert.equal(sent(a).length,1);
  }finally{a.close();}
  // 原生侧没有变：仍只在量出来和记录一致时交接
  assert.match(enhance,/function homeLayoutFontReady\(look,text\)\{/);assert.match(enhance,/if\(homeLayoutFontWait\)return \{retry:true\};/);
  assert.doesNotMatch(enhance,/document\.fonts\?\.status==='loading'\|\|homeLayoutBusy/);
  const ready=enhance.match(/function homeLayoutFontReady\(look,text\)\{[\s\S]*?\n\}/)[0];assert.doesNotMatch(ready,/\.check\(/,'check() says false forever for declared-but-unused families');
});

test('GDI resources, private font and GDI+ are released when the local navigation ends',()=>{
  assert.match(startup,/for\(const auto& f:fonts\)DeleteObject\(f\.handle\);/);
  assert.match(startup,/AddFontResourceExW\(privateFontPath\.c_str\(\),FR_PRIVATE,nullptr\)/);assert.match(startup,/RemoveFontResourceExW\(privateFontPath\.c_str\(\),FR_PRIVATE,nullptr\)/);
  assert.match(startup,/Gdiplus::GdiplusShutdown\(gdiplusToken\)/);
  assert.match(startup,/BitBlt\(target,0,0,w,h,dc,0,0,SRCCOPY\);SelectObject\(dc,previous\);DeleteObject\(bitmap\);DeleteDC\(dc\);/);
  // 绘制里的异常不能逃出窗口过程
  assert.match(startup,/\}catch\(\.\.\.\)\{dismiss\("paint failed"\);return false;\}/);
  // 文字按记录的基线和左端写，字号 = CSS 字号 × 记录时的 devicePixelRatio
  assert.match(startup,/SetTextAlign\(dc,TA_LEFT\|TA_BASELINE\|TA_NOUPDATECP\)/);assert.match(startup,/font\(it\.font,int\(std::lround\(it\.size\*dpr\)\),it\.weight\)/);
});

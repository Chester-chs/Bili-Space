// 0.1.87 之后收到的一批反馈：每条对应一个用户看得到的问题。
const test=require('node:test'),assert=require('node:assert/strict'),fs=require('node:fs'),{JSDOM}=require('jsdom');
const {app}=require('./ui-harness.cjs');
const source=fs.readFileSync('assets/enhance.js','utf8').replace(/\r\n/g,'\n');
const delay=ms=>new Promise(resolve=>setTimeout(resolve,ms));
const slice=(from,to)=>{const a=source.indexOf(from),b=source.indexOf(to,a);assert(a>=0&&b>a,from);return source.slice(a,b);};
const video='https://www.bilibili.com/video/BV1xx411c7mD/';

test('nothing is inserted into the video page until the site has taken over its server-rendered markup',async t=>{
  const a=app({url:video,html:'<!doctype html><html><body><div id="app" data-server-rendered="true"><div class="video-container-v1"><div class="left-container"><div class="bpx-player-container"><video></video></div></div></div></div></body></html>'});
  t.after(a.close);const d=a.w.document;
  await delay(250);assert.equal(d.querySelector('#bili-space-video-bar'),null);
  d.querySelector('#app').removeAttribute('data-server-rendered');
  await delay(250);assert.equal(d.querySelector('.left-container').firstElementChild.id,'bili-space-video-bar');
});

function roll(t,{before,after}){
  const cards=ids=>ids.map(id=>`<a href="https://www.bilibili.com/video/${id}/">x</a>`).join('');
  const dom=new JSDOM(`<!doctype html><body>${cards(after)}<div class="feed-roll-btn"><button>换一换</button></div></body>`,{url:'https://www.bilibili.com/?bs-roll=x',runScripts:'outside-only'});
  t.after(()=>dom.window.close());const w=dom.window;let clicks=0;
  w.sessionStorage.setItem('bs-roll-from',before.join());
  w.document.querySelector('button').addEventListener('click',()=>clicks++);
  w.eval("const PAGE_VIEW=true,pageKind=()=>'home',$=s=>document.querySelector(s);"+slice('const homeHead=','// The search box\'s left edge'));
  return delay(650).then(()=>clicks);
}
const ids=(from,n=6)=>Array.from({length:n},(_,i)=>'BV'+String(from+i).padStart(10,'0'));
test('换一换 does not refresh a second time when the reloaded page already has a new batch',async t=>{
  assert.equal(await roll(t,{before:ids(1),after:ids(100)}),0);
});
test('换一换 still presses the site button when the server sent the same batch again',async t=>{
  assert.equal(await roll(t,{before:ids(1),after:ids(1)}),1);
});

test('精选 brings a preloaded player back out of the site mini window',async t=>{
  const a=app();t.after(a.close);const {w}=a;w.scrollTo=()=>{};
  w.fetch=async url=>({json:async()=>String(url).includes('/feed/rcmd')?{data:{item:ids(1,3).map((bvid,id)=>({goto:'av',bvid,id,title:bvid}))}}:{}});
  w.location.hash='swipe';let frame;for(let i=0;i<50&&!frame;i++){await delay(20);frame=w.document.querySelector('#bs-swipe .bs-swipe-slot.current iframe');}
  const doc=frame.contentDocument,asked=[];
  doc.open();doc.write('<!doctype html><head></head><div id="bilibili-player"><div class="bpx-player-container" data-screen="mini"><video></video></div></div>');doc.close();
  frame.contentWindow.player={requestStatue:n=>{asked.push(n);doc.querySelector('.bpx-player-container').dataset.screen='normal';}};
  for(let i=0;i<150&&!asked.length;i++)await delay(20);assert.deepEqual(asked,[0]);
  const css=slice('const SWIPE_FRAME_CSS=`','`;');
  assert.match(css,/\.bpx-player-container\[data-screen=mini\]\{position:relative!important;inset:auto!important/);
  assert.match(css,/\[class\*=bpx-player-mini-\]\{display:none!important\}/);
});

test('subtitles are written as SRT with timings and as plain text',()=>{
  const {subtitleText,subtitleFileName,subtitleTracks}=Function(slice('function subtitleText(','async function saveSubtitle')+'return {subtitleText,subtitleFileName,subtitleTracks};')();
  const lines=[{from:0.04,to:2.5,content:'你好'},{from:1,to:2,content:'  '},{from:3661.9996,to:3665.1,content:'第二句\n换行'}];
  assert.equal(subtitleText(lines,'srt'),'1\r\n00:00:00,040 --> 00:00:02,500\r\n你好\r\n\r\n2\r\n01:01:02,000 --> 01:01:05,100\r\n第二句\r\n换行\r\n');
  assert.equal(subtitleText(lines,'txt'),'你好\r\n第二句 换行\r\n');
  assert.equal(subtitleFileName('a/b:c?',{lan:'ai-zh'},'srt'),'a b c.ai-zh.srt');
  assert.deepEqual(subtitleTracks({subtitle:{subtitles:[{lan:'zh',lan_doc:'中文',subtitle_url:'//aisubtitle.hdslb.com/a'},{lan:'x',subtitle_url:'//evil.example/a'},{lan:'y',subtitle_url:''}]}}),[{lan:'zh',name:'中文',url:'https://aisubtitle.hdslb.com/a'}]);
});

test('web fullscreen keeps the header and starts the video below it; element fullscreen hides the header where no host window does it',async t=>{
  const a=app({url:video,html:'<!doctype html><html><body><div class="bpx-player-container" data-screen="normal"><video></video></div></body></html>',runtime:{platform:'macos'}});
  t.after(a.close);const d=a.w.document,player=d.querySelector('.bpx-player-container'),header=d.querySelector('#bili-space-root');
  for(const [screen,display,full] of [['web','',undefined],['normal','',undefined],['full','none','true'],['normal','','false']]){
    player.dataset.screen=screen;await delay(30);
    assert.equal(header.style.display,display,screen);assert.equal(d.documentElement.dataset.bsFull,full,screen);assert.equal(d.documentElement.dataset.bsWebfull,String(screen==='web'),screen);
  }
  assert(!a.messages.some(m=>m.type==='web-fullscreen'));
  assert.match(source,/:is\(\[data-screen=web\],\[data-screen=webscreen\]\)\{position:fixed!important;inset:var\(--bs-header-height,68px\) 0 0 0!important/);
});

test('the right column tabs and comments take clicks although the site turns the column off',()=>{
  assert.match(source,/#bili-space-comment-tabs,#bs-video-comments-panel\{pointer-events:auto\}/);
  assert.match(source,/html\[data-bs-theme=dark\]\{color-scheme:dark;--brand_blue_thin:rgba\(/);
});

test('wide mode fits the picture between the title row and the window bottom, centred, and lets go of it afterwards',async t=>{
  const a=app({url:video,html:'<!doctype html><html><body><div class="video-container-v1"><div class="left-container"><div id="playerWrap"><div class="bpx-player-container" data-screen="normal"><div class="bpx-player-sending-area"></div><video></video></div></div></div><div class="right-container"><div class="right-container-inner"><div class="up-panel-container"></div><div id="list"></div></div></div></div></body></html>'});
  t.after(a.close);const {w}=a,d=w.document,html=d.documentElement,player=d.querySelector('.bpx-player-container');w.scrollTo=()=>{};
  Object.defineProperty(html,'clientWidth',{value:1920});Object.defineProperty(w,'innerHeight',{value:1000,configurable:true});
  d.querySelector('#playerWrap').getBoundingClientRect=()=>({top:220,bottom:1050,left:0,right:0,width:0,height:0});
  d.querySelector('.left-container').getBoundingClientRect=()=>({left:0,right:1000,top:0,bottom:0});d.querySelector('.right-container').getBoundingClientRect=()=>({left:1024,right:1344,top:0,bottom:0});
  player.dataset.screen='wide';await delay(40);
  assert.equal(html.dataset.bsWide,'true');assert.equal(html.style.getPropertyValue('--bs-wide-w'),Math.round(780*16/9)+'px');
  assert(d.querySelector('#list').hasAttribute('data-bs-wide-after'));
  player.dataset.screen='normal';await delay(40);
  assert.equal(html.dataset.bsWide,undefined);assert.equal(html.style.getPropertyValue('--bs-wide-w'),'');assert.equal(d.querySelector('[data-bs-wide-after]'),null);
});

const load=(from,to,names,extra='')=>Function(extra+slice(from,to)+`return {${names}};`)();
test('跳过恰饭 uses one record per part: the matching cid, highest priority, newest',()=>{
  const {sponsorSegments}=load('function sponsorSegments(','async function sponsorLoad','sponsorSegments');
  const data={videos:{BV1:[{id:1,cid:7,priority:10,s:[[1,5,'赞助商','']]},{id:2,cid:7,priority:30,s:[[10,20,'得物','']]},{id:3,cid:8,priority:90,s:[[0,99,'别的分P','']]}]}};
  assert.deepEqual(sponsorSegments(data,{bv:'BV1',cid:'7'}),[{start:10,end:20,brand:'得物',cat:'sponsor'}]);
  assert.deepEqual(sponsorSegments(data,{bv:'BV2',cid:'7'}),[]);assert.deepEqual(sponsorSegments(null,{bv:'BV1',cid:''}),[]);
  assert.match(source,/hash\.slice\(0,2\)/); // 只发哈希前 4 位，不发 BV 号
});
test('我的评论 reads the viewer\'s own comment out of like and reply notices',()=>{
  const {commentsFromFeeds}=load('function commentsFromFeeds(','async function syncComments','commentsFromFeeds');
  const uri='https://www.bilibili.com/video/BV1xx411c7mD';
  const like=commentsFromFeeds('like',{total:{items:[{item:{type:'reply',item_id:11,title:'我写的',detail_name:'视频',uri,ctime:5}},{item:{type:'video',item_id:12}}]}},'9');
  assert.deepEqual(like,[{id:11,text:'我写的',at:5,title:'视频',url:uri+'#reply11',mid:'9'}]);
  const reply=commentsFromFeeds('reply',{items:[{item:{type:'reply',root_id:1,target_id:2,root_reply_content:'楼主',target_reply_content:'我的回复',uri}},{item:{type:'reply',root_id:3,target_id:0,root_reply_content:'我的评论',target_reply_content:'',uri}},{item:{type:'video',uri}}]},'9');
  assert.deepEqual(reply.map(x=>[x.id,x.text]),[[2,'我的回复'],[3,'我的评论']]);
});
test('Toy works keep their own colours and only make room for the header',t=>{
  const a=app({url:'https://www.bilibili.com/toy/MemeMash/index.html',html:'<!doctype html><html><body><div class="toy-shell-stage"></div></body></html>',config:{theme:'dark'}});t.after(a.close);const html=a.w.document.documentElement;
  assert.equal(html.dataset.bsPage,'toy');assert.equal(html.dataset.bsTheme,'site');assert.equal(html.classList.contains('bili_dark'),false);assert.equal(html.dataset.bsFont,'false');assert.equal(html.style.backgroundColor,'');
});
test('Windows refuses telemetry and unused scripts but never playback history, risk control or the player',()=>{
  const cpp=fs.readFileSync('src/local_shell.hpp','utf8'),rule=cpp.slice(cpp.indexOf('bool unwanted('),cpp.indexOf('bool refuse('));
  assert.match(rule,/data\.bilibili\.com/);assert.match(rule,/value\("hideAds",true\)/);assert.match(rule,/value\("slimPages",true\)/);
  assert.doesNotMatch(rule,/api\.bilibili\.com|fingerprint|player|CaptchaLoader|comment/);
});
test('subtitles are offered on every platform; without the built-in downloader the host saves the text',async t=>{
  const html='<!doctype html><html><body><div class="left-container"><div class="bpx-player-container"><video></video></div></div></body></html>';
  for(const platform of ['macos','linux','android','ios']){
    const a=app({url:video,html,runtime:{platform}});t.after(a.close);const {w}=a,d=w.document;
    w.fetch=async url=>{url=String(url);const json=url.includes('/view?')?{code:0,data:{aid:1,title:'标题',pages:[{cid:2}]}}:url.includes('/nav')?{data:{wbi_img:{img_url:'https://i0.hdslb.com/'+'a'.repeat(32)+'.png',sub_url:'https://i0.hdslb.com/'+'b'.repeat(32)+'.png'}}}:url.includes('/player/wbi/v2')?{code:0,data:{subtitle:{subtitles:[{lan:'zh',lan_doc:'中文',subtitle_url:'//aisubtitle.hdslb.com/a'}]}}}:url.includes('aisubtitle')?{body:[{from:0,to:1,content:'你好'}]}:{code:-1};
      assert(!url.includes('playurl'),'no video address is asked for');return {ok:true,status:200,json:async()=>json};};
    const button=d.querySelector('#bili-space-video-download');assert.equal(button.hidden,false,platform);assert.equal(button.textContent,'字幕');
    button.click();for(let i=0;i<100&&!d.querySelector('#bs-download-quality');i++)await delay(10);
    const menu=d.querySelector('#bs-download-quality');assert(menu,platform);assert(!menu.textContent.includes('清晰度'));
    [...menu.querySelectorAll('.bsq-sub button')].find(b=>b.textContent==='TXT').click();
    let m;for(let i=0;i<100&&!m;i++){await delay(10);m=a.messages.find(x=>x.type==='save-text');}
    assert.equal(m.name,'标题.zh.txt');assert.equal(m.text,'你好\r\n');
    w.BiliSpace.textSaved({id:m.id,ok:true});await delay(20);assert.equal(button.textContent,'已保存');
  }
  for(const file of ['src/macos_main.mm','src/ios_main.m','src/linux_main.py','android/app/src/main/java/top/gvqi/bilispace/MainActivity.java']){const host=fs.readFileSync(file,'utf8');assert.match(host,/save-text/,file);assert.match(host,/textSaved/,file);assert.match(host,/cancelled/,file);}
});
test('task manager grouping is off by default, needs a confirmed trial and never uses a clipping or transparent host',async t=>{
  const group=fs.readFileSync('src/taskgroup.hpp','utf8'),main=fs.readFileSync('src/main.cpp','utf8');
  assert(main.includes('{"taskGroup",false}'));assert.match(group,/GetTickCount64\(\)<trialUntil/);
  // 画面取自这些窗口：容器盖不住整个屏幕、或者整体透明，整窗就是黑的
  assert.match(group,/DwmSetWindowAttribute\(host,cloak/);assert.match(group,/SM_CXVIRTUALSCREEN/);assert.doesNotMatch(group,/SetLayeredWindowAttributes|WS_POPUP,0,0,1,1/);
  const a=app({url:'https://www.bilibili.com/__bili_space_chrome__',html:'<!doctype html><html><body></body></html>',runtime:{chromeHost:true,platform:'windows'},config:{onboardingSeen:true,languageChosen:true}});t.after(a.close);
  const {w}=a,s=w.document.querySelector('#bili-space-root').shadowRoot,trials=()=>a.messages.filter(m=>m.type==='task-group-trial').map(m=>m.on),savedOn=()=>a.messages.some(m=>m.type==='config'&&m.value?.taskGroup===true);
  const flip=()=>{w.BiliSpace.openSettings();s.querySelector('[data-tab=window]').click();s.querySelector('[data-pref=taskGroup]').click();};
  flip();assert(s.querySelector('#task-group-trial'));assert.deepEqual(trials(),[true]);assert.equal(savedOn(),false);
  s.querySelector('#task-group-undo').click();assert.deepEqual(trials(),[true,false]);assert.equal(savedOn(),false);assert.equal(s.querySelector('#task-group-trial'),null);
  flip();s.querySelector('#task-group-keep').click();assert.equal(savedOn(),true);
});
test('the home filter button sits with upload and settings, edits the common rules and keeps their spring',async t=>{
  const js=fs.readFileSync('assets/enhance.js','utf8');
  assert.match(js,/:is\(#settings-trigger,\.upload,#feed-filter\)\{opacity:\.5;transition:opacity [^}]*scale 650ms/);assert.match(js,/page=dynamic\] :is\(\.bg,\.bgc,/);assert.match(js,/--graph_bg_thin_rgb:41,41,46/);
  assert.match(fs.readFileSync('src/main.cpp','utf8'),/type=="feed-roll"\)\{if\(configDirty\)flushConfig\(\)/);
  const a=app({url:'https://www.bilibili.com/',html:'<!doctype html><html><body></body></html>',config:{onboardingSeen:true,languageChosen:true}});t.after(a.close);
  const {w}=a,s=w.document.querySelector('#bili-space-root').shadowRoot,button=s.querySelector('#feed-filter'),panel=s.querySelector('#feed-filter-panel');
  assert.equal(button.hidden,false);assert.equal(panel.hidden,true);button.click();assert.equal(panel.hidden,false);assert.equal(button.getAttribute('aria-expanded'),'true');
  const play=panel.querySelector('[data-feed=feedMinPlay]');play.value='10000';play.dispatchEvent(new w.Event('change',{bubbles:true}));
  assert(a.messages.some(m=>m.type==='config'&&m.value?.feedMinPlay===10000));assert.equal(button.dataset.on,'true');
  panel.querySelector('[data-feed-reset]').click();assert(a.messages.some(m=>m.type==='config'&&m.value?.feedMinPlay===0));assert.equal(button.dataset.on,'false');
});

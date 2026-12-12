const {test}=require('node:test');
const assert=require('node:assert/strict');
const vm=require('node:vm');
const fs=require('node:fs');
const src=fs.readFileSync('assets/btr.user.js','utf8');
function prime(options={}){
  const calls=[],listeners={};
  let timer,watch;
  const root={
    location:new URL('https://www.bilibili.com/video/BV1cjHK6GEJE/'+(options.hash||'')),
    navigator:{connection:{saveData:options.saveData}},
    addEventListener:(name,fn)=>listeners[name]=fn,removeEventListener:name=>delete listeners[name]
  };
  const document={hidden:!!options.hidden};
  const signalHost={RUNTIME:{platform:options.platform||'windows'},GM_INITIAL:{sync:JSON.stringify(options.config||{enabled:true})},
    document,root,URL,AbortController,setTimeout(fn){timer=fn},clearTimeout(){timer=null},
    MutationObserver:class{constructor(fn){watch=fn}observe(){}disconnect(){watch=null}},
    nativeFetch(url,init){calls.push({url,init});return Promise.resolve({status:200})}};
  const parts=src.slice(src.indexOf('/* src/range-core.js */'),src.indexOf('/* src/cdn-resolver.js */'));
  vm.runInNewContext(parts,signalHost);
  signalHost.core=signalHost.__BILI_RANGE_CORE__;
  assert.ok(signalHost.core);
  vm.runInNewContext(src.slice(src.indexOf('function primePlayerIndex()'),src.indexOf('  primePlayerIndex();')+'  primePlayerIndex();'.length),signalHost);
  const track=(file,id=80,range='1000-2000')=>({id,segmentBase:{indexRange:range},baseUrl:file.startsWith('https:')?file:'https://cdn.bilivideo.com/'+file+'.m4s'});
  root.__playinfo__={data:{quality:80,dash:{video:[track('wrong',64),track('big',80,'0-70000'),track('ok')],audio:[track('audio',30280)]}}};
  if(options.replace)options.replace(root,track);
  watch?.();
  return {calls,release:listeners.pagehide,timer};
}
test('the selected rendition can warm its index without credentials or another quality',()=>{
  const {calls,release}=prime();
  assert.deepEqual(calls.map(c=>c.url),['https://cdn.bilivideo.com/ok.m4s','https://cdn.bilivideo.com/audio.m4s']);
  for(const {init} of calls){
    assert.equal(init.headers.Range,'bytes=0-2000');
    assert.equal(init.credentials,'omit');assert.equal(init.redirect,'error');
  }
  release();
  assert.ok(calls.every(c=>c.init.signal.aborted));
});
test('save data, prewarm, explicit CDN, disabled acceleration and other platforms skip hints',()=>{
  for(const opts of [{saveData:true},{hash:'#bs-prewarm'},{hidden:true},{config:{enabled:false}},
    {config:{mode:'custom'}},{config:{takeover:'full',takeoverChosen:true}},{platform:'macos'}]){
    assert.equal(prime(opts).calls.length,0,JSON.stringify(opts));
  }
});
test('unrelated hosts, credentials and non-standard ports are not eligible',()=>{
  for(const url of ['https://cdn.bilivideo.com.invalid/x.m4s','https://user@cdn.bilivideo.com/x.m4s','https://cdn.bilivideo.com:8443/x.m4s']){
    assert.equal(prime({replace(root,track){root.__playinfo__.data.dash={video:[track(url)]}}}).calls.length,0);
  }
});

const {app}=require('./ui-harness.cjs');
// The sound balance opens the audio device only after the first frame; a chosen volume boost applies at once.
function audioPage(t,config){
  const a=app({url:'https://www.bilibili.com/video/BV1cjHK6GEJE/',config,runtime:{platform:'windows',chromeHost:true},
    html:'<div id="bilibili-player"><div class="bpx-player-video-wrap"><video></video></div></div>'});
  t.after(a.close);
  let created=0,frame=null;
  class Audio{constructor(){created++;this.state='running';this.destination={};this.currentTime=0;}
    createMediaElementSource(){return{connect(){}};}createGain(){return{gain:{value:1,setTargetAtTime(){},cancelScheduledValues(){}},connect(){}};}
    createAnalyser(){return{fftSize:0,connect(){},getFloatTimeDomainData(){}};}createDynamicsCompressor(){const p=()=>({value:0});return{threshold:p(),knee:p(),ratio:p(),attack:p(),release:p(),connect(){}};}
    resume(){return Promise.resolve();}}
  a.w.AudioContext=Audio;a.w.requestIdleCallback=fn=>{fn();return 1;};
  const v=a.w.document.querySelector('video');
  Object.defineProperty(v,'currentSrc',{value:'blob:https://www.bilibili.com/x'});
  Object.defineProperty(v,'readyState',{configurable:true,value:1});
  v.requestVideoFrameCallback=fn=>{frame=fn;return 1;};
  return {a,v,created:()=>created,present:()=>{Object.defineProperty(v,'readyState',{value:4});frame?.(0,{});}};
}
test('sound balance waits for the first frame before opening the audio device',async t=>{
  const {a,created,present}=audioPage(t,{soundBalance:true,volumeBoost:100});
  a.w.BiliSpace?.setPlayerVolume;await new Promise(r=>setTimeout(r,260));
  assert.equal(created(),0,'no AudioContext before the first frame');
  present();
  assert.equal(created(),1,'the graph is built once a frame is on screen and the page is idle');
});
test('a chosen volume boost still applies from the first moment',async t=>{
  const {created}=audioPage(t,{soundBalance:true,volumeBoost:150});
  await new Promise(r=>setTimeout(r,260));
  assert.equal(created(),1);
});
test('content views do not measure their hidden header copy',()=>{
  const src=fs.readFileSync('assets/enhance.js','utf8');
  assert.match(src,/function layoutHeaderLeading\(\)\{if\(!shadow\|\|CONTENT_VIEW\)return;/);
  assert.match(src,/if\(CONTENT_VIEW\)\{top\.hidden=!show;left\.dataset\.video=String\(show\);return;\}/);
});
test('a video that starts before DOMContentLoaded reveals its tab at once',()=>{
  const main=fs.readFileSync('src/main.cpp','utf8');
  // The listener is part of the document-start snippet, not of enhance.js boot (which waits for DOMContentLoaded).
  const snippet=main.slice(main.indexOf('window.__bsPaintReady=()=>'),main.indexOf('if(RUNTIME.testing){window.__bsSurfaceSamples'));
  assert.match(snippet,/document\.addEventListener\('playing',e=>\{if\(e\.target instanceof HTMLMediaElement&&!window\.__bsEarlyPlay\)\{window\.__bsEarlyPlay=true;window\.__bsPaintReady\(\);\}\},true\)/);
  assert.match(snippet,/RUNTIME\.chromeHost&&location\.pathname!=='\/__bili_space_chrome__'/);
});
test('video and spare views skip the document cache interception that only the home view uses',()=>{
  const main=fs.readFileSync('src/main.cpp','utf8'),tabs=fs.readFileSync('src/tabs55.hpp','utf8');
  assert.match(main,/void wireView\(ICoreWebView2Controller\* c,ICoreWebView2\* view,ICoreWebView2Environment\* env,bool pageCache\)/);
  assert.match(main,/if\(pageCache\)for\(const auto\* pattern:\{L"https:\/\/www\.bilibili\.com\/\*"/);
  assert.match(main,/if\(pageCache\)\{auto cacheResponse=/);
  assert.match(main,/wireView\(controller,webview,env,true\)/);
  assert.equal((tabs.match(/wireView\(c,t->view,env,false\)/g)||[]).length,2);
  // Bundled static files are still served to every view.
  assert.match(main,/AddWebResourceRequestedFilter\(L"https:\/\/s1\.hdslb\.com\/\*",COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL\)/);
});
test('description links and the video bar wait for the page app, and the bar keeps its room meanwhile',()=>{
  const js=fs.readFileSync('assets/enhance.js','utf8');
  const linkify=js.slice(js.indexOf('function linkifyDescriptions(){'),js.indexOf('function linkifyDescriptions(){')+400);
  assert.match(linkify,/if\(roots\.some\(root=>pageAppPending\(root\)\)\)return;/);
  assert.match(js,/pageAppTimer=setTimeout\(\(\)=>\{mountVideoHome\(\);linkifyDescriptions\(\);syncVideoCommentsTabs\(\);\},80\)/);
  assert.match(js,/if\(pageAppPending\(host\)\)\{if\(host\.matches\('\.left-container'\)\)document\.documentElement\.dataset\.bsVideoBarWait='true';return;\}/);
  assert.match(js,/html\[data-bs-video-bar-wait=true\] \.left-container::before\{content:'';display:block;flex:none;height:30px/);
  assert.doesNotMatch(js,/siteMarkupSettled/);
});
test('narrow resource filters still cover every host the slim-page blocker refuses',()=>{
  const main=fs.readFileSync('src/main.cpp','utf8'),shell=fs.readFileSync('src/local_shell.hpp','utf8');
  const body=shell.slice(shell.indexOf('bool unwanted('),shell.indexOf('bool refuse('));
  const hosts=[...body.matchAll(/host=="([a-z0-9.-]+)"|host!="([a-z0-9.-]+)"/g)].map(m=>m[1]||m[2]);
  assert.deepEqual([...new Set(hosts)].sort(),['cm.bilibili.com','data.bilibili.com','s1.hdslb.com']);
  for(const host of hosts)assert.ok(main.includes('L"https://'+host+'/*"'),host+' has a resource filter');
  assert.doesNotMatch(main,/AddWebResourceRequestedFilter\(L"\*"/);
});
test('a routed video click survives its page losing focus, and background views never autoplay unseen',()=>{
  const main=fs.readFileSync('src/main.cpp','utf8'),tabs=fs.readFileSync('src/tabs55.hpp','utf8');
  assert.match(main,/const bool routed=!videoTabKey\(uri\)\.empty\(\)&&routeTabNavigation\(webview,uri\);\s*if\(!routed&&viewScopeActive\)webview->Navigate\(uri\.c_str\(\)\);/);
  assert.match(tabs,/put_IsVisible\(FALSE\);[\s\S]{0,400}window\.BiliSpace\?\.tabHidden\?window\.BiliSpace\.tabHidden\(\):document\.querySelectorAll\('video,audio'\)/);
  assert.match(tabs,/t==activeTab\|\|t->opener!=activeTab\|\|/);
});
test('bundled bilibili scripts keep the V8 code cache and content views hide their header copy from the start',()=>{
  const main=fs.readFileSync('src/main.cpp','utf8'),js=fs.readFileSync('assets/enhance.js','utf8');
  assert.match(main,/browserArgs\+=L" --js-flags=--optimize-for-size";\s*\/\/[^\n]*\n\s*\/\/[^\n]*\n\s*browserArgs\+=L" --enable-features=msWebView2CodeCache";/);
  const mount=js.slice(js.indexOf('function mountShell(){'),js.indexOf('function mountShell(){')+600);
  assert.match(mount,/root\.dataset\.mode=CHROME_VIEW\?'chrome':CHROME_HOST\?'content':'page';/);
  assert.ok(mount.indexOf('root.dataset.mode=')<mount.indexOf('shadow.innerHTML'),'the mode is set before the header is built');
  assert.match(js,/:host\(\[data-mode=content\]\) :is\(#chrome,/);
});
test('spare and new video views load at the zoom of the visible page',()=>{
  const main=fs.readFileSync('src/main.cpp','utf8'),tabs=fs.readFileSync('src/tabs55.hpp','utf8');
  assert.match(tabs,/void matchZoom\(ICoreWebView2Controller\* c\)\{if\(c&&zoomApplied>0\)c->put_ZoomFactor\(zoomApplied\);\}/);
  // spare creation, prepared spare and a new view are sized and zoomed before their first navigation
  // spare creation, prepared spare, a new view, and the spare before a hover prewarm
  assert.equal((tabs.match(/put_Bounds\(rc\);matchZoom\(/g)||[]).length,4);
  assert.match(main,/if\(!zoomDeferred&&spareTab&&spareTab->controller&&spareTab->controller!=controller\)matchZoom\(spareTab->controller\);/);
  // the animated zoom step and the page's own zoom change update the spare as well
  assert.match(main,/zoomAnimating=false;if\(spareTab&&spareTab->controller&&spareTab->controller!=zoomCtl\)matchZoom\(spareTab->controller\);/);
  assert.match(main,/zoomApplied=now;if\(!full\)chromeZoom\(now\);if\(spareTab&&spareTab->controller&&spareTab->controller!=controller\)matchZoom\(spareTab->controller\);/);
});
test('a background video hidden before boot resumes when shown, its opener drops the cover, and prewarm uses the current size and zoom',()=>{
  const tabs=fs.readFileSync('src/tabs55.hpp','utf8'),js=fs.readFileSync('assets/enhance.js','utf8');
  assert.match(tabs,/if\(!m\.paused&&!m\.ended\)\{m\.pause\(\);\(window\.__bsEarlyPaused=window\.__bsEarlyPaused\|\|\[\]\)\.push\(m\)\}/);
  assert.match(tabs,/if\(t->opener&&t->opener!=t\)cancelNavigationFeedback\(t->opener->view\);/);
  assert.match(js,/const media=\[\.\.\.resumeMedia,\.\.\.\(window\.__bsEarlyPaused\|\|\[\]\)\]\.filter\(m=>m\.isConnected\);resumeMedia=\[\];window\.__bsEarlyPaused=\[\];/);
  const prewarm=tabs.slice(tabs.indexOf('void prewarmVideo('),tabs.indexOf('void prewarmVideo(')+900);
  assert.match(prewarm,/spareTab->controller->put_Bounds\(rc\);matchZoom\(spareTab->controller\);/);
  assert.ok(prewarm.indexOf('matchZoom(')<prewarm.indexOf('Navigate('),'sized and zoomed before it navigates');
});

const test=require('node:test'),assert=require('node:assert/strict');const {app}=require('./ui-harness.cjs');
const feed='<body><div class="bili-feed4-layout"><div class="feed2"><div class="feed-card"><div class="bili-video-card"><a href="https://www.bilibili.com/video/BV1cjHK6GEJE"><div class="bili-video-card__image"></div></a></div></div><div class="feed-card"><div class="bili-video-card"><a href="https://www.bilibili.com/video/BV1xx411c7mD"><div class="bili-video-card__image"></div></a></div></div></div></div></body>';
const states=a=>[...a.w.document.querySelectorAll('.bs-pw-badge')].map(b=>b.dataset.state);
test('home preload marks every cover: dot when not cached, spinner while caching, green check once ready',()=>{const a=app({html:feed,config:{homePreload:true}});try{a.w.BiliSpace.prewarmState('BV1zz411c7mD','none');assert.deepEqual(states(a),['idle','idle']);a.w.BiliSpace.prewarmState('BV1cjHK6GEJE','loading');assert.deepEqual(states(a),['loading','idle']);a.w.BiliSpace.prewarmState('BV1cjHK6GEJE','ready');assert.deepEqual(states(a),['ready','idle']);assert.ok(a.w.document.querySelector('.bs-pw-badge[data-state=ready] svg'));a.w.BiliSpace.prewarmState('BV1cjHK6GEJE','none');assert.deepEqual(states(a),['idle','idle']);}finally{a.close();}});
test('no preload badges when home preload is off',()=>{const a=app({html:feed});try{a.w.BiliSpace.prewarmState('BV1cjHK6GEJE','ready');assert.deepEqual(states(a),[]);}finally{a.close();}});

function hoverFeed(t){
  const a=app({html:feed,config:{homePreload:true},runtime:{platform:'windows',chromeHost:true}});
  t.after(a.close);
  const {w,messages}=a, links=[...w.document.querySelectorAll('.bili-video-card a')];
  const requests=()=>messages.filter(m=>m.type==='prewarm-video').map(m=>m.url);
  // Advance the hover delay without advancing the page's background timers.
  const pending=new Map(), schedule=w.setTimeout.bind(w), cancel=w.clearTimeout.bind(w);
  let next=0;
  w.setTimeout=(fn,ms,...args)=>{
    if(ms!==300)return schedule(fn,ms,...args);
    pending.set(--next,()=>fn(...args));return next;
  };
  w.clearTimeout=id=>{if(!pending.delete(id))cancel(id);};
  function dwell(){
    for(const [id,run] of [...pending])if(pending.delete(id))run();
  }
  function move(from,to){
    if(from)from.dispatchEvent(new w.MouseEvent('pointerout',{bubbles:true,relatedTarget:to}));
    if(to)to.dispatchEvent(new w.MouseEvent('pointerover',{bubbles:true,relatedTarget:from}));
  }
  return {w,links,requests,dwell,move};
}

test('a released card can warm again while loading and ready cards stay deduplicated',t=>{
  const {w,links:[card],requests,dwell,move}=hoverFeed(t);
  const hover=()=>{move(null,card);dwell();move(card,null);};
  hover();
  for(const state of ['loading','ready']){
    w.BiliSpace.prewarmState('BV1cjHK6GEJE',state);
    hover();
    assert.deepEqual(requests(),[card.href],state);
  }
  w.BiliSpace.prewarmState('BV1cjHK6GEJE','none');
  hover();
  assert.deepEqual(requests(),[card.href,card.href]);
});

test('a hover ignored before the spare view is available can retry on re-entry',t=>{
  const {links:[card],requests,dwell,move}=hoverFeed(t);
  move(null,card);dwell();
  move(card,null);move(null,card);dwell();
  assert.deepEqual(requests(),[card.href,card.href]);
});

test('moving quickly between cards warms only the last one and leaving cancels the wait',t=>{
  const {w,links:[first,second],requests,dwell,move}=hoverFeed(t);
  move(null,first);move(first,second);
  assert.deepEqual(requests(),[]);
  dwell();
  assert.deepEqual(requests(),[second.href]);
  w.BiliSpace.prewarmState('BV1xx411c7mD','ready');
  move(second,first);move(first,second);dwell();
  move(second,first);move(first,null);dwell();
  assert.deepEqual(requests(),[second.href]);
});

test('disabling preload during a hover prevents the pending request',t=>{
  const {w,links:[card],requests,dwell,move}=hoverFeed(t);
  move(null,card);
  w.BiliSpace.acceptConfig({homePreload:false});
  dwell();
  assert.deepEqual(requests(),[]);
});

test('a recycled or removed card cannot send its previous video URL',t=>{
  const {links:[first,second],requests,dwell,move}=hoverFeed(t);
  move(null,first);
  first.href=second.href;
  dwell();
  assert.deepEqual(requests(),[]);
  move(first,second);
  second.remove();
  dwell();
  assert.deepEqual(requests(),[]);
});

// The Windows host side is checked by tests/native_prewarm_probe.cpp; these pin the wiring around its helpers.
const fs=require('node:fs'),path=require('node:path');
const read=file=>fs.readFileSync(path.join(__dirname,'..',file),'utf8').replace(/\r\n/g,'\n');
function cppBody(text,signature){
  const start=text.indexOf(signature);
  assert.notEqual(start,-1,signature);
  for(let i=text.indexOf('{',start),depth=0;i<text.length;i++){
    if(text[i]==='{')depth++;
    else if(text[i]==='}'&&--depth===0)return text.slice(start,i+1);
  }
  throw new Error('unterminated '+signature);
}

test('a home page reloaded while the spare holds a video learns its state on the next hover',()=>{
  const fn=cppBody(read('src/tabs55.hpp'),'void prewarmVideo(');
  const same=fn.match(/if\(spareTab->prewarmKey==key\)\{([\s\S]*?)\n\s*return;\s*\}/);
  assert.ok(same,'a request for the video being warmed is answered, not dropped');
  assert.match(same[1],/notifyPrewarm\(key,spareTab->prewarmReady\?"ready":"loading"\)/);
  assert.match(same[1],/SetTimer\(windowHandle,prewarmDropTimer,45000,nullptr\)/);
  assert.ok(fn.indexOf(same[0])<fn.indexOf('clearPrewarm(spareTab)'),'answering must not reset the spare');
});

test('a retry of the page the spare already shows reloads it and a click only reuses a tracked load',()=>{
  const cpp=read('src/tabs55.hpp');
  const fn=cppBody(cpp,'void prewarmVideo(');
  assert.match(fn,/const auto load=prewarmLoad\(currentSource\(spareTab\),target\);\s*if\(load==PrewarmLoad::none\)return;/);
  assert.match(fn,/load==PrewarmLoad::reload\?spareTab->view->Reload\(\):spareTab->view->Navigate\(target\.c_str\(\)\)/);
  assert.ok(fn.indexOf('prewarmLoad(')<fn.indexOf('clearPrewarm(spareTab)'),'a skipped retry leaves the current preload alone');
  assert.match(cppBody(cpp,'bool prewarmedFor('),/if\(!spareTab->prewarmReady&&!spareTab->prewarmNavigation\)return false;/);
  assert.match(read('tests/native_prewarm_probe.cpp'),/prewarmLoad\(a,a\)!=PrewarmLoad::reload/);
});

test('the native preload probe is built and run by the Windows native check that CI runs',()=>{
  const script=read('scripts/test_accounts50_native.ps1');
  assert.match(script,/zig\.exe c\+\+ tests\/native_prewarm_probe\.cpp [^\n]*-o verification\/native-prewarm-probe\.exe\nif \(\$LASTEXITCODE\) \{ throw /);
  assert.match(script,/\n& verification\/native-prewarm-probe\.exe\nif \(\$LASTEXITCODE\) \{ throw /);
  const dir=path.join(__dirname,'..','.github','workflows');
  const workflows=fs.readdirSync(dir).filter(f=>/\.ya?ml$/.test(f)).map(f=>read(path.join('.github','workflows',f)));
  assert.ok(workflows.some(w=>w.includes('./scripts/test_accounts50_native.ps1')),'a workflow runs the native check');
});

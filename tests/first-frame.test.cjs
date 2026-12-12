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
test('description links and the video bar wait for the page app, and the bar keeps its room meanwhile',()=>{
  const js=fs.readFileSync('assets/enhance.js','utf8');
  const linkify=js.slice(js.indexOf('function linkifyDescriptions(){'),js.indexOf('function linkifyDescriptions(){')+400);
  assert.match(linkify,/if\(roots\.some\(root=>pageAppPending\(root\)\)\)return;/);
  assert.match(js,/pageAppTimer=setTimeout\(\(\)=>\{mountVideoHome\(\);linkifyDescriptions\(\);syncVideoCommentsTabs\(\);\},80\)/);
  assert.match(js,/if\(pageAppPending\(host\)\)\{if\(host\.matches\('\.left-container'\)\)document\.documentElement\.dataset\.bsVideoBarWait='true';return;\}/);
  assert.match(js,/html\[data-bs-video-bar-wait=true\] \.left-container::before\{content:'';display:block;flex:none;height:30px/);
  assert.doesNotMatch(js,/siteMarkupSettled/);
});

const {test}=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const vm=require('node:vm');
const src=fs.readFileSync('assets/btr.user.js','utf8');

// Loads the range core, the CDN resolver and the downloader into a fresh context. A fake clock drives
// the profile's ageing; the downloader test uses Node's own timers.
function load({clock=null,store=new Map()}={}){
  const localStorage={getItem:k=>store.has(k)?store.get(k):null,setItem:(k,v)=>store.set(k,String(v)),removeItem:k=>store.delete(k)};
  const ctx={URL,AbortController,DOMException,Headers,TextEncoder,Uint8Array,ArrayBuffer,Promise,Math,Number,Object,Array,Set,Map,WeakMap,WeakRef,JSON,Error,AggregateError,
    performance:clock?{now:()=>clock.now}:performance,Date:clock?{now:()=>clock.now}:Date,localStorage,
    setTimeout,clearTimeout,setInterval:()=>0,clearInterval:()=>{},queueMicrotask,addEventListener:()=>{}};
  ctx.globalThis=ctx;
  vm.createContext(ctx);
  vm.runInContext(src.slice(src.indexOf('/* src/range-core.js */'),src.indexOf('/* src/native-mse-player.js */')),ctx);
  return {ctx,store,core:ctx.__BILI_RANGE_CORE__,cdn:ctx.__BILI_CDN_RESOLVER_FACTORY__,dl:ctx.__BILI_IDM_DOWNLOADER_FACTORY__};
}
const rep={baseUrl:'https://upos-sz-mirrorcosov.bilivideo.com/upgcxcode/1/2/3/3-1-30116.m4s?e=x&deadline=1&os=cosovbv',
  backupUrl:['https://upos-hz-mirrorakam.akamaized.net/upgcxcode/1/2/3/3-1-30116.m4s?e=x&hdnts=1']};

test('the automatic mode is the default and replaces only a never-chosen mainland setting',()=>{
  const {core}=load();
  assert.equal(core.normalizeSettings({}).mode,'auto');
  assert.equal(core.normalizeSettings({mode:'mainland'}).mode,'auto');
  assert.equal(core.normalizeSettings({mode:'mainland',modeChosen:true}).mode,'mainland');
  assert.equal(core.normalizeSettings({mode:'overseas'}).mode,'overseas');
  assert.equal(core.normalizeSettings({mode:'custom',customHosts:['upos-sz-mirrorali.bilivideo.com']}).mode,'custom');
  assert.equal(core.normalizeSettings({mode:'auto'}).mode,'auto');
  assert.equal(core.normalizeSettings({mode:'nonsense'}).mode,'auto');
});

test('the automatic pool keeps Bilibili addresses first and adds every regional node',()=>{
  const {cdn}=load();
  const urls=cdn.representationUrls(rep,'auto',[]);
  assert.equal(new URL(urls[0]).hostname,'upos-sz-mirrorcosov.bilivideo.com');
  assert.equal(new URL(urls[1]).hostname,'upos-hz-mirrorakam.akamaized.net');
  const hosts=new Set(urls.map(u=>new URL(u).hostname));
  for(const host of cdn.GLOBAL_HOSTS)assert.ok(hosts.has(host),host);
  // Signatures stay as Bilibili issued them.
  assert.ok(urls.every(u=>new URL(u).search.includes('e=x')));
  // The fixed regional modes are unchanged.
  assert.ok(cdn.representationUrls(rep,'mainland',[]).every(u=>!u.includes('akamaized')));
});

test('the node profile learns, fades with age, survives a reload and ignores foreign hosts',()=>{
  const clock={now:5000000};
  const {cdn,store}=load({clock});
  const storage={getItem:k=>store.get(k)??null,setItem:(k,v)=>store.set(k,v)};
  const p=cdn.createHostProfile(storage,()=>clock.now);
  p.record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:20,bps:20e6});
  p.record('upos-sz-mirrorcosov.bilivideo.com',{ttfbMs:300,bps:1.5e6});
  p.record('evil.example.com',{ttfbMs:1,bps:1e9});
  assert.equal(p.known('evil.example.com'),false);
  assert.deepEqual([...p.top(2)],['upos-hz-mirrorakam.akamaized.net','upos-sz-mirrorcosov.bilivideo.com']);
  assert.ok(p.expectedMs('upos-hz-mirrorakam.akamaized.net')<p.expectedMs('upos-sz-mirrorcosov.bilivideo.com'));
  // Failures make a node look slower without removing it.
  const before=p.expectedMs('upos-hz-mirrorakam.akamaized.net');
  p.record('upos-hz-mirrorakam.akamaized.net',{failed:true});
  p.record('upos-hz-mirrorakam.akamaized.net',{failed:true});
  const after=p.expectedMs('upos-hz-mirrorakam.akamaized.net');
  assert.ok(after>before&&Number.isFinite(after));
  p.flush();
  const saved=JSON.parse(store.get('BTR.cdnProfile.v1'));
  assert.deepEqual(Object.keys(saved).sort(),['upos-hz-mirrorakam.akamaized.net','upos-sz-mirrorcosov.bilivideo.com']);
  for(const item of Object.values(saved))assert.deepEqual(Object.keys(item).sort(),['at','b','f','fa','n','t']);
  const again=cdn.createHostProfile(storage,()=>clock.now);
  assert.ok(again.known('upos-sz-mirrorcosov.bilivideo.com'));
  // After a few days the record no longer counts and the node is measured again.
  clock.now+=4*24*3600*1000;
  assert.equal(again.known('upos-sz-mirrorcosov.bilivideo.com'),false);
  assert.equal(again.expectedMs('upos-sz-mirrorcosov.bilivideo.com'),Infinity);
});

test('the automatic resolver starts with the measured fastest nodes only; fixed modes ignore the profile',()=>{
  const {cdn}=load();
  const profile=cdn.hostProfile();
  profile.record('upos-sz-mirroraliov.bilivideo.com',{ttfbMs:40,bps:12e6});
  profile.record('upos-sz-mirrorcosov.bilivideo.com',{ttfbMs:300,bps:2e6});
  const auto=cdn.createResolver(rep,()=>'auto');
  const first=auto.rangeCandidates().map(u=>new URL(u).hostname);
  assert.equal(first.length,3);
  assert.equal(first[0],'upos-sz-mirroraliov.bilivideo.com');
  assert.equal(first[1],'upos-sz-mirrorcosov.bilivideo.com');
  assert.ok(auto.speed(auto.urls().find(u=>u.includes('mirroraliov')))>0);
  assert.ok(Number.isFinite(auto.expectedMs(auto.urls()[0])));
  assert.equal(auto.automatic(),true);
  const mainland=cdn.createResolver(rep,()=>'mainland');
  assert.equal(mainland.speed(mainland.urls()[0]),0);
  assert.equal(mainland.automatic(),false);
});

function fakeMedia(total){
  const calls=[];
  const fetch=(url,init)=>{
    const host=new URL(url).hostname,[a,b]=init.headers.Range.match(/bytes=(\d+)-(\d+)/).slice(1).map(Number);
    calls.push({host,start:a,end:b});
    const body=new Uint8Array(b-a+1).map((_,i)=>(a+i)&255);
    return new Promise((resolve,reject)=>{
      if(init.signal?.aborted)return reject(new DOMException('aborted','AbortError'));
      init.signal?.addEventListener('abort',()=>reject(new DOMException('aborted','AbortError')),{once:true});
      setTimeout(()=>resolve({status:206,headers:{get:k=>k.toLowerCase()==='content-range'?`bytes ${a}-${b}/${total}`:null},arrayBuffer:async()=>body.buffer}),2);
    });
  };
  return {fetch,calls};
}

test('a known startup range skips the probe and splits only over measured nodes',async()=>{
  const {cdn,dl,core}=load();
  cdn.hostProfile().record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:15,bps:20e6});
  const media=fakeMedia(10_000_000);
  const settings=core.normalizeSettings({mode:'auto',concurrency:8});
  const downloader=dl.createDownloader({getSettings:()=>settings,nativeFetch:media.fetch,onTransfer:()=>0});
  const resolver=cdn.createResolver(rep,()=>'auto');
  const range={start:3512,end:3512+2_000_000-1,length:2_000_000};
  let received=0;
  const result=await downloader.downloadRange(range,resolver,{parallel:true,startup:true,kind:'video',
    onOrderedChunk:(bytes,piece)=>{assert.equal(piece.start,range.start+received);received+=bytes.byteLength;}});
  assert.equal(received,range.length);
  assert.equal(result.byteLength,range.length);
  // No 64 KiB head probe raced over many nodes, and every piece was first requested from the measured node.
  // (A slow test machine can delay a piece past its hedge time; the hedge copy may go elsewhere.)
  const firstByPiece=new Map();for(const c of media.calls)if(!firstByPiece.has(c.start))firstByPiece.set(c.start,c);
  assert.ok([...firstByPiece.values()].every(c=>c.host==='upos-hz-mirrorakam.akamaized.net'),JSON.stringify(media.calls.map(c=>c.host)));
  assert.ok(media.calls.every(c=>c.end-c.start+1>=256*1024),'pieces are at least 256 KiB');
});

test('without any record the automatic probe races at most three nodes',async()=>{
  const {cdn,dl,core}=load();
  const media=fakeMedia(10_000_000);
  const settings=core.normalizeSettings({mode:'auto',concurrency:8});
  const downloader=dl.createDownloader({getSettings:()=>settings,nativeFetch:media.fetch,onTransfer:()=>0});
  const resolver=cdn.createResolver(rep,()=>'auto');
  const range={start:0,end:1_000_000-1,length:1_000_000};
  await downloader.downloadRange(range,resolver,{parallel:true,startup:true,kind:'video',onOrderedChunk:()=>{}});
  const probes=media.calls.filter(c=>c.start===0);
  assert.ok(probes.length<=3,JSON.stringify(probes));
  // Bilibili's own addresses are among the first tried.
  assert.ok(probes.some(c=>c.host==='upos-sz-mirrorcosov.bilivideo.com'));
});

test('while a video opens, the player keeps its own request only for a recent node near the best, in the automatic route',()=>{
  assert.match(src,/if \(owner\.opening\(\) && owner\.nativeOpening\(url, range\)\) return null;/);
  const body=src.slice(src.indexOf('nativeOpening(url, range) {'),src.indexOf('nativeOpening(url, range) {')+400);
  assert.match(body,/settings\(\)\.mode !== "auto"\) return false;/);
  assert.match(body,/resolvers\.nativeOpeningAllowed\?\.\(profile, url, range\.length\)/);
  // Every other case keeps 0.99.0's opening race.
  assert.match(src,/if \(!plan\.owner\.opening\(\)\) return splitDownload\(plan, signal, progress\);/);
  const clock={now:9000000};
  const {cdn}=load({clock});
  const profile=cdn.hostProfile();
  profile.record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:30,bps:8e6});
  profile.record('upos-sz-mirrorcosov.bilivideo.com',{ttfbMs:420,bps:0.8e6});
  const url=host=>'https://'+host+'/upgcxcode/1/2/3/3-1-30116.m4s?e=x';
  assert.equal(cdn.nativeOpeningAllowed(profile,url('upos-hz-mirrorakam.akamaized.net'),2_000_000),true);
  assert.equal(cdn.nativeOpeningAllowed(profile,url('upos-sz-mirrorcosov.bilivideo.com'),2_000_000),false,'a node far slower than the best keeps the race');
  assert.equal(cdn.nativeOpeningAllowed(profile,url('upos-sz-mirroraliov.bilivideo.com'),2_000_000),false,'an unmeasured node keeps the race');
  assert.equal(cdn.nativeOpeningAllowed(profile,'https://xy1x2x3x4xy.mcdn.bilivideo.cn:4483/upgcxcode/1/2/3/3-1-30116.m4s',2_000_000),false,'a relay keeps the race');
  clock.now+=2*3600*1000;
  assert.equal(cdn.nativeOpeningAllowed(profile,url('upos-hz-mirrorakam.akamaized.net'),2_000_000),false,'a record over an hour old keeps the race');
});

test('after the opening range, nodes without a record get trial pieces again',async()=>{
  const {cdn,dl,core}=load();
  cdn.hostProfile().record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:15,bps:20e6});
  cdn.hostProfile().record('upos-sz-mirrorcosov.bilivideo.com',{ttfbMs:40,bps:10e6});
  const media=fakeMedia(40_000_000);
  const settings=core.normalizeSettings({mode:'auto',concurrency:8});
  const downloader=dl.createDownloader({getSettings:()=>settings,nativeFetch:media.fetch,onTransfer:()=>0});
  const resolver=cdn.createResolver(rep,()=>'auto');
  const measured=h=>/akamaized|mirrorcosov/.test(h);
  await downloader.downloadRange({start:0,end:1_999_999,length:2_000_000},resolver,{parallel:true,startup:true,kind:'video',onOrderedChunk:()=>{}});
  const firstByPiece=new Map();for(const c of media.calls)if(!firstByPiece.has(c.start))firstByPiece.set(c.start,c);
  assert.ok([...firstByPiece.values()].every(c=>measured(c.host)),'the opening range only uses measured nodes');
  for(let i=1;i<6;i++){const start=i*2_000_000;await downloader.downloadRange({start,end:start+1_999_999,length:2_000_000},resolver,{parallel:true,startup:true,kind:'video',onOrderedChunk:()=>{}});}
  assert.ok(media.calls.some(c=>!measured(c.host)),JSON.stringify([...new Set(media.calls.map(c=>c.host))]));
});

test('pages share the node record: only a page that measured writes, merging with what others saved',()=>{
  const store=new Map();
  const {cdn}=load({store});
  const storage={getItem:k=>store.has(k)?store.get(k):null,setItem:(k,v)=>store.set(k,String(v))};
  const header=cdn.createHostProfile(storage),video=cdn.createHostProfile(storage);
  video.record('upos-sz-mirrorali.bilivideo.com',{ttfbMs:50,bps:5e6});video.flush();
  header.flush(); // measured nothing, so it writes nothing
  assert.ok(JSON.parse(store.get('BTR.cdnProfile.v1'))['upos-sz-mirrorali.bilivideo.com']);
  header.record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:20,bps:9e6});header.flush();
  const saved=JSON.parse(store.get('BTR.cdnProfile.v1'));
  assert.ok(saved['upos-sz-mirrorali.bilivideo.com']&&saved['upos-hz-mirrorakam.akamaized.net'],JSON.stringify(Object.keys(saved)));
  video.absorb(store.get('BTR.cdnProfile.v1'));
  assert.ok(video.known('upos-hz-mirrorakam.akamaized.net'),'a page takes over what another page saved');
  assert.match(src,/addEventListener\?\.\("storage", \(event\) => \{ if \(event\.key === PROFILE_KEY\) sharedProfile\.absorb\(event\.newValue\); \}\)/);
});

test('the client offers the automatic route and records an explicit choice',()=>{
  const e=fs.readFileSync('assets/enhance.js','utf8');
  assert.match(e,/\['auto','自动 · 按实测最快'\]/);
  assert.match(e,/saveBtrSync\(\{mode:e\.target\.value,modeChosen:true\}\)/);
  assert.match(e,/b\.mode==='mainland'&&b\.modeChosen===true\?'mainland':'auto'/);
});

// The manifest ordering hook runs at document start, before the page assigns window.__playinfo__.
function loadOrdering({mode='auto',platform='windows',clock=null}={}){
  const {ctx,cdn,core}=load({clock});
  ctx.location={hostname:'www.bilibili.com'};
  ctx.RUNTIME={platform};ctx.GM_INITIAL={sync:JSON.stringify({enabled:true,mode,modeChosen:mode!=='auto'})};
  ctx.root=ctx;ctx.core=core;
  const start=src.indexOf('  function preferMeasuredAddresses(playinfo) {');
  const end=src.indexOf('  })();',start)+'  })();'.length;
  vm.runInContext(src.slice(start,end).replace('(function orderPlayinfoAddresses() {','(function orderPlayinfoAddresses() {'),ctx);
  return {ctx,cdn};
}
const manifest=()=>({data:{quality:116,dash:{
  video:[{id:116,bandwidth:3e6,baseUrl:rep.baseUrl,base_url:rep.baseUrl,backupUrl:rep.backupUrl.slice(),backup_url:rep.backupUrl.slice(),segment_base:{initialization:'0-1007',index_range:'1008-3511'}}],
  audio:[{id:30280,bandwidth:1.3e5,baseUrl:rep.baseUrl.replace('30116','30280'),backupUrl:[rep.backupUrl[0].replace('30116','30280')]}]}}});

test('the automatic mode puts the measured faster address of each track first, keeping every address',()=>{
  const {ctx,cdn}=loadOrdering();
  cdn.hostProfile().record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:20,bps:15e6});
  cdn.hostProfile().record('upos-sz-mirrorcosov.bilivideo.com',{ttfbMs:420,bps:1e6});
  const m=manifest(),before=JSON.stringify([m.data.dash.video[0].baseUrl,...m.data.dash.video[0].backupUrl].sort());
  ctx.__playinfo__=m;
  const v=ctx.__playinfo__.data.dash.video[0],a=ctx.__playinfo__.data.dash.audio[0];
  assert.match(v.baseUrl,/akamaized/);assert.equal(v.base_url,v.baseUrl);
  assert.match(v.backupUrl[0],/mirrorcosov/);assert.deepEqual([...v.backup_url],[...v.backupUrl]);
  assert.equal(JSON.stringify([v.baseUrl,...v.backupUrl].sort()),before);
  assert.match(a.baseUrl,/akamaized/);
  // Quality, segment ranges and signatures are untouched.
  assert.equal(ctx.__playinfo__.data.quality,116);assert.equal(v.segment_base.index_range,'1008-3511');
  assert.ok([v.baseUrl,...v.backupUrl].every(u=>u.includes('e=x')));
});

test('without records, in fixed modes or on other platforms Bilibili keeps its own order',()=>{
  for(const opts of [{},{mode:'mainland'},{mode:'custom'},{platform:'macos'}]){
    const {ctx,cdn}=loadOrdering(opts);
    if(opts.mode||opts.platform)cdn.hostProfile().record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:20,bps:15e6});
    ctx.__playinfo__=manifest();
    assert.match(ctx.__playinfo__.data.dash.video[0].baseUrl,/mirrorcosov/,JSON.stringify(opts));
  }
});

test('failures, short replies and refused addresses do not refresh or poison a node record',()=>{
  const clock={now:7000000};
  const {cdn}=load({clock});
  const p=cdn.createHostProfile(null,()=>clock.now);
  p.record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:20,bps:20e6});
  clock.now+=3*24*3600*1000;
  assert.equal(p.known('upos-hz-mirrorakam.akamaized.net'),false);
  // A failure or a reply too short to measure keeps the old speed record old.
  p.record('upos-hz-mirrorakam.akamaized.net',{failed:true});
  p.record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:15,bps:0});
  assert.equal(p.known('upos-hz-mirrorakam.akamaized.net'),false);
  // Relay hosts are not ordinary nodes and are never recorded by the downloader.
  assert.match(src,/factory\?\.isRelayUrl\?\.\(url\) \? "" :/);
  // 4xx refusals and offline computers do not count as node faults.
  assert.match(src,/nodeFault = error\?\.name === "TimeoutError" \|\| error\?\.name === "TypeError" \|\| status >= 500/);
});

test('a single node known only from an older record is probed again',async()=>{
  const clock={now:8000000};
  const {cdn,dl,core}=load({clock});
  cdn.hostProfile().record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:15,bps:20e6});
  clock.now+=3*3600*1000; // three hours: still a usable record, but not recent
  const resolver=cdn.createResolver(rep,()=>'auto');
  const akamai=resolver.urls().find(u=>u.includes('akamaized'));
  assert.ok(resolver.speed(akamai)>0);
  assert.equal(resolver.recent(akamai),false);
  const media=fakeMedia(10_000_000);
  const settings=core.normalizeSettings({mode:'auto',concurrency:8});
  const downloader=dl.createDownloader({getSettings:()=>settings,nativeFetch:media.fetch,onTransfer:()=>0});
  await downloader.downloadRange({start:0,end:999_999,length:1_000_000},resolver,{parallel:true,startup:true,kind:'video',onOrderedChunk:()=>{}});
  assert.ok(media.calls.some(c=>c.start===0&&c.end-c.start+1===64*1024),'a 64 KiB head probe: '+JSON.stringify(media.calls.slice(0,4)));
});

test('the manifest only moves a node measured within the hour, and never a relay address Bilibili put first',()=>{
  const clock={now:9000000};
  const {ctx,cdn}=loadOrdering({clock});
  cdn.hostProfile().record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:20,bps:15e6});
  clock.now+=2*3600*1000;
  ctx.__playinfo__=manifest();
  assert.match(ctx.__playinfo__.data.dash.video[0].baseUrl,/mirrorcosov/,'a record two hours old moves nothing');
  const fresh=loadOrdering();
  fresh.cdn.hostProfile().record('upos-hz-mirrorakam.akamaized.net',{ttfbMs:20,bps:15e6});
  const m=manifest(),relay='https://xy1x2x3x4xy.mcdn.bilivideo.cn:4483/upgcxcode/1/2/3/3-1-30116.m4s?e=x';
  m.data.dash.video[0].baseUrl=relay;m.data.dash.video[0].base_url=relay;
  fresh.ctx.__playinfo__=m;
  assert.equal(fresh.ctx.__playinfo__.data.dash.video[0].baseUrl,relay);
  // The header view and other pages without a manifest never create the shared record (no pagehide writer).
  const quiet=loadOrdering(),listeners=[];
  quiet.ctx.addEventListener=type=>listeners.push(type);
  quiet.ctx.__playinfo__={data:{}};
  assert.deepEqual(listeners,[],'no profile was created for a page without a manifest');
  quiet.ctx.__playinfo__=manifest();
  assert.ok(listeners.includes('pagehide'),'a page with a manifest creates it');
});

test('a success after a failure keeps its lower failure count when pages merge, and small ranges do not open a video',()=>{
  const store=new Map(),clock={now:5000000};
  const {cdn}=load({store,clock});
  const storage={getItem:k=>store.has(k)?store.get(k):null,setItem:(k,v)=>store.set(k,String(v))};
  const a=cdn.createHostProfile(storage,()=>clock.now),host='upos-sz-mirrorali.bilivideo.com';
  a.record(host,{ttfbMs:40,bps:5e6});a.record(host,{failed:true});a.flush();
  const failedOnce=JSON.parse(store.get('BTR.cdnProfile.v1'))[host].f;
  clock.now+=1000;a.record(host,{ttfbMs:40,bps:5e6});a.flush();
  assert.ok(JSON.parse(store.get('BTR.cdnProfile.v1'))[host].f<failedOnce,'the success lowered the stored failure count');
  assert.match(src,/if \(range\.length >= 256 \* 1024\) startupRanges\.set\(resolver, opened \+ 1\);/);
});

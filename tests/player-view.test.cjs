const {test}=require('node:test');
const assert=require('node:assert/strict');
const {app}=require('./ui-harness.cjs');

const PLAYER='<body><div id="bilibili-player"><div class="bpx-player-container"><div class="bpx-player-video-area"><div class="bpx-player-video-wrap"><video></video></div></div>'
  +'<div class="bpx-player-control-bottom-right"><div class="bpx-player-ctrl-quality"><span class="bpx-player-ctrl-quality-result">1080P 60帧</span>'
  +'<ul class="bpx-player-ctrl-quality-menu"><li class="bpx-player-ctrl-quality-menu-item" data-value="116"><span class="bpx-player-ctrl-quality-text">1080P 60帧</span></li>'
  +'<li class="bpx-player-ctrl-quality-menu-item" data-value="80"><span class="bpx-player-ctrl-quality-text">1080P 高清</span></li></ul></div></div></div></div></body>';
const CID=987654321;
const stream=(id,codecid,codecs,width,height,bandwidth,frameRate,file)=>({id,codecid,codecs,width,height,bandwidth,frameRate,
  baseUrl:`https://upos-sz-mirrorcos.bilivideo.com/upgcxcode/21/43/${CID}/${CID}-1-${file}.m4s?e=x&deadline=1`,
  backupUrl:[`https://upos-sz-mirrorali.bilivideo.com/upgcxcode/21/43/${CID}/${CID}-1-${file}.m4s?e=y`]});
const AVC60=stream(116,7,'avc1.640032',1920,1080,5280000,'60.000','30116');
const HEVC60=stream(116,12,'hev1.1.6.L150.90',1920,1080,3100000,'60.000','30106');
const AVC1080=stream(80,7,'avc1.640032',1920,1080,2500000,'30.000','30080');
const AVC720=stream(64,7,'avc1.64001F',1280,720,1600000,'30.000','30064');
const playinfo=videos=>({code:0,data:{accept_quality:[116,80,64],accept_description:['高清 1080P60','高清 1080P','高清 720P'],
  support_formats:[{quality:116,new_description:'1080P 60帧'},{quality:80,new_description:'1080P 高清'},{quality:64,new_description:'720P 准高清'}],
  dash:{video:videos.map(v=>({...v,backupUrl:[...v.backupUrl]})),audio:[]}}});

// A player page whose <video>, fullscreen, intervals and visibility the test drives.
function setup(t){
  const a=app({url:'https://www.bilibili.com/video/BV1cjHK6GEJE/',runtime:{platform:'windows',testing:true},html:PLAYER});
  t.after(a.close);
  const {w}=a,d=w.document,box=d.querySelector('.bpx-player-container');
  const media={width:1920,height:1080,position:10,total:150,bytes:5000000,drops:3,paused:false,readyState:4,frames:[]};
  const fake=video=>{
    Object.defineProperties(video,{
      videoWidth:{configurable:true,get:()=>media.width},videoHeight:{configurable:true,get:()=>media.height},
      currentTime:{configurable:true,get:()=>media.position},paused:{configurable:true,get:()=>media.paused},
      readyState:{configurable:true,get:()=>media.readyState},webkitVideoDecodedByteCount:{configurable:true,get:()=>media.bytes},
      buffered:{configurable:true,get:()=>({length:2,start:i=>i?9:0,end:i=>i?18:5})}
    });
    video.getVideoPlaybackQuality=()=>({totalVideoFrames:media.total,droppedVideoFrames:media.drops});
    video.getBoundingClientRect=()=>({x:0,y:0,left:0,top:0,width:vw/1.1,height:vh/1.1});
    video.requestVideoFrameCallback=cb=>{media.frames.push(cb);return media.frames.length;};
    video.cancelVideoFrameCallback=id=>{media.frames[id-1]=null;};
    return video;
  };
  let vw=1471,vh=766,fullscreen=null;
  Object.defineProperty(w,'devicePixelRatio',{value:1.1});
  Object.defineProperty(d,'fullscreenElement',{configurable:true,get:()=>fullscreen});
  let hidden=false;Object.defineProperty(d,'hidden',{configurable:true,get:()=>hidden});
  const change=node=>{fullscreen=node;d.dispatchEvent(new w.Event('fullscreenchange'));};
  const screen={requests:0,exits:0};
  box.requestFullscreen=async()=>{screen.requests++;vw=1920;vh=1080;change(box);};
  d.exitFullscreen=async()=>{screen.exits++;vw=1471;vh=766;change(null);};
  // Only the panel samples every second; collect those intervals so the test can run them.
  const tickers=new Map(),interval=w.setInterval.bind(w),cancel=w.clearInterval.bind(w);let ids=9000;
  w.setInterval=(fn,ms,...args)=>{if(ms===1000){const id=++ids;tickers.set(id,fn);return id;}return interval(fn,ms,...args);};
  w.clearInterval=id=>{tickers.delete(id);cancel(id);};
  const idle=[];w.requestIdleCallback=(cb,options)=>{idle.push({cb,options});return idle.length;};w.cancelIdleCallback=()=>{};
  const env={a,w,d,box,media,screen,tickers,idle,messages:a.messages,
    video:()=>d.querySelector('video'),
    click:action=>d.querySelector('[data-bs-view="'+action+'"]').click(),
    tick:()=>{for(const fn of [...tickers.values()])fn();},
    advance:(seconds=1,{fps=60,bitrate=4.8e6}={})=>{media.position+=seconds;media.total+=Math.round(fps*seconds);media.bytes+=Math.round(bitrate*seconds/8);},
    resize:(x,y)=>{media.width=x;media.height=y;env.video().dispatchEvent(new w.Event('resize'));},
    fire:type=>env.video().dispatchEvent(new w.Event(type)),
    setHidden:value=>{hidden=value;d.dispatchEvent(new w.Event('visibilitychange'));},
    change,fake,
    toast:()=>d.querySelector('#bili-space-root').shadowRoot.querySelector('#toast').textContent,
    row:name=>[...d.querySelectorAll('.bs-video-info>div')].find(row=>row.firstChild.textContent===name)?.lastChild.textContent,
    pressed:action=>d.querySelector('[data-bs-view="'+action+'"]').getAttribute('aria-pressed'),
    // Runs the frame callbacks the page asked for, as the compositor would for one new frame.
    frame:mediaTime=>{const pending=media.frames.splice(0);for(const cb of pending)cb?.(w.performance.now(),{mediaTime,expectedDisplayTime:w.performance.now()+16});},
    flushIdle:()=>{for(const {cb} of idle.splice(0))cb({didTimeout:false,timeRemaining:()=>10});}
  };
  fake(d.querySelector('video'));
  return env;
}
const later=(ms=0)=>new Promise(resolve=>setTimeout(resolve,ms));
// The original-size padding (CSS pixels) the page wrote for the video, left and right.
const paddings=d=>{const m=/padding:0 ([\d.]+)px 0 ([\d.]+)px/.exec(d.getElementById('bs-original-view')?.textContent||'');return m?[Number(m[2]),Number(m[1])]:null;};

// Just enough WebGPU for the enhancer. Counts compiles and canvas draws, and lets a test lose the device, raise errors and
// hold back error-scope results.
function installGpu(w){
  const gpu={adapters:0,devices:[],async:0,sync:0,draws:0,scopeErrors:[],hold:false,held:[],textureError:null};
  w.GPUBufferUsage={UNIFORM:64,COPY_DST:8};
  w.GPUTextureUsage={COPY_DST:2,TEXTURE_BINDING:4,STORAGE_BINDING:8,RENDER_ATTACHMENT:16};
  const pass={setPipeline(){},setBindGroup(){},draw(){},dispatchWorkgroups(){},end(){}},pipeline=()=>({getBindGroupLayout:()=>({})});
  const device=()=>{
    const d=new w.EventTarget();let lose;
    Object.assign(d,{
      lost:new Promise(resolve=>{lose=resolve;}),lose:info=>lose(info),destroy(){d.destroyed=true;},
      pushErrorScope(){},
      popErrorScope(){const error=gpu.scopeErrors.shift()||null;return gpu.hold?new Promise(resolve=>gpu.held.push(()=>resolve(error))):Promise.resolve(error);},
      createShaderModule:()=>({}),createSampler:()=>({}),createBuffer:()=>({destroy(){}}),
      createRenderPipeline(){gpu.sync++;return pipeline();},createComputePipeline(){gpu.sync++;return pipeline();},
      async createRenderPipelineAsync(){gpu.async++;return pipeline();},async createComputePipelineAsync(){gpu.async++;return pipeline();},
      createTexture:({size})=>({width:size[0],height:size[1],createView:()=>({}),destroy(){}}),createBindGroup:()=>({}),
      createCommandEncoder:()=>({beginRenderPass:()=>pass,beginComputePass:()=>pass,finish:()=>({})}),
      queue:{writeBuffer(){},copyExternalImageToTexture(){},submit(){}}
    });
    gpu.devices.push(d);return d;
  };
  Object.defineProperty(w.navigator,'gpu',{configurable:true,value:{
    async requestAdapter(){gpu.adapters++;return {requestDevice:async()=>device()};},getPreferredCanvasFormat:()=>'bgra8unorm'}});
  w.HTMLCanvasElement.prototype.getContext=function(type){
    return type==='webgpu'?{configure(){},unconfigure(){},getCurrentTexture(){if(gpu.textureError)throw gpu.textureError;gpu.draws++;return {createView:()=>({})};}}:null;
  };
  return gpu;
}
// Starts frame generation on the page's video and lets it reach its first frame callback.
async function startEnhancer(env,prefs={fiMode:'rife'}){
  env.w.BiliSpace.update(prefs);
  await later();env.flushIdle();await later();
  return env.w.BiliSpace.enhancer();
}
const canvas=env=>env.d.querySelector('.bs-gpu-canvas');
const failures=env=>env.messages.filter(m=>m.type==='diagnostic'&&/画面增强已关闭/.test(m.message)).length;

test('playback information is opt-in and measures the decoded stream and the visible area',t=>{
  const env=setup(t),{d,click,advance,tick,tickers}=env;
  assert.equal(d.querySelector('.bs-video-info'),null);
  assert.equal(tickers.size,0);
  click('stats');
  const panel=d.querySelector('.bs-video-info');
  assert.equal(tickers.size,1);
  assert.match(panel.textContent,/1920 × 1080/);
  assert.match(panel.textContent,/1362 × 766/);
  assert.match(panel.textContent,/8\.0 s/);
  assert.doesNotMatch(panel.textContent,/60 fps/);
  assert.equal(env.row('增强输出'),'原生画面');
  advance();tick();
  assert.equal(env.row('源帧率'),'60 fps');
  assert.equal(env.row('视频码率'),'4.80 Mb/s');
  panel.querySelector('button').click();
  assert.equal(panel.isConnected,false);
  assert.equal(tickers.size,0);
  assert.equal(env.pressed('stats'),'false');
});

test('bitrate shows the measured rate beside the nominal rate of the playing representation',t=>{
  const env=setup(t),{w,click,advance,tick}=env;
  w.__playinfo__=playinfo([AVC60,AVC1080,AVC720]);
  w.player={getQuality:()=>({nowQ:116,newQ:116,realQ:116}),getManifest:()=>({cid:CID})};
  click('stats');
  // Nothing measured yet: the manifest's own numbers, the bitrate marked as nominal.
  assert.equal(env.row('片源'),'1080P 60帧 · AVC');
  assert.equal(env.row('视频码率'),'≈ 5.28 Mb/s');
  assert.equal(env.row('源帧率'),'60 fps');
  advance();tick();
  assert.equal(env.row('视频码率'),'4.80 Mb/s（标称 5.28）');
  // Within 10 % of the manifest the stream's declared rate is shown; further off, the measurement (here the mean of the
  // window: 60, 60 and 30 frames in three seconds).
  w.__playinfo__.data.dash.video[0].frameRate='59.940';advance();tick();
  assert.equal(env.row('源帧率'),'59.94 fps');
  advance(1,{fps:30});tick();
  assert.equal(env.row('源帧率'),'50 fps');
});

test('an ambiguous representation shows only the measured rate until the player requests one of them',t=>{
  const env=setup(t),{w,click,advance,tick}=env;
  w.__playinfo__=playinfo([AVC60,HEVC60,AVC1080]);
  w.player={getQuality:()=>({nowQ:116,newQ:116}),getManifest:()=>({cid:CID})};
  let observe=null;
  w.PerformanceObserver=class{constructor(cb){observe=cb;}observe(options){assert.equal(options.type,'resource');}disconnect(){observe=null;}};
  w.PerformanceObserver.supportedEntryTypes=['resource'];
  click('stats');advance();tick();
  assert.equal(env.row('视频码率'),'4.80 Mb/s');
  assert.equal(env.row('片源'),'1080P 60帧');
  assert.equal(env.row('CDN 节点'),'—');
  // HEVC segments were requested last; an audio segment in between does not count. The CDN host and speed come from the
  // same requests: 2 MB in 0.4 s.
  const now=w.performance.now(),peer=HEVC60.backupUrl[0].replace('upos-sz-mirrorali.bilivideo.com','xy1x2x3x4xy.mcdn.bilivideo.cn:4483');
  observe({getEntries:()=>[{name:AVC60.baseUrl,startTime:5,responseEnd:now-30000,encodedBodySize:900000,duration:100},
    {name:peer,startTime:9,responseEnd:now-200,encodedBodySize:2000000,duration:400},
    {name:`https://upos-sz-mirrorcos.bilivideo.com/upgcxcode/21/43/${CID}/${CID}-1-30280.m4s?e=z`,startTime:12,responseEnd:now-100,encodedBodySize:90000,duration:50}]});
  advance();tick();
  assert.equal(env.row('片源'),'1080P 60帧 · HEVC');
  assert.equal(env.row('视频码率'),'4.80 Mb/s（标称 3.10）');
  assert.equal(env.row('CDN 节点'),'xy1x2x3x4xy.mcdn.bilivideo.cn:4483 · 40.00 Mb/s');
  // A segment from a CDN that does not allow timing has no size: it names the host, the speed comes from sized ones.
  observe({getEntries:()=>[{name:HEVC60.baseUrl,startTime:20,responseEnd:now+10,encodedBodySize:0,duration:300}]});
  tick();
  assert.equal(env.row('CDN 节点'),'upos-sz-mirrorcos.bilivideo.com · 40.00 Mb/s');
  observe({getEntries:()=>[]});
  env.d.querySelector('.bs-video-info button').click();
  assert.equal(observe,null);
});

test('a manifest left over from the first video is ignored after switching videos in place',t=>{
  const env=setup(t),{w,click,advance,tick}=env;
  w.__playinfo__=playinfo([AVC60,AVC1080]);
  w.player={getQuality:()=>({nowQ:116,newQ:116}),getManifest:()=>({cid:123})};
  click('stats');advance();tick();
  assert.equal(env.row('视频码率'),'4.80 Mb/s');
  // The quality name still comes from the player's own menu.
  assert.equal(env.row('片源'),'1080P 60帧');
});

test('a quality switch shows 切换中 instead of mixing streams and measures afresh after it',t=>{
  const env=setup(t),{w,click,advance,tick,resize}=env;
  w.__playinfo__=playinfo([AVC60,AVC1080,AVC720]);
  let quality={nowQ:116,newQ:116};
  w.player={getQuality:()=>quality,getManifest:()=>({cid:CID})};
  click('stats');advance();tick();
  assert.equal(env.row('视频码率'),'4.80 Mb/s（标称 5.28）');
  quality={nowQ:116,newQ:80};advance(1,{bitrate:40e6});tick();
  for(const name of ['片源','源帧率','视频码率'])assert.equal(env.row(name),'切换中');
  quality={nowQ:80,newQ:80};tick();
  assert.equal(env.row('片源'),'1080P 高清 · AVC');
  assert.equal(env.row('视频码率'),'≈ 2.50 Mb/s');
  advance(1,{fps:30,bitrate:2.4e6});tick();
  assert.equal(env.row('视频码率'),'2.40 Mb/s（标称 2.50）');
  assert.equal(env.row('源帧率'),'30 fps');
  // A new decoded size is a switch too, even when the player's quality id was not watched changing.
  quality={nowQ:64,newQ:64};resize(1280,720);advance(1,{bitrate:9e6});tick();
  assert.equal(env.row('视频码率'),'切换中');
  assert.equal(env.row('解码尺寸'),'1280 × 720');
  advance(1,{fps:30,bitrate:1.5e6});tick();
  assert.equal(env.row('视频码率'),'≈ 1.60 Mb/s');
  advance(1,{fps:30,bitrate:1.5e6});tick();
  assert.equal(env.row('视频码率'),'1.50 Mb/s（标称 1.60）');
  assert.equal(env.row('片源'),'720P 准高清 · AVC');
});

test('pausing shows 已暂停, and resuming or seeking measures from a new baseline',t=>{
  const env=setup(t),{media,click,advance,tick,fire}=env;
  click('stats');advance();tick();
  assert.equal(env.row('源帧率'),'60 fps');
  media.paused=true;fire('pause');tick();
  assert.equal(env.row('源帧率'),'已暂停');
  assert.equal(env.row('视频码率'),'已暂停');
  assert.equal(env.row('增强输出'),'原生画面');
  media.paused=false;fire('play');tick();
  assert.equal(env.row('源帧率'),'—');
  assert.equal(env.row('视频码率'),'—');
  advance();tick();
  assert.equal(env.row('视频码率'),'4.80 Mb/s');
  // A jump of 100 s that decoded 50 MB on the way is not a bitrate.
  fire('seeking');media.position+=100;media.bytes+=50e6;media.total+=40;tick();
  assert.equal(env.row('视频码率'),'—');
  advance();tick();
  assert.equal(env.row('视频码率'),'4.80 Mb/s');
});

test('sampling runs only while the panel is open and the page is visible, and follows a replaced video',t=>{
  const env=setup(t),{d,media,click,advance,tick,tickers,setHidden}=env;
  click('stats');
  assert.equal(tickers.size,1);
  setHidden(true);
  assert.equal(tickers.size,0);
  setHidden(false);
  assert.equal(tickers.size,1);
  assert.equal(env.row('源帧率'),'—');
  advance();tick();
  assert.equal(env.row('源帧率'),'60 fps');
  // Bilibili replaces the <video>: the panel stays with the player and starts over with the new element.
  const old=d.querySelector('video'),replacement=env.fake(d.createElement('video'));
  media.total=10;media.bytes=1000;old.replaceWith(replacement);tick();
  assert.equal(d.querySelector('.bs-video-info').isConnected,true);
  assert.equal(env.row('视频码率'),'—');
  advance();tick();
  assert.equal(env.row('视频码率'),'4.80 Mb/s');
  d.querySelector('.bs-video-info button').click();
  assert.equal(tickers.size,0);
  setHidden(true);setHidden(false);
  assert.equal(tickers.size,0);
  assert.equal(d.querySelector('.bs-video-info'),null);
});

test('original size uses source pixels, fits larger sources and restores the player on Escape',async t=>{
  const {w,d,video,box,click,change,resize}=setup(t);
  const saved=w.BiliSpace.state.prefs;
  resize(1280,720);
  click('original');
  await later();
  assert.equal(d.fullscreenElement,box);
  const [left,right]=paddings(d);
  assert.ok(Math.abs(left*1.1-320)<.01&&Math.abs(right*1.1-320)<.01);
  assert.equal(video().dataset.bsOriginal,'true');
  resize(3840,2160);
  assert.deepEqual(paddings(d),[0,0]);
  change(null);
  assert.equal(d.getElementById('bs-original-view'),null);
  assert.equal(video().dataset.bsOriginal,undefined);
  assert.deepEqual(w.BiliSpace.state.prefs,saved);
  assert.equal(d.querySelector('[data-bs-view="original"]').getAttribute('aria-pressed'),'false');
});

test('a rejected fullscreen request or web fullscreen leaves the picture and settings untouched',async t=>{
  const env=setup(t),{video,box,click,d,screen}=env;
  box.requestFullscreen=()=>Promise.reject(new Error('not granted'));
  click('original');
  await later();
  assert.equal(d.getElementById('bs-original-view'),null);
  assert.equal(env.pressed('original'),'false');
  assert.match(env.toast(),/无法进入全屏/);
  // Web fullscreen only fills the window; the request is not even made.
  box.requestFullscreen=async()=>{screen.requests++;};
  box.dataset.screen='web';
  d.querySelector('#bili-space-root').shadowRoot.querySelector('#toast').textContent='';
  click('original');
  await later();
  assert.equal(screen.requests,0);
  assert.equal(video().dataset.bsOriginal,undefined);
  assert.match(env.toast(),/无法进入全屏/);
});

test('original size survives quality switches, pausing and a new source in the same element',async t=>{
  const env=setup(t),{d,media,click,resize,fire}=env;
  resize(1280,720);click('original');await later();
  resize(1920,1080);
  assert.deepEqual(paddings(d),[0,0]);
  media.paused=true;fire('pause');
  // Another video in the same <video>: no size until its metadata, then fitted again.
  media.width=0;media.height=0;fire('emptied');
  assert.equal(env.pressed('original'),'true');
  assert.deepEqual(paddings(d),[0,0]);
  media.width=1280;media.height=720;fire('loadedmetadata');
  const [left]=paddings(d);
  assert.ok(Math.abs(left*1.1-320)<.01);
  assert.equal(env.video().dataset.bsOriginal,'true');
});

test('leaving original size by the menu, the window or a replaced video restores the enhancer exactly',async t=>{
  const env=setup(t),{w,d,click,screen}=env;
  const gpu=installGpu(w);
  const before=await startEnhancer(env);
  assert.equal(before.fi,true);assert.equal(before.sr,false);
  const enter=async()=>{click('original');await later();assert.equal(env.pressed('original'),'true');assert.equal(w.BiliSpace.enhancer(),null);};
  // A fresh enhancer for the same video with the same settings (the one paused for original size has been stopped).
  const restored=()=>{const next=w.BiliSpace.enhancer();assert.ok(next&&!next.stopped);assert.equal(next.fi,true);assert.equal(next.sr,false);assert.equal(next.video,env.video());};
  await enter();
  assert.equal(gpu.devices[0].destroyed,true);
  assert.equal(canvas(env),null);
  click('original');await later();
  assert.equal(screen.exits,1);
  assert.equal(d.fullscreenElement,null);
  restored();
  // The window leaves fullscreen without the page leaving it first.
  await enter();
  w.BiliSpace.setFullscreen(false);await later();
  assert.equal(env.pressed('original'),'false');
  assert.equal(screen.exits,2);
  restored();
  // Bilibili replaces the <video> while the view is on.
  await enter();
  env.video().replaceWith(env.fake(d.createElement('video')));
  w.mountPlayerTools();
  assert.equal(env.pressed('original'),'false');
  restored();
  assert.equal(w.BiliSpace.state.prefs.fiMode,'rife');
});

test('turning enhancement on leaves original size; turning it off keeps it',async t=>{
  const env=setup(t),{w,d,click}=env;
  installGpu(w);
  click('original');await later();
  w.BiliSpace.update({srMode:'off'});
  assert.equal(env.pressed('original'),'true');
  w.BiliSpace.update({fiMode:'rife'});
  assert.equal(env.pressed('original'),'false');
  assert.equal(d.getElementById('bs-original-view'),null);
  assert.equal(w.BiliSpace.enhancer()?.stopped,false);
  // Still fullscreen: only the presentation changed.
  assert.ok(d.fullscreenElement);
});

test('the enhancer waits for the start of playback and compiles its pipelines asynchronously',async t=>{
  const env=setup(t),{w,media,idle,frame}=env;
  const gpu=installGpu(w);
  media.readyState=0;media.position=0;
  const timers=[],timeout=w.setTimeout.bind(w);
  w.setTimeout=(fn,ms,...args)=>{timers.push({fn,ms});return timeout(fn,ms,...args);};
  w.BiliSpace.update({fiMode:'rife'});
  await later();
  assert.equal(gpu.adapters,0);
  // First frame: about a second for the player, then an idle moment, before any device or compile.
  media.readyState=4;media.position=.02;timers.length=0;frame(.02);
  const settle=timers.find(timer=>timer.ms===1000);
  assert.ok(settle);
  assert.equal(gpu.adapters,0);assert.equal(idle.length,0);
  settle.fn();
  assert.equal(idle.length,1);assert.equal(idle[0].options.timeout,1000);
  assert.equal(gpu.adapters,0);
  env.flushIdle();await later();
  assert.equal(gpu.adapters,1);
  assert.equal(gpu.sync,0);
  assert.equal(gpu.async,3);
});

test('the native video stays on screen until a confirmed frame is drawn on the canvas',async t=>{
  const env=setup(t),{w,frame}=env;
  const gpu=installGpu(w),video=env.video();
  video.style.opacity='0.9';
  await startEnhancer(env);
  assert.equal(gpu.async,3);
  assert.equal(canvas(env).style.visibility,'hidden');
  assert.equal(video.style.opacity,'0.9');
  gpu.hold=true;
  frame(10);
  // Drawn, but the device has not confirmed the new textures yet.
  assert.equal(gpu.draws,1);
  assert.equal(canvas(env).style.visibility,'hidden');
  assert.equal(video.style.opacity,'0.9');
  await later();
  assert.equal(video.style.opacity,'0.9');
  gpu.held.splice(0).forEach(release=>release());
  await later();
  // Confirmed: the next draw covers the video in the same task.
  assert.equal(gpu.draws,2);
  assert.equal(canvas(env).style.visibility,'visible');
  assert.equal(video.style.opacity,'0');
  // A new source size uncovers the native video until the rebuilt canvas is confirmed again.
  frame(10+1/60);
  env.resize(1280,720);frame(10+2/60);
  assert.equal(canvas(env).style.visibility,'hidden');
  assert.equal(video.style.opacity,'0.9');
  gpu.held.splice(0).forEach(release=>release());
  await later();
  assert.equal(canvas(env).style.visibility,'visible');
  assert.equal(video.style.opacity,'0');
  // Another source in the same element: the native video is back at once, then the enhancer starts over.
  env.fire('emptied');
  assert.equal(video.style.opacity,'0.9');
  assert.equal(canvas(env).style.visibility,'hidden');
  await later();
  assert.equal(gpu.devices[0].destroyed,true);
  assert.equal(env.d.querySelectorAll('.bs-gpu-canvas').length,1);
  assert.equal(canvas(env).style.visibility,'hidden');
  assert.equal(w.BiliSpace.enhancer().stopped,false);
});

test('a lost device, an uncaptured error or a failing frame callback hands the picture back once',async t=>{
  const env=setup(t),{w,frame}=env;
  const gpu=installGpu(w),video=env.video();
  const shown=async()=>{const enhancer=await startEnhancer(env);frame(20);await later();assert.equal(video.style.opacity,'0');return enhancer;};
  const restored=()=>{assert.equal(canvas(env),null);assert.equal(video.style.opacity,'');assert.equal(w.BiliSpace.enhancer().stopped,true);};
  await shown();
  gpu.devices.at(-1).lose({message:'GPU hung',reason:'unknown'});await later();
  restored();
  assert.equal(failures(env),1);
  assert.match(env.toast(),/已恢复原生播放：显卡已重置：GPU hung/);
  // Errors after the hand-back are not reported again.
  const late=new w.Event('uncapturederror',{cancelable:true});late.error={message:'late'};gpu.devices.at(-1).dispatchEvent(late);
  assert.equal(failures(env),1);
  w.BiliSpace.update({fiMode:'off'});
  await shown();
  const error=new w.Event('uncapturederror',{cancelable:true});error.error={message:'Out of memory'};gpu.devices.at(-1).dispatchEvent(error);
  restored();
  assert.equal(error.defaultPrevented,true);
  assert.equal(failures(env),2);
  w.BiliSpace.update({fiMode:'off'});
  await shown();
  gpu.textureError=new Error('canvas context lost');frame(20+1/60);
  restored();
  assert.equal(failures(env),3);
  // Frame generation draws from the display loop; an exception there hands the picture back too.
  gpu.textureError=null;w.BiliSpace.update({fiMode:'off'});
  w.BiliSpace.update({fiMode:'rife',fiFps:120});await later();env.flushIdle();await later();
  frame(30);await later();frame(30+1/60);
  assert.equal(w.BiliSpace.enhancer().interpolating,true);
  gpu.textureError=new Error('device removed');
  await later(80);
  restored();
  assert.equal(failures(env),4);
});

test('an error in the first frame never hides the native video',async t=>{
  const env=setup(t),{w,frame}=env;
  const gpu=installGpu(w),video=env.video(),seen=[];
  new w.MutationObserver(()=>seen.push(video.style.opacity)).observe(video,{attributes:true,attributeFilter:['style']});
  await startEnhancer(env);
  gpu.scopeErrors.push({message:'Validation error: texture too large'});
  frame(5);await later();
  assert.equal(canvas(env),null);
  assert.equal(video.style.opacity,'');
  assert.equal(seen.includes('0'),false);
  assert.equal(failures(env),1);
});

test('enhanced output is reported only while the enhancer canvas is on screen',async t=>{
  const env=setup(t),{w,media,click,tick,frame}=env;
  const gpu=installGpu(w);
  await startEnhancer(env);
  click('stats');
  assert.equal(env.row('增强输出'),'原生画面');
  frame(10);await later();
  tick();
  assert.notEqual(env.row('增强输出'),'原生画面');
  media.paused=true;tick();
  assert.equal(env.row('增强输出'),'已暂停');
  const error=new w.Event('uncapturederror',{cancelable:true});error.error={message:'test'};gpu.devices.at(-1).dispatchEvent(error);
  media.paused=false;tick();
  assert.equal(env.row('增强输出'),'原生画面');
});

test('native-size and frame interpolation preserve real 1080p frames',()=>{
  const source=require('node:fs').readFileSync('assets/enhance.js','utf8');
  const start=source.indexOf('class VideoEnhancer {');
  const end=source.indexOf('function updateStatus()',start);
  const context={PREFS:{fiFps:120,srMode:'quality',srScale:2},devicePixelRatio:1,
    requestAnimationFrame(){},document:{hidden:false}};
  const library=require('node:vm').runInNewContext(source.slice(start,end)+';VideoEnhancer.prototype',context);
  const video={videoWidth:1920,videoHeight:1080,playbackRate:1,getBoundingClientRect:()=>({width:1920,height:1080})};
  assert.equal(library.plan.call({sr:true,video}).upscale,false);
  video.videoWidth=1280;video.videoHeight=720;
  const up=library.plan.call({sr:true,video});
  assert.equal(up.upscale,true);assert.equal(up.outW,1920);assert.equal(up.outH,1080);
  const output=[];
  const frame={video,current:2,slots:[0,1/60,2/60].map(media=>({media})),history:3,interpolating:true,
    clockOffset:-.001,present(phase){output.push(phase)}};
  for(const t of [26,34.34,42.68,51.02])library.onDisplay.call(frame,t);
  assert.ok(output.some(t=>t===0||t===1));
  assert.ok(output.includes(.5));
});

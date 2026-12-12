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
  // 30 fps: frames are generated whether the page's display runs at 60 Hz or has not been measured yet.
  frame(30);await later();frame(30+1/30);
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

test('a frame-generation cap above the refresh rate shows a source at the refresh rate as it is',async t=>{
  const env=setup(t),{w,frame}=env;
  installGpu(w);
  await startEnhancer(env,{fiMode:'rife',fiFps:120});
  // The display loop measures the screen first (jsdom draws at 60 Hz): 60 fps content has no room for generated frames.
  await later(250);
  frame(30);frame(30+1/60);frame(30+2/60);
  assert.equal(w.BiliSpace.enhancer().interpolating,false);
  // 24 fps content on the same screen still gets generated frames.
  frame(30+2/60+1/24);
  assert.equal(w.BiliSpace.enhancer().interpolating,true);
});

test('frame generation takes the player\'s new clock after a pause, a stall or a speed change',async t=>{
  const env=setup(t),{w,media,fire}=env;
  installGpu(w);
  await startEnhancer(env,{fiMode:'rife',fiFps:120});
  const video=env.video(),e=()=>w.BiliSpace.enhancer();
  let rate=1,position=10,shown=5000;Object.defineProperty(video,'playbackRate',{configurable:true,get:()=>rate});
  // Delivers the next 24 fps frame at a display time the test keeps (ms) and returns the clock offset it carries: media time
  // minus display time × rate. Generated frames are placed by that offset.
  const next=()=>{const offset=position-shown*rate/1000;for(const cb of media.frames.splice(0))cb?.(shown,{mediaTime:position,expectedDisplayTime:shown});
    position+=1/24;shown+=1000/24/rate;return offset;};
  const holds=(offset,label)=>assert.ok(Math.abs(e().clockOffset-offset)<1e-9,`${label}: offset ${e().clockOffset} instead of ${offset}`);
  let offset;for(let i=0;i<6;i++)offset=next();
  holds(offset,'playing');
  // Ten seconds of pause. The old offset used to be eased toward the new one by 8% a frame: about three seconds with every
  // generated frame clamped to the newest real one.
  media.paused=true;fire('pause');shown+=10000;media.paused=false;fire('play');
  holds(next(),'after a pause');
  next();assert.equal(e().interpolating,true);assert.equal(e().history,2);
  // A seek while paused delivers a frame timed against the stopped clock; playing on starts afresh again.
  media.paused=true;fire('pause');position+=30;next();shown+=10000;media.paused=false;fire('play');
  holds(next(),'after a seek while paused');
  // A stall moves the clocks apart like a pause, without one.
  fire('waiting');shown+=2000;fire('playing');
  holds(next(),'after a stall');
  // Holding → for 3× and letting go: the offset moves by the display time × the change in speed.
  for(const speed of [3,1]){rate=speed;fire('ratechange');holds(next(),`at ${speed}×`);}
  assert.equal(e().stopped,false);
});

test('a mouse click leaves no focus in the 超分 control, so its menu closes when the pointer leaves',t=>{
  const env=setup(t),{w,d}=env;
  installGpu(w);
  const control=d.querySelector('.bs-sr-ctrl'),style=d.getElementById('bs-fi-ctrl-style').textContent;
  // A mouse press focuses the control (it has a tab stop) or the button under it. The menu opens for hover and for keyboard
  // focus only.
  assert.doesNotMatch(style,/focus-within/);
  assert.match(style,/\.bs-sr-ctrl:focus-visible \.bs-fi-menu\{display:block\}/);
  const click=(target,detail)=>target.dispatchEvent(new w.MouseEvent('click',{bubbles:true,cancelable:true,detail}));
  for(const target of [d.querySelector('[data-bs-view="stats"]'),d.querySelector('[data-bs-view="original"]'),control.querySelector('[data-sr-model="general"]'),control.querySelector('.bs-fi-ctrl-text')]){
    (target.closest('button')||control).focus();
    click(target,1);
    assert.equal(control.contains(d.activeElement),false,target.textContent);
  }
  // Enter or Space on a focused item clicks with detail 0: focus stays for the next Tab.
  const stats=d.querySelector('[data-bs-view="stats"]');
  stats.focus();click(stats,0);
  assert.equal(d.activeElement,stats);
});

test('a mouse click leaves no focus in the 补帧 control, so Space does not switch frame generation again',t=>{
  const env=setup(t),{w,d}=env;
  installGpu(w);
  const control=d.querySelector('.bs-fi-ctrl:not(.bs-sr-ctrl)'),prefs=()=>w.BiliSpace.state.prefs;
  const click=(target,detail)=>target.dispatchEvent(new w.MouseEvent('click',{bubbles:true,cancelable:true,detail}));
  const key=(target,name)=>target.dispatchEvent(new w.KeyboardEvent('keydown',{key:name,bubbles:true,cancelable:true}));
  // A mouse press focuses the control (it has a tab stop); the click lets it go, so Space reaches the page.
  for(const target of [control.querySelector('[data-fi-fps="120"]'),control.querySelector('[data-fi=toggle]'),control.querySelector('.bs-fi-ctrl-text')]){
    control.focus();click(target,1);
    assert.equal(control.contains(d.activeElement),false,target.textContent);
    const mode=prefs().fiMode;key(d.activeElement,' ');
    assert.equal(prefs().fiMode,mode,target.textContent);
  }
  // The keyboard still switches it and keeps focus for the next Tab.
  control.focus();const mode=prefs().fiMode;key(control,'Enter');
  assert.notEqual(prefs().fiMode,mode);
  assert.equal(d.activeElement,control);
  click(control,0);
  assert.equal(d.activeElement,control);
});

// VideoEnhancer.prototype on its own, as the page defines it.
function enhancerLibrary(prefs){
  const source=require('node:fs').readFileSync('assets/enhance.js','utf8');
  const start=source.indexOf('class VideoEnhancer {'),end=source.indexOf('function updateStatus()',start);
  const context={PREFS:{fiFps:60,srMode:'quality',srScale:2,...prefs},devicePixelRatio:1,requestAnimationFrame(){},document:{hidden:false}};
  return require('node:vm').runInNewContext(source.slice(start,end)+';VideoEnhancer.prototype',context);
}

test('native size keeps 1080p sources as they are and upscales smaller ones to the player',()=>{
  const library=enhancerLibrary({fiFps:120});
  const video={videoWidth:1920,videoHeight:1080,playbackRate:1,getBoundingClientRect:()=>({width:1920,height:1080})};
  assert.equal(library.plan.call({sr:true,video}).upscale,false);
  video.videoWidth=1280;video.videoHeight=720;
  const up=library.plan.call({sr:true,video});
  assert.equal(up.upscale,true);assert.equal(up.outW,1920);assert.equal(up.outH,1080);
});

// Runs frame generation for `seconds` on a display refreshing at `hz` with a `fps` source, delivering source frames into the
// three slots as onFrame does (the player's clock is media = display time × rate + offset). `clock` turns a refresh's true
// time into the timestamp the page is given, `stamp` a frame's true media time into the one the player reports. Returns
// each drawn output after the first half second: its phase, its position in source frames, the exact position its display
// time asks for, the lattice in use and the page time it was drawn at.
function cadence({fps,hz,cap,rate=1,offset=0,seconds=4,clock=now=>now,stamp=media=>media}){
  const library=enhancerLibrary({fiFps:cap}),frame=1/fps,refresh=1000/hz,out=[];
  const e=Object.assign(Object.create(library),{video:{playbackRate:rate,paused:false},current:-1,slots:[{},{},{}],history:0,interpolating:true,clockOffset:offset,
    present(phase,pair){const b=this.slots[pair],a=this.slots[(pair+2)%3];out.push({phase,at:(a.media+phase*(b.media-a.media))/frame,exact:this.exact,real:phase===0||phase===1,lattice:this.lattice,time:this.lastPresent});},
    fail(message){throw Error(message);}});
  let next=0;
  for(let k=0;k*refresh<seconds*1000;k++){
    const now=1000+k*refresh,media=now*rate/1000+offset;
    for(;next*frame<=media;next++){
      const time=stamp(next*frame);
      if(e.current>=0){(e.sourceGaps||(e.sourceGaps=[])).push(time-e.slots[e.current].media);if(e.sourceGaps.length>30)e.sourceGaps.shift();}
      e.current=e.current<0?0:(e.current+1)%3;e.slots[e.current]={media:time};e.history=Math.min(3,e.history+1);
    }
    e.exact=media/frame-1.5;
    e.onDisplay(clock(now));
  }
  const settled=out.slice(Math.ceil(out.length/(seconds*2)));
  return {out:settled,steps:settled.slice(1).map((o,i)=>o.at-settled[i].at)};
}

test('frame generation advances evenly when a source frame is not a whole number of outputs',()=>{
  // 25 fps at 60 Hz is 2.4 outputs per frame; 25 or 30 fps at 120/144 is 4.8 or 5.76. A phase rounded to 1/round(ratio)
  // made steps of 1/2, 1/2, 1/2, 1/2, 0 (a repeated picture). Generated frames keep the exact time phase; only an output
  // within a tenth of a step of a real frame shows that frame.
  // [source fps, display Hz, cap, outputs per second] — a 60 cap on a 144 Hz display draws every other refresh.
  for(const [fps,hz,cap,rate] of [[25,60,60,60],[25,120,120,120],[30,144,144,144],[29.97,144,144,144],[25,144,144,144],[30,144,60,72],[25,60,144,60]]){
    const {out,steps}=cadence({fps,hz,cap,offset:.0123}),step=fps/rate,label=`${fps} fps at ${hz} Hz, cap ${cap}`;
    for(const s of steps)assert.ok(Math.abs(s-step)<step*.1+1e-9,`${label}: step ${s} instead of ${step}`);
    for(const o of out){
      if(o.real)assert.ok(Math.abs(o.at-o.exact)<step*.1,`${label}: real frame shown ${o.exact-o.at} frames off`);
      else assert.ok(Math.abs(o.at-o.exact)<1e-9,`${label}: generated frame at ${o.at} instead of ${o.exact}`);
    }
    assert.ok(out.some(o=>!o.real));
  }
});

test('frame generation keeps whole-number cadences on real frames without uneven steps',()=>{
  // 24 fps at 60 Hz is 5 outputs per 2 frames, 30 at 120 is 4 per frame, 60 at 120 is 2. The outputs keep one constant
  // shift (under half an output), so every few outputs one is exactly a real frame and the steps between them stay equal,
  // whatever fraction of an output the player's clock is offset by (24 fps at 120 used to round half-way phases both ways).
  const cases=[[24,60,60,5],[23.976,59.94,60,5],[30,120,120,4],[24,120,120,5],[60,120,120,2],[24,144,144,6],[24,60,120,5],[24,60,144,5]];
  for(const [fps,hz,cap,period] of cases)for(const offset of [0,.0021,.0083,.0125,.0205]){
    const {out,steps}=cadence({fps,hz,cap,offset}),step=(1000/hz)/(1000/fps),label=`${fps} fps at ${hz} Hz, cap ${cap}, offset ${offset}`;
    for(const s of steps)assert.ok(Math.abs(s-step)<1e-6,`${label}: step ${s} instead of ${step}`);
    for(const o of out)assert.ok(Math.abs(o.at-o.exact)<=step/2+1e-9,`${label}: drawn ${o.at-o.exact} frames from its time`);
    const real=out.flatMap((o,i)=>o.real?[i]:[]);
    assert.ok(real.length>=Math.floor(out.length/period)-1,`${label}: ${real.length} real frames in ${out.length} outputs`);
    assert.ok(real.slice(1).every((n,i)=>n-real[i]===period),`${label}: real frames every ${period} outputs`);
  }
  // 29.97 fps at 120 Hz is 4.004 outputs per frame: the lattice slips by one output every few seconds, as a display
  // showing it natively does, and is even in between.
  const {out,steps}=cadence({fps:29.97,hz:120,cap:120,offset:.004,seconds:12}),step=29.97/120;
  const uneven=steps.filter(s=>Math.abs(s-step)>.002);
  assert.ok(uneven.length<=2&&uneven.every(s=>Math.abs(s-step)<step+.002),`29.97 fps at 120 Hz: ${uneven}`);
  assert.ok(out.filter(o=>o.real).length>out.length/4-3);
});

// Page timestamps as Chromium gives them to a page that is not cross-origin isolated: coarsened to 0.1 ms with a random
// threshold inside each step. Callbacks also jitter by up to `jitter` ms either way. Deterministic for a seed.
function pageClock({jitter=.2,seed=1}={}){
  const random=()=>(seed=(seed*1103515245+12345)%2147483648)/2147483648,thresholds=new Map();
  return now=>{const us=Math.round((now+(random()*2-1)*jitter)*1000),step=Math.floor(us/100)*100;
    if(!thresholds.has(step))thresholds.set(step,step+Math.floor(random()*100));return (us>=thresholds.get(step)?step+100:step)/1000;};
}

test('frame generation holds whole-number cadences with coarse, jittery page timestamps',()=>{
  // A median of 15 raw spacings read 6.9 or 7.0 ms at 144 Hz and 8.3 or 8.4 ms at 120 Hz: 24 fps at 144 Hz was never on
  // its lattice (no real frame shown at all) and 60 fps at 120 Hz switched it on and off several times a second.
  // [source fps, display Hz, cap, outputs between real frames (the lattice)]
  const cases=[[30,60,60,2],[24,60,60,5],[23.976,59.94,60,5],[60,120,120,2],[30,120,120,4],[24,120,120,5],[24,144,144,6],
    [48,144,144,3],[24,144,60,3],[60,240,240,4],[30,240,240,8],[24,240,240,10],[24,240,144,5]];
  for(const [fps,hz,cap,period] of cases)for(const seed of [1,2]){
    const {out,steps}=cadence({fps,hz,cap,offset:.0021*seed,clock:pageClock({seed})}),label=`${fps} fps at ${hz} Hz, cap ${cap}, seed ${seed}`;
    assert.ok(out.every(o=>o.lattice===period),`${label}: off the lattice ${out.filter(o=>o.lattice!==period).length} times in ${out.length} outputs`);
    assert.ok(steps.every(s=>Math.abs(s-steps[0])<1e-6),`${label}: uneven steps ${[...new Set(steps.map(s=>s.toFixed(4)))]}`);
    const real=out.flatMap((o,i)=>o.real?[i]:[]);
    assert.ok(real.length>=Math.floor(out.length/period)-1,`${label}: ${real.length} real frames in ${out.length} outputs`);
    assert.ok(real.slice(1).every((n,i)=>n-real[i]===period),`${label}: real frames every ${period} outputs`);
  }
  // Media times in whole milliseconds (24 fps as 42, 41, 42 ms) have a median 0.8% long.
  for(const [fps,hz,period] of [[24,120,5],[24,144,6],[30,120,4],[60,240,4]]){
    const {out}=cadence({fps,hz,cap:hz,offset:.0063,clock:pageClock(),stamp:t=>Math.round(t*1000)/1000});
    assert.ok(out.every(o=>o.lattice===period),`${fps} fps at ${hz} Hz with whole-millisecond media times`);
  }
  // Ratios 1–2% off a whole-number cadence are not one: on a lattice they would slip an output several times a second.
  for(const [fps,hz] of [[25,240],[24,165],[25,165],[24,170]]){
    const {out}=cadence({fps,hz,cap:240,offset:.0063,clock:pageClock()});
    assert.ok(out.every(o=>!o.lattice),`${fps} fps at ${hz} Hz is not a whole-number cadence`);
  }
});

test('frame generation draws after the refreshes it plans for when the display runs at 1.25 times the cap',()=>{
  // 75 Hz with the 60 cap (150 with 120, 180 with 144, 300 with 240) plans one output per refresh, but the cap rule waited
  // 0.8 of the cap's interval, exactly one refresh: outputs came after one or two refreshes at random.
  // [display Hz, cap, refreshes between outputs]
  for(const [hz,cap,every] of [[75,60,1],[150,120,1],[180,144,1],[300,240,1],[144,120,1],[120,60,2],[144,60,2],[240,144,2]])for(const clock of [undefined,pageClock()]){
    const {out,steps}=cadence({fps:30,hz,cap,offset:.0041,clock}),step=30*every/hz,label=`${hz} Hz, cap ${cap}${clock?', page clock':''}`;
    const gaps=out.slice(1).map((o,i)=>Math.round((o.time-out[i].time)*hz/1000));
    assert.ok(gaps.every(g=>g===every),`${label}: drawn after ${[...new Set(gaps)]} refreshes`);
    if(!clock)assert.ok(steps.every(s=>Math.abs(s-step)<step*.1+1e-9),`${label}: steps of ${[...new Set(steps.map(s=>s.toFixed(3)))]} frames instead of ${step}`);
  }
});

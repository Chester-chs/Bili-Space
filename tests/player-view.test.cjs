const {test}=require('node:test');
const assert=require('node:assert/strict');
const {app}=require('./ui-harness.cjs');

function setup(t){
  const a=app({url:'https://www.bilibili.com/video/BV1cjHK6GEJE/',runtime:{platform:'windows'},
    html:'<body><div id="bilibili-player"><div class="bpx-player-container"><div class="bpx-player-video-area"><div class="bpx-player-video-wrap"><video></video></div></div><div class="bpx-player-control-bottom-right"><div class="bpx-player-ctrl-quality"><span class="bpx-player-ctrl-quality-result">1080P 60帧</span></div></div></div></div></body>'});
  t.after(a.close);
  const {w}=a,d=w.document,video=d.querySelector('video'),box=d.querySelector('.bpx-player-container');
  let width=1920,height=1080,position=10,total=150,bytes=5000000,drops=3;
  Object.defineProperties(video,{
    videoWidth:{get:()=>width},videoHeight:{get:()=>height},currentTime:{get:()=>position},
    webkitVideoDecodedByteCount:{get:()=>bytes},buffered:{get:()=>({length:2,start:i=>i?9:0,end:i=>i?18:5})}
  });
  video.getVideoPlaybackQuality=()=>({totalVideoFrames:total,droppedVideoFrames:drops});
  let vw=1471,vh=766,fullscreen=null;
  Object.defineProperty(w,'devicePixelRatio',{value:1.1});
  Object.defineProperty(d,'fullscreenElement',{configurable:true,get:()=>fullscreen});
  video.getBoundingClientRect=()=>({x:0,y:0,width:vw/1.1,height:vh/1.1});
  const change=node=>{fullscreen=node;d.dispatchEvent(new w.Event('fullscreenchange'));};
  box.requestFullscreen=async()=>{vw=1920;vh=1080;change(box);};
  d.exitFullscreen=async()=>{vw=1471;vh=766;change(null);};
  const click=action=>d.querySelector('[data-bs-view="'+action+'"]').click();
  return {w,d,video,box,click,change,
    advance:()=>{position+=1;total+=60;drops+=2;bytes+=600000;},
    resize:(x,y)=>{width=x;height=y;video.dispatchEvent(new w.Event('resize'));}};
}

test('playback information is opt-in and measures the decoded stream and the visible area',t=>{
  const {w,d,click,advance}=setup(t);
  assert.equal(d.querySelector('.bs-video-info'),null);
  const tickers=new Map(),interval=w.setInterval.bind(w),cancel=w.clearInterval.bind(w);
  w.setInterval=(fn,ms,...args)=>{if(ms===1000){tickers.set(42,fn);return 42;}return interval(fn,ms,...args)};
  w.clearInterval=id=>{tickers.delete(id);cancel(id);};
  click('stats');
  const panel=d.querySelector('.bs-video-info');
  assert.match(panel.textContent,/1920 × 1080/);
  assert.match(panel.textContent,/1362 × 766/);
  assert.match(panel.textContent,/8\.0 s/);
  assert.doesNotMatch(panel.textContent,/60 fps/);
  advance();tickers.get(42)();
  assert.match(panel.textContent,/60 fps/);
  assert.match(panel.textContent,/4\.80 Mb\/s/);
  panel.querySelector('button').click();
  assert.equal(panel.isConnected,false);
  assert.equal(tickers.size,0);
});

test('original size uses source pixels, fits larger sources and restores the player on Escape',async t=>{
  const {w,d,video,box,click,change,resize}=setup(t);
  const saved=w.BiliSpace.state.prefs;
  resize(1280,720);
  click('original');
  await new Promise(resolve=>setTimeout(resolve,0));
  assert.equal(d.fullscreenElement,box);
  assert.ok(Math.abs(parseFloat(video.style.getPropertyValue('--bs-native-padding'))*1.1-320)<.01);
  resize(3840,2160);
  assert.equal(parseFloat(video.style.getPropertyValue('--bs-native-padding')),0);
  change(null);
  assert.equal(video.style.getPropertyValue('--bs-native-padding'),'');
  assert.deepEqual(w.BiliSpace.state.prefs,saved);
  assert.equal(d.querySelector('[data-bs-view="original"]').getAttribute('aria-pressed'),'false');
});

test('a rejected fullscreen request leaves the picture and account settings untouched',async t=>{
  const {video,box,click,d}=setup(t);
  box.requestFullscreen=()=>Promise.reject(new Error('not granted'));
  click('original');
  await new Promise(resolve=>setTimeout(resolve,0));
  assert.equal(video.style.getPropertyValue('--bs-native-padding'),'');
  assert.equal(d.querySelector('[data-bs-view="original"]').getAttribute('aria-pressed'),'false');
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

const test=require('node:test'),assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {app}=require('./ui-harness.cjs');
const tick=(ms=40)=>new Promise(r=>setTimeout(r,ms));
const room='https://live.bilibili.com/8242386';
const roomHtml='<body><div id="player-ctnr"><div id="fullscreen-container"><video></video></div></div><div id="aside-area-vm"></div></body>';
const source=()=>fs.readFileSync(path.join(__dirname,'..','assets','enhance.js'),'utf8').replace(/\r\n/g,'\n');
// 直播间的网页全屏不经过 .bpx-player-container：页面给 body 加 player-full-win，把 #fullscreen-container 和聊天栏钉到窗口最上面。
const signals=a=>a.messages.filter(m=>m.type==='web-fullscreen').map(m=>m.on);
for(const [label,runtime] of [['Windows content view under the native header',{chromeHost:true,platform:'windows'}],['single view',{chromeHost:false,platform:'windows'}]]){
  test(`a live room entering its web fullscreen tells the host and marks the page (${label})`,async()=>{
    const a=app({url:room,runtime,config:{onboardingSeen:true},html:roomHtml});
    try{
      const {document}=a.w;
      assert.deepEqual(signals(a),[]);assert.equal(document.documentElement.dataset.bsWebfull,'false');
      document.body.classList.add('player-full-win','over-hidden');await tick();
      assert.deepEqual(signals(a),[true]);assert.equal(document.documentElement.dataset.bsWebfull,'true');
      document.body.classList.add('something-else');await tick();
      assert.deepEqual(signals(a),[true],'unrelated class changes do not repeat the signal');
      document.body.classList.remove('player-full-win','over-hidden');await tick();
      assert.deepEqual(signals(a),[true,false]);assert.equal(document.documentElement.dataset.bsWebfull,'false');
    }finally{a.close();}
  });
}
test('real fullscreen of a live room is not treated as web fullscreen',async()=>{
  const a=app({url:room,runtime:{chromeHost:true,platform:'windows'},config:{onboardingSeen:true},html:roomHtml});
  try{
    const {document}=a.w;let fullscreenElement=null;Object.defineProperty(document,'fullscreenElement',{get:()=>fullscreenElement});
    fullscreenElement=document.querySelector('#fullscreen-container');document.body.classList.add('player-full-win');document.dispatchEvent(new a.w.Event('fullscreenchange'));await tick();
    assert.deepEqual(signals(a),[true]);
    assert.equal(document.documentElement.dataset.bsWebfull,'false');
    fullscreenElement=null;document.dispatchEvent(new a.w.Event('fullscreenchange'));await tick();
    assert.equal(document.documentElement.dataset.bsWebfull,'true');
  }finally{a.close();}
});
test('the same class on another site means nothing',async()=>{
  const a=app({url:'https://www.bilibili.com/video/BV1xx411c7mD/',runtime:{chromeHost:true,platform:'windows'},config:{onboardingSeen:true},html:'<body><div class="bpx-player-container" data-screen="normal"></div></body>'});
  try{
    const {document}=a.w;document.body.classList.add('player-full-win');await tick();
    assert.deepEqual(signals(a),[]);assert.equal(document.documentElement.dataset.bsWebfull,'false');
  }finally{a.close();}
});
test('the live web fullscreen layout starts below the header, except while the header is tucked away',()=>{
  const src=source();
  assert.match(src,/(^|\n)html\[data-bs-webfull=true\]:not\(\[data-bs-full=true\]\):not\(\[data-bs-immersive=true\]\) body\.player-full-win :is\(#fullscreen-container,#aside-area-vm\)\{top:var\(--bs-header-height,68px\)!important;height:calc\(100vh - var\(--bs-header-height,68px\)\)!important\}(\n|$)/);
  // 沉浸状态写到文档上，上面那条才能在顶栏收起时让开
  assert.match(src,/native\('immersive',\{on\}\);setData\(document\.documentElement,'bsImmersive',String\(on\)\)/);
  assert.match(src,/native\('immersive',\{on:false\}\);setData\(document\.documentElement,'bsImmersive','false'\)/);
  // 直播播放器和视频播放器一样，不算看大图，不然收起聊天栏后顶栏会被收起、播放器跳上去
  assert.match(src,/!e\.closest\?\.\('\.bpx-player-container,#fullscreen-container,#bs-swipe'\)/);
});

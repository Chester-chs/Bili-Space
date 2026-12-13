const test=require('node:test');
const assert=require('node:assert/strict');
const {readFileSync}=require('node:fs');
const {JSDOM}=require('jsdom');

const enhance=readFileSync('assets/enhance.js','utf8');
const captcha=enhance.slice(enhance.indexOf('const CAPTCHA_SELECTOR='),enhance.indexOf('function installZoomWheel(){'));
const flush=async()=>{await Promise.resolve();await Promise.resolve();};

function loginFixture(){
 const dom=new JSDOM('<body><main id="underlay"></main><div id="header"></div></body>',{runScripts:'outside-only',pretendToBeVisual:true});
 const {window:w}=dom,{document:d}=w;
 const shadow=d.querySelector('#header').attachShadow({mode:'open'});
 shadow.innerHTML='<header id="chrome"><button class="account"></button></header><div id="account-card"><div class="account-card-head"><span class="account-name"></span></div></div>';
 const messages=[],notifications=[],timeouts=new Map();
 let sdk,refreshes=0,nextTimeout=0;
 const setTimeout=w.setTimeout.bind(w),clearTimeout=w.clearTimeout.bind(w);
 w.setTimeout=(fn,ms)=>{if(ms!==20000)return setTimeout(fn,ms);const id=--nextTimeout;timeouts.set(id,fn);return id;};
 w.clearTimeout=id=>{if(id<0)timeouts.delete(id);else clearTimeout(id);};
 w.MiniLogin=class {
  constructor({el}){sdk=this;this.mount=d.querySelector(el);this.listeners=new Map();}
  addEventListener(type,fn){this.listeners.set(type,fn);}
  showComponent(){this.mask=d.createElement('div');this.mask.className='bili-mini-mask';this.mask.innerHTML='<button class="bili-mini-close-icon">关闭</button>';this.mount.append(this.mask);}
  closeComponent(){this.listeners.get('cancel')?.();this.mask?.remove();}
  complete(){this.listeners.get('success')();this.mask.remove();}
 };
 const makeRoute=w.eval(`({shadow,native})=>{
   const CHROME_VIEW=true,webFullscreen=false,immersive=false,swipeTucked=false;
   let chromeLayoutKey='',chromeLayoutFrame;
   const $=(q,root)=>root.querySelector(q),$$=(q,root)=>root.querySelectorAll(q);
   ${captcha}
   return {isCaptchaVisible:foreignCaptchaVisible,reportChromeLayout};
  }`);
 const native=(type,payload)=>messages.push({type,...payload});
 const route=makeRoute({shadow,native});
 w.eval(readFileSync('assets/accounts50.js','utf8'));
 const controller=w.installBiliAccounts({shadow,native,hideAccountCard(){},refreshAccount(){refreshes++;},toast(text){notifications.push(text);},isCaptchaVisible:route.isCaptchaVisible});
 const rect=(el,left,width)=>{el.getBoundingClientRect=()=>({left,top:100,right:left+width,bottom:200,width,height:100});return el;};
 const layout=async()=>{route.reportChromeLayout();await new Promise(resolve=>w.requestAnimationFrame(resolve));return messages.filter(m=>m.type==='chrome-layout').at(-1);};
 const overlay=()=>{const el=rect(d.createElement('div'),0,800);el.className='toast__mask';el.innerHTML='<div><i class="toast__img_loading"></i></div>';d.body.append(el);return el;};
 const point=el=>el.dispatchEvent(new w.MouseEvent('pointerdown',{bubbles:true,composed:true}));
 return {w,d,controller,messages,notifications,timeouts,panel:d.querySelector('#bili-space-login-mount'),layout,overlay,point,rect,get sdk(){return sdk;},get refreshes(){return refreshes;}};
}

test('a portalled CAPTCHA keeps the phone login open and captures native input only while visible',async()=>{
 const f=loginFixture();try{
  await f.controller.openLogin();
  const wrapper=f.d.createElement('div');
  wrapper.innerHTML='<div class="geetest_panel"><button>验证码</button></div>';
  f.rect(wrapper.firstElementChild,100,250);
  f.d.body.append(wrapper);
  assert.equal((await f.layout()).modal,true);
  f.point(wrapper.querySelector('button'));
  assert.equal(f.panel.hidden,false);
  wrapper.style.opacity='0';
  assert.equal((await f.layout()).modal,false);
  f.point(f.d.querySelector('#underlay'));
  assert.equal(f.panel.hidden,true);
 }finally{f.w.dispatchEvent(new f.w.Event('pagehide'));f.w.close();}
});

test('login completion waits for confirmed account state and dismisses the independent loading mask',async()=>{
 const f=loginFixture();try{
  await f.controller.openLogin();
  const overlay=f.overlay();
  await flush();
  assert.equal(overlay.dataset.bsLoginProgress,'active');
  assert.deepEqual(Array.from((await f.layout()).rects),[]);
  f.sdk.complete();
  await flush();
  assert.equal(f.refreshes,1);
  assert.equal(f.panel.hasAttribute('data-bs-login-completing'),true);
  f.controller.setProfile({mid:7,uname:'测试账号'});
  f.controller.accept({event:'saved'});
  assert.equal(f.panel.hidden,true);
  assert.equal(overlay.dataset.bsLoginProgress,'dismissed');
  assert.equal(f.timeouts.size,0);
  assert(f.messages.some(m=>m.type==='window'&&m.action==='reload'));
 }finally{f.w.dispatchEvent(new f.w.Event('pagehide'));f.w.close();}
});

test('adding an account survives the SDK success event and waits for native confirmation',async()=>{
 const f=loginFixture();try{
  f.controller.accept({event:'login-add'});
  await flush();
  f.sdk.complete();
  assert.equal(f.controller.isAdding(),true);
  f.controller.acceptLoginProfile({isLogin:true,mid:8,uname:'第二个账号'});
  assert(f.messages.some(m=>m.type==='accounts'&&m.action==='remember'&&m.profile.mid==='8'));
  f.controller.accept({event:'added'});
  assert.equal(f.panel.hidden,true);
  assert.equal(f.timeouts.size,0);
  assert(!f.messages.some(m=>m.type==='accounts'&&m.action==='cancel-add'));
 }finally{f.w.dispatchEvent(new f.w.Event('pagehide'));f.w.close();}
});

test('a stalled login times out and a late loading mask after cancellation stays dismissed',async()=>{
 const f=loginFixture();try{
  await f.controller.openLogin();
  const overlay=f.overlay();
  await flush();
  assert.equal(f.timeouts.size,1);
  f.timeouts.values().next().value();
  assert.equal(f.panel.hidden,true);
  assert.equal(overlay.dataset.bsLoginProgress,'dismissed');
  assert.deepEqual(f.notifications,['登录失败，请重试']);
  overlay.remove();
  await flush();
  await f.controller.openLogin();
  f.sdk.closeComponent();
  const late=f.overlay();
  await flush();
  assert.equal(f.panel.hidden,true);
  assert.equal(late.dataset.bsLoginProgress,'dismissed');
 }finally{f.w.dispatchEvent(new f.w.Event('pagehide'));f.w.close();}
});

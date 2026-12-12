const test=require('node:test'),assert=require('node:assert/strict');const {app}=require('./ui-harness.cjs');
test('centered vector chevron and persisted category whitelist leave no hidden-link placeholders',()=>{const a=app(),s=a.w.document.querySelector('#bili-space-root').shadowRoot;assert(s.querySelector('.back svg'));a.w.BiliSpace.update({categorySelection:[0,2,5]});assert.deepEqual([...s.querySelectorAll('#header-categories a:not([hidden])')].map(a=>a.textContent),['番剧','漫画','游戏']);s.querySelector('[data-tab=categories]').click();let choice=s.querySelector('[data-category="2"]');choice.checked=false;choice.dispatchEvent(new a.w.Event('input',{bubbles:true}));assert.deepEqual([...a.w.BiliSpace.state.prefs.categorySelection],[0,5]);a.w.BiliSpace.update({categorySelection:[]});assert.equal(s.querySelectorAll('#header-categories a:not([hidden])').length,0);a.close();});
test('proxy UI is explicit opt-in, never enables a public node on mount',()=>{const a=app(),s=a.w.document.querySelector('#bili-space-root').shadowRoot;assert(!a.messages.some(m=>m.type==='proxy'));s.querySelector('[data-tab=network]').click();assert.equal(s.querySelector('#proxy-switch').checked,false);const sw=s.querySelector('#proxy-switch');sw.checked=false;sw.dispatchEvent(new a.w.Event('input',{bubbles:true}));assert(a.messages.some(m=>m.type==='proxy'&&m.action==='disable'));a.close();});
test('BTR persisted settings cannot re-enable the launcher but keep engine fields',async()=>{const a=app();a.w.localStorage.setItem('BTR_Userscript.sync',JSON.stringify({enabled:true,floatingButton:true}));a.w.eval('const GM_INITIAL={};\n'+require('fs').readFileSync('assets/bridge.js','utf8')+'\nwindow.testGM=GM;');assert.equal(JSON.parse(a.w.localStorage.getItem('BTR_Userscript.sync')).floatingButton,false);const result=await a.w.testGM.setValue('sync',JSON.stringify({enabled:true,floatingButton:true,concurrency:8})).then(()=>a.w.testGM.getValue('sync'));assert.deepEqual(JSON.parse(result),{enabled:true,floatingButton:false,concurrency:8});a.close();});

test('Windows scrolls natively by default and releases a pending animation when inertia is turned off',t=>{
 const a=app({reduceMotion:false,runtime:{platform:'windows'}});t.after(a.close);
 const w=a.w,d=w.document,el=d.createElement('div');el.style.overflowY='auto';d.body.append(el);
 Object.defineProperty(el,'scrollHeight',{value:1000});Object.defineProperty(el,'clientHeight',{value:100});el.scrollTo=({top})=>el.scrollTop=top;
 const wheel=(extra={})=>{const e=new w.WheelEvent('wheel',{deltaY:96,bubbles:true,cancelable:true,...extra});el.dispatchEvent(e);return e.defaultPrevented};
 assert.equal(wheel(),false);
 const shadow=d.querySelector('#bili-space-root').shadowRoot;
 const option=shadow.querySelector('#pref-wheelInertia');
 assert.equal(option.checked,false);
 option.click();
 assert.ok(a.messages.some(m=>m.type==='config'&&m.value.wheelInertia===true));
 assert.equal(wheel({shiftKey:true}),false);
 assert.equal(wheel({deltaY:12}),false);
 const canceled=new Set();
 w.requestAnimationFrame=()=>763;w.cancelAnimationFrame=id=>canceled.add(id);
 assert.equal(wheel(),true);
 w.BiliSpace.acceptConfig({wheelInertia:false});
 assert.ok(canceled.has(763));
 assert.equal(wheel(),false);
});

test('wheel inertia keeps header Ctrl+wheel zoom independent, needs no Ctrl key event, and stays off on macOS',t=>{
 const win=app({url:'https://www.bilibili.com/__bili_space_chrome__',html:'<!doctype html><html><body></body></html>',runtime:{platform:'windows',chromeHost:true},config:{onboardingSeen:true,languageChosen:true,wheelInertia:true},reduceMotion:false});
 t.after(win.close);
 const {w}=win,d=w.document,el=d.createElement('div');el.style.overflowY='auto';d.body.append(el);
 Object.defineProperty(el,'scrollHeight',{value:1000});Object.defineProperty(el,'clientHeight',{value:100});el.scrollTo=({top})=>el.scrollTop=top;
 let frames=0;w.requestAnimationFrame=()=>++frames;w.cancelAnimationFrame=()=>{};w.performance.now=()=>500;
 const wheel=(extra={})=>{const e=new w.WheelEvent('wheel',{deltaY:96,bubbles:true,cancelable:true,...extra});el.dispatchEvent(e);return e.defaultPrevented};
 // No keydown, keyup or pointerover first: Ctrl was held before the header had focus.
 assert.equal(wheel({ctrlKey:true}),true);
 assert.ok(win.messages.some(m=>m.type==='zoom-step'&&m.dir===-1));
 assert.equal(frames,0);
 assert.equal(wheel(),true);
 assert.equal(frames,1);
 const mac=app({runtime:{platform:'macos'},config:{wheelInertia:true},reduceMotion:false});
 t.after(mac.close);
 assert.equal(mac.w.document.querySelector('#bili-space-root').shadowRoot.querySelector('#pref-wheelInertia'),null);
 const plain=new mac.w.WheelEvent('wheel',{deltaY:96,bubbles:true,cancelable:true});mac.w.document.body.dispatchEvent(plain);
 assert.equal(plain.defaultPrevented,false);
});

test('Windows pages leave Ctrl+wheel to the host and never hold a blocking wheel listener',t=>{
 const blocking=[];
 const a=app({runtime:{platform:'windows',chromeHost:true},reduceMotion:false,before(w){
  for(const target of [w,w.document]){const add=target.addEventListener;target.addEventListener=function(type,fn,options){if(type==='wheel'&&!(options&&options.passive===true))blocking.push(options);return add.call(target,type,fn,options);};}
 }});
 t.after(a.close);
 const {w}=a,d=w.document,el=d.createElement('div');d.body.append(el);
 const wheel=(extra={})=>{const e=new w.WheelEvent('wheel',{deltaY:96,bubbles:true,cancelable:true,...extra});el.dispatchEvent(e);return e.defaultPrevented};
 assert.deepEqual(blocking,[]);
 assert.ok(a.messages.some(m=>m.type==='page-zoom'));
 // Ctrl held before the page loaded or while another view had focus: only the wheel reaches the page.
 assert.equal(wheel({ctrlKey:true}),false);
 d.dispatchEvent(new w.KeyboardEvent('keydown',{key:'Control',ctrlKey:true,bubbles:true}));
 el.dispatchEvent(new w.MouseEvent('pointerover',{ctrlKey:true,bubbles:true}));
 assert.equal(wheel({ctrlKey:true}),false);
 d.dispatchEvent(new w.KeyboardEvent('keyup',{key:'Control',bubbles:true}));
 assert.equal(wheel(),false);
 assert.deepEqual(blocking,[]);
 assert.ok(!a.messages.some(m=>m.type==='zoom-step'));
});

test('the host zooms Ctrl+wheel over a page itself and never passes it to the page',()=>{
 const fs=require('node:fs'),comp=fs.readFileSync('src/composition56.hpp','utf8'),main=fs.readFileSync('src/main.cpp','utf8');
 const forward=comp.slice(comp.indexOf('bool forwardMouse('),comp.indexOf('bool forwardPointer('));
 const intercept=forward.search(/if\(msg==WM_MOUSEWHEEL&&\(GET_KEYSTATE_WPARAM\(wp\)&MK_CONTROL\)&&target!=chromeController\)\{if\(!\(GET_KEYSTATE_WPARAM\(wp\)&MK_SHIFT\)\)zoomWheel\(GET_WHEEL_DELTA_WPARAM\(wp\)\);return true;\}/);
 assert.ok(intercept>0);
 assert.ok(intercept<forward.indexOf('send(target,'));
 assert.match(main,/void zoomWheel\(int delta\)\{[^}]*if\(!delta\|\|now-at<90\)return;\s*at=now;zoomStep\(delta>0\?1:-1\);/);
 assert.match(main,/void zoomStep\(int dir\)\{[\s\S]{0,600}if\(!dir\|\|!\(zoomBase>0\)\|\|full\|\|pip\|\|!activeTab\|\|!activeTab->controller\)return;/);
});

test('only the header view can step the zoom: a script on a bilibili page cannot zoom the window by posting zoom-step',()=>{
 const fs=require('node:fs'),main=fs.readFileSync('src/main.cpp','utf8'),header=fs.readFileSync('src/chrome56.hpp','utf8');
 // receive() handles every page view's messages: it keeps page-zoom but must not take zoom-step.
 const start=main.indexOf('void receive(ICoreWebView2WebMessageReceivedEventArgs* args){');
 assert.ok(start>0);
 const page=main.slice(start,main.indexOf('\n}\n',start));
 assert.match(page,/type=="page-zoom"\)\{if\(webview\)/);
 assert.match(page,/log\(std::string\("message rejected: "\)/);
 assert.doesNotMatch(page,/zoom-step|zoomStep\(/);
 // The header's own handler takes it before handing everything else to receive().
 const own=header.slice(header.indexOf('void receiveFromHeaderUnchecked(ICoreWebView2WebMessageReceivedEventArgs* args){'));
 const step=own.search(/if\(type=="zoom-step"\)\{zoomStep\(m\.value\("dir",0\)\);return;\}/);
 assert.ok(step>0);
 assert.ok(step<own.indexOf('receive(args);'));
});

test('short wheel inertia progresses, clamps and cancels; precision / reduced-motion remain native',()=>{
 const a=app({reduceMotion:false,config:{wheelInertia:true}}),w=a.w,d=w.document,el=d.createElement('div');el.style.overflowY='auto';d.body.append(el);
 Object.defineProperty(el,'scrollHeight',{value:1000});Object.defineProperty(el,'clientHeight',{value:100});el.scrollTop=0;el.scrollTo=({top})=>el.scrollTop=top;
 let next,clock=0;w.requestAnimationFrame=cb=>(next=cb,1);w.cancelAnimationFrame=()=>{next=null};w.performance.now=()=>clock;
 const wheel=dy=>{const e=new w.WheelEvent('wheel',{deltaY:dy,bubbles:true,cancelable:true});el.dispatchEvent(e);return e};
 assert.equal(wheel(120).defaultPrevented,true);next(30);const partial=el.scrollTop;assert(partial>0&&partial<120);
 // 每帧按经过的时间朝目标收拢：几百毫秒内到位，途中不会超过目标
 for(let t=46;t<=800&&next;t+=16){next(t);assert(el.scrollTop<=120);}assert.equal(el.scrollTop,120);
 wheel(120);d.dispatchEvent(new w.KeyboardEvent('keydown',{key:'PageDown',bubbles:true}));assert.equal(next,null);
 assert.equal(wheel(8).defaultPrevented,false);a.close();
 const b=app({reduceMotion:true,config:{wheelInertia:true}}),e=new b.w.WheelEvent('wheel',{deltaY:120,bubbles:true,cancelable:true});b.w.document.body.dispatchEvent(e);assert.equal(e.defaultPrevented,false);b.close();
});

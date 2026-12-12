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

test('wheel inertia keeps desktop zoom independent and remains unavailable on macOS',t=>{
 const win=app({runtime:{platform:'windows',chromeHost:true},reduceMotion:false});
 t.after(win.close);
 const {w}=win;
 w.performance.now=()=>500;
 const modified=new w.WheelEvent('wheel',{deltaY:96,ctrlKey:true,cancelable:true,bubbles:true});
 w.document.dispatchEvent(new w.KeyboardEvent('keydown',{key:'Control',ctrlKey:true,bubbles:true}));
 w.document.body.dispatchEvent(modified);
 w.document.dispatchEvent(new w.KeyboardEvent('keyup',{key:'Control',ctrlKey:false,bubbles:true}));
 assert.ok(win.messages.some(m=>m.type==='zoom-step'&&m.dir===-1));
 const mac=app({runtime:{platform:'macos'},config:{wheelInertia:true},reduceMotion:false});
 t.after(mac.close);
 assert.equal(mac.w.document.querySelector('#bili-space-root').shadowRoot.querySelector('#pref-wheelInertia'),null);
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

const test=require('node:test'),assert=require('node:assert/strict'),fs=require('fs');const {app}=require('./ui-harness.cjs');
test('video homepage uses filled television glyph',()=>{const a=app({url:'https://www.bilibili.com/video/BV1cjHK6GEJE',html:'<body><div class="left-container"></div></body>'});try{assert.ok(a.w.document.querySelector('#bili-space-video-home .bs-tv rect[fill="currentColor"]'));}finally{a.close();}});
test('closing has no animation: the window is hidden at once and the page keeps no close overlay',()=>{const js=require('node:fs').readFileSync('assets/enhance.js','utf8'),cpp=require('node:fs').readFileSync('src/main.cpp','utf8');assert.doesNotMatch(js,/beginClose|bs-close-animation/);assert.match(cpp,/closePending=true;GetWindowRect\(hwnd,&closeRect\);ShowWindow\(hwnd,SW_HIDE\);PostMessageW\(hwnd,WM_APP\+72,0,0\)/);});
test('startup motion has easing and reduced motion fallback',()=>{const html=fs.readFileSync('assets/startup.html','utf8');assert.match(html,/cubic-bezier/);assert.match(html,/prefers-reduced-motion/);assert.match(html,/rotate\(360deg\)/);});
test('Windows starts home navigation after the splash entrance, keeping the preview and fallback timers',()=>{
  const html=fs.readFileSync('assets/startup.html','utf8');
  const native=fs.readFileSync('src/main.cpp','utf8');
  const entrance=html.match(/animation:\s*appear\s+(\d+)ms/);
  const delay=native.match(/lifecyclePreview\s*\?\s*1200\s*:\s*(\d+)/);
  assert.ok(entrance && delay);
  assert.equal(Number(delay[1]),Number(entrance[1]));
  assert.ok(native.includes('SetTimer(windowHandle,73,2500,nullptr)'));
});

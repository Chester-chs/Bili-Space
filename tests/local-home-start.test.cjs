const test=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const main=fs.readFileSync('src/main.cpp','utf8');
const startup=fs.readFileSync('src/home_start.hpp','utf8');

test('Windows brings up local home controls before requesting WebView2',()=>{
  const start=main.indexOf('homeStart::begin(resumeUrl.empty())');
  assert.ok(start>0&&start<main.indexOf('ShowWindow(windowHandle,restoreWindow()'));
  assert.match(startup,/!ordinary\|\|testing\|\|firstRun\|\|updateRequired/);
  assert.match(startup,/onboardingSeen/);
  assert.match(main,/if\(loadRequiredUpdate\(\)\)\{homeStart::dismiss\(\)/);
  assert.match(main,/homeStart::requested&&homeTab&&homeTab->view==sender/);
  assert.match(main,/wp==homeStart::timeout/);
});

test('startup channels are fixed site paths with no arbitrary protocol, query or account data',()=>{
  const list=startup.split('constexpr Entry groups[]{')[1].split('};')[0];
  const paths=[...list.matchAll(/\{L"[^"]+",L"([^"]+)"\}/gu)].map(x=>x[1]);
  assert.ok(paths.length>=18);assert.equal(new Set(paths).size,paths.length);
  for(const path of paths)assert.match(path,/^[a-z0-9/]+$/);
  assert.match(startup,/config\.value\("showChannels",true\).*homeBanner/);
  assert.match(startup,/SetTimer\(windowHandle,timeout,/);
});

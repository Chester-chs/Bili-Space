// 推荐过滤：规则在 bridge.js 的 feedFilter，首页接口、直出卡片和精选共用。
const test=require('node:test'),assert=require('node:assert/strict'),fs=require('node:fs'),{JSDOM}=require('jsdom');
const source=fs.readFileSync('assets/bridge.js','utf8').replace(/\r\n/g,'\n');
const body=source.slice(source.indexOf('const feedFilter='),source.indexOf('// 首页推荐的记录与回放'));
const bv=i=>'BV'+String(i).padStart(10,'0');
const item=(i,more={})=>({goto:'av',bvid:bv(i),title:'视频'+i,duration:300,owner:{mid:i,name:'up'+i},stat:{view:100000},is_followed:0,...more});
function make(t,prefs={},reply=()=>({})){
  const dom=new JSDOM('<!doctype html>',{url:'https://www.bilibili.com/',runScripts:'outside-only'});t.after(()=>dom.window.close());
  const w=dom.window,asked=[];w.Response=Response;w.fetch=async url=>{asked.push(String(url));return {json:async()=>reply(String(url))};};
  const filter=w.eval('(()=>{'+body+'return feedFilter;})()');filter.setPrefs(prefs);return {filter,w,asked};
}
const ids=list=>list.map(x=>x.bvid);
const feed=items=>new Response(JSON.stringify({code:0,data:{item:items}}),{status:200});

test('nothing is touched while no rule is on',async t=>{
  const {filter,asked}=make(t),res=feed([item(1)]);
  assert.equal(filter.active(),false);assert.equal(await filter.response(res),res);assert.deepEqual(asked,[]);
});
test('play count, duration, title words and blocked uploaders are dropped; followed uploaders skip the play limit',async t=>{
  const {filter}=make(t,{feedMinPlay:10000,feedMinDuration:60,feedBlockWords:['抽奖'],feedBlockUps:['up4','5']});
  const kept=await filter.keep([item(1),item(2,{stat:{view:50}}),item(3,{stat:{view:50},is_followed:1}),item(4),item(5),item(6,{duration:20}),item(7,{title:'转发抽奖'})]);
  assert.deepEqual(ids(kept),[bv(1),bv(3)]);
});
test('fans are asked once per uploader, remembered, and unknown numbers never hide a video',async t=>{
  const {filter,asked}=make(t,{feedMinFans:1000},url=>url.endsWith('=1')?{data:{follower:50}}:url.endsWith('=2')?{data:{follower:5000}}:{code:-352});
  assert.deepEqual(ids(await filter.keep([item(1),item(2),item(3)])),[bv(2),bv(3)]);
  const before=asked.length;await filter.keep([item(1),item(2)]);assert.equal(asked.length,before);
});
test('an uploader whose fans could not be looked up is not asked again by later pages for ten minutes',async t=>{
  // Offline or 412 risk control: every page that still has this uploader would otherwise ask again.
  const {filter,w,asked}=make(t,{feedMinFans:1000},()=>({code:-412})),mids=()=>asked.map(url=>url.split('vmid=')[1]);
  assert.deepEqual(ids(await filter.keep([item(1)])),[bv(1)]);
  assert.deepEqual(ids(await filter.keep([item(1),item(2)])),[bv(1),bv(2)]);
  assert.deepEqual(mids(),['1','2']);
  const now=w.Date.now();w.Date.now=()=>now+10*60000;
  await filter.keep([item(1)]);
  assert.deepEqual(mids(),['1','2','1']);
});
test('a fan lookup that never answers is given up and counts as failed',async t=>{
  const {filter,w,asked}=make(t,{feedMinFans:1000},()=>new Promise(()=>{}));
  // Shorten the eight-second deadline only.
  const wait=w.setTimeout;w.setTimeout=(fn,ms,...rest)=>wait.call(w,fn,ms===8000?20:ms,...rest);
  const ended=await Promise.race([filter.learnFans([1]).then(()=>true),new Promise(resolve=>setTimeout(resolve,3000,false))]);
  assert.equal(ended,true);
  await filter.keep([item(1)]);
  assert.equal(asked.length,1);
});
test('watched and hidden videos stay away only when asked to',async t=>{
  const {filter}=make(t,{feedHideWatched:true});filter.markWatched([bv(1),'bad']);filter.hide(bv(2));
  assert.deepEqual(ids(await filter.keep([item(1),item(2),item(3)])),[bv(3)]);
  filter.setPrefs({});assert.deepEqual(ids(await filter.keep([item(1),item(2),item(3)])),[bv(1),bv(3)]);
});
test('a page filtered down to almost nothing is topped up from further recommendations',async t=>{
  let next=10;const {filter}=make(t,{feedMinPlay:10000},()=>({code:0,data:{item:Array.from({length:6},()=>item(next++))}}));
  const j=await (await filter.response(feed([item(1),...Array.from({length:7},(_,i)=>item(50+i,{stat:{view:1}}))]))).json();
  assert(j.data.item.length>=8);assert.equal(j.data.item[0].bvid,bv(1));
});
test('only-following replaces the recommendations with followed uploads; swipe ignores that switch; signed out leaves the feed alone',async t=>{
  const dynamic=n=>({code:0,data:{has_more:false,offset:'',items:[{modules:{module_author:{mid:9,name:'关注的人',face:'',pub_ts:1},module_dynamic:{major:{archive:{aid:'8',bvid:bv(n),title:'新投稿',cover:'c',duration_text:'01:02',stat:{play:'1.2万',danmaku:'3'}}}}}}]}});
  const {filter,asked}=make(t,{feedOnlyFollow:true},()=>dynamic(77));
  const j=await (await filter.response(feed([item(1),item(2)]))).json();
  assert.deepEqual(ids(j.data.item),[bv(77)]);assert.equal(j.data.item[0].duration,62);assert.equal(j.data.item[0].stat.view,12000);assert.match(asked[0],/web-dynamic\/v1\/feed\/all\?.*type=video/);
  assert.deepEqual(ids(await filter.keep([item(1)],{follow:false})),[bv(1)]);
  const out=make(t,{feedOnlyFollow:true},()=>({code:-101}));const k=await (await out.filter.response(feed([item(1)]))).json();assert.deepEqual(ids(k.data.item),[bv(1)]);
});
test('every new setting exists on both sides and is range checked by the host',()=>{
  const js=fs.readFileSync('assets/enhance.js','utf8'),cpp=fs.readFileSync('src/main.cpp','utf8');
  for(const key of ['feedOnlyFollow','feedHideWatched','watchedBadge','feedMinPlay','feedMinDuration','feedMinFans','feedBlockUps','feedBlockWords','wallpaper','wallpaperDim','memorySaver']){assert.match(js,new RegExp('const DEFAULTS = \\{.*'+key+':'));assert(cpp.includes('{"'+key+'",'),key);}
  for(const key of ['feedMinPlay','feedMinFans','feedMinDuration','wallpaperDim'])assert(cpp.includes('key=="'+key+'"'),key);
});

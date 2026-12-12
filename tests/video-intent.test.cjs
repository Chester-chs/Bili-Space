const test=require('node:test');
const assert=require('node:assert/strict');
const {app}=require('./ui-harness.cjs');
const url='https://www.bilibili.com/video/BV1cjHK6GEJE';
function fixture(t,config={},runtime={platform:'windows',chromeHost:true,directVideo:true}){
  const a=app({runtime,config,html:'<body><a id="watch"><span>Video</span></a></body>'});
  t.after(a.close);
  const link=a.w.document.getElementById('watch');
  const click=(href,options={})=>{
    link.href=href;
    const e=new a.w.MouseEvent('click',{bubbles:true,cancelable:true,...options});
    link.firstElementChild.dispatchEvent(e);return e.defaultPrevented;
  };
  return {a,link,click,opens:()=>a.messages.filter(m=>m.type==='navigate').map(m=>m.url)};
}
test('dock dispatches eligible Windows links once before the source view navigates',t=>{
  const {click,opens,link}=fixture(t);
  assert.ok(click(url+'?p=2&t=30#reply'));
  link.target='_blank';
  assert.ok(click(url.replace('/video/','/zh-Hans/video/')));
  assert.deepEqual(opens(),[url+'/?p=2&t=30#reply',url.replace('/video/','/zh-Hans/video/')+'/']);
});
test('site handlers, modifiers, downloads and unrelated URLs retain normal link behavior',t=>{
  const {click,opens,link}=fixture(t);
  for(const flag of ['ctrlKey','shiftKey','altKey','metaKey'])click(url,{[flag]:true});
  link.download='a';click(url);link.removeAttribute('download');
  link.target='named';click(url);link.removeAttribute('target');
  for(const other of [url+'/other',url.replace('www.', 'test.'),url.replace('www.', 'test@www.'),url+'X',url+'?'+('x'.repeat(4100))])click(other);
  link.addEventListener('click',e=>e.preventDefault(),{once:true});click(url);
  assert.deepEqual(opens(),[]);
});
test('official player style, disabled dock, and older hosts stay on their existing paths',t=>{
  for(const opts of [[{officialVideoStyle:true}],[{videoDock:false}],[{},{platform:'windows',chromeHost:true}]]){
    const {click,opens}=fixture(t,...opts);click(url);
    assert.deepEqual(opens(),[]);
  }
});

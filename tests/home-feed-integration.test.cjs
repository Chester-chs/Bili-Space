const test = require('node:test');
const assert = require('node:assert/strict');
const {app} = require('./ui-harness.cjs');

const settle = () => new Promise(resolve => setTimeout(resolve, 260));
const card = (uid, attrs = '') => `<article class="feed-card">
  <div class="bili-video-card" ${attrs}>
    <a href="/video/BV1234567890/">视频</a>
    <div class="owner"><a class="bili-video-card__info--owner" href="https://space.bilibili.com/${uid}">作者</a></div>
  </div>
</article>`;

async function feed(t, {attrs = '', homeBlocker = false} = {}) {
  const a = app({homeBlocker, config:{hideAds:true, experimentalControlsV1:true},
    html:`<body><div id="i_cecream"><main class="bili-feed4-layout"><div class="feed2">
      <div class="feed-list">${card(101, attrs)}</div>
    </div></main></div></body>`});
  t.after(a.close);
  await settle();
  const w = a.w;
  const list = w.document.querySelector('.feed-list');
  const old = list.firstElementChild;
  return {w, list, old, inner:old.querySelector('.bili-video-card')};
}

test('the injected blacklist button works without rescanning earlier cards', async t => {
  const {w, list, inner} = await feed(t, {homeBlocker:true});
  const read = w.getComputedStyle.bind(w);
  let oldReads = 0;
  w.getComputedStyle = (node, ...args) => {
    if (node === inner) oldReads++;
    return read(node, ...args);
  };
  list.insertAdjacentHTML('beforeend', card(202));
  await settle();
  await settle(); // Include a second scan if the injected controls triggered one.
  const added = list.lastElementChild;
  assert.equal(added.dataset.bsFeed, 'card');
  const buttons = added.querySelectorAll('.home-card-blacklist-overlay .bilibili-blacklist-btn');
  assert.equal(buttons.length, 1);
  assert.equal(buttons[0].dataset.uid, '202');
  assert.equal(oldReads, 0);
  buttons[0].click(); // Signed-out fixture, no blacklist request.
  assert.match(w.document.querySelector('.bili-blacklist-toast-content').textContent, /登录/);
});

test('removing hidden from a reused inner video restores its outer grid card', async t => {
  const {w, old, inner} = await feed(t, {attrs:'hidden'});
  assert.equal(w.getComputedStyle(old).display, 'none');
  inner.hidden = false;
  await settle();
  assert.equal(old.dataset.bsEmpty, undefined);
  assert.notEqual(w.getComputedStyle(old).display, 'none');
});

test('clearing an existing card starts its skeleton deadline before the next append', async t => {
  const {w, old, inner, list} = await feed(t);
  let now = w.Date.now();
  w.Date.now = () => now;
  inner.replaceChildren();
  await settle();
  assert.equal(old.dataset.bsStuck, undefined);
  now += 3001;
  list.insertAdjacentHTML('beforeend', card(303));
  await settle();
  assert.equal(old.dataset.bsStuck, 'true');
  assert.equal(w.getComputedStyle(old).display, 'none');
  assert.equal(list.lastElementChild.dataset.bsFeed, 'card');
});

test('an id change alone can turn a reused card into a slide ad and back', async t => {
  const {w, old, inner} = await feed(t);
  const link = inner.querySelector('a');
  assert.equal(old.dataset.bsAd, undefined);
  link.id = 'slide_ad';
  await settle();
  assert.equal(old.dataset.bsAd, 'true');
  assert.equal(w.getComputedStyle(old).display, 'none');
  link.removeAttribute('id');
  await settle();
  assert.equal(old.dataset.bsAd, undefined);
  assert.notEqual(w.getComputedStyle(old).display, 'none');
});

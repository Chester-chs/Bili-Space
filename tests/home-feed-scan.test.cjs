const test = require('node:test');
const assert = require('node:assert/strict');
const {app} = require('./ui-harness.cjs');

const settle = () => new Promise(resolve => setTimeout(resolve, 260));
const card = (id, content = '') => `<article class="feed-card" id="${id}"><div class="bili-feed-card"><div class="bili-video-card"><a href="/video/BV1234567890/">视频</a>${content}</div></div></article>`;

async function homepage(t, config = {}) {
  const a = app({config: {experimentalControlsV1:true, ...config}, html: `<body><main class="bili-feed4-layout"><div class="feed2">
    <div class="feed-list">${card('old')}${card('promo','<span data-ad-label>广告</span>')}</div>
    <div class="load-more-anchor"></div></div></main></body>`});
  t.after(a.close);
  await settle();
  const w = a.w, d = w.document;
  const old = d.querySelector('#old .bili-video-card');
  const read = w.getComputedStyle.bind(w);
  let reads = 0;
  w.getComputedStyle = (el, ...args) => {
    if (el === old) reads++;
    return read(el, ...args);
  };
  return {w, d, list:d.querySelector('.feed-list'), promo:d.getElementById('promo'), oldReads:()=>reads};
}

for (const hideAds of [true, false]) {
  test(`appending home cards preserves earlier ad markers and skips earlier style reads (hideAds=${hideAds})`, async t => {
    const {w, d, list, promo, oldReads} = await homepage(t, {hideAds});
    const writes = [];
    const observer = new w.MutationObserver(records => writes.push(...records));
    observer.observe(promo, {attributes:true, attributeFilter:['data-bs-ad']});
    list.insertAdjacentHTML('beforeend', card('new') + card('paid','<span data-ad-label>推广</span>'));
    await Promise.resolve(); // Two MutationObserver deliveries within one scan window.
    list.insertAdjacentHTML('beforeend', '<div class="feed-card ad-report" id="direct"></div>');
    await settle();
    assert.equal(d.getElementById('new').dataset.bsFeed, 'card');
    for (const id of ['promo','paid','direct']) assert.equal(d.getElementById(id).dataset.bsAd, 'true');
    assert.equal(w.getComputedStyle(promo).display === 'none', hideAds);
    assert.equal(writes.length, 0);
    assert.equal(oldReads(), 0);
  });
}

test('a reused ad and a new card in the same batch both get re-evaluated', async t => {
  const {w, d, list, promo} = await homepage(t);
  list.insertAdjacentHTML('beforeend', card('paid', '<a href="https://cm.bilibili.com/1">推广链接</a>'));
  await Promise.resolve();
  promo.querySelector('[data-ad-label]').firstChild.data = '123 次播放';
  await settle();
  assert.equal(promo.dataset.bsAd, undefined);
  assert.equal(promo.dataset.bsFeed, 'card');
  const paid = d.getElementById('paid');
  assert.equal(paid.dataset.bsAd, 'true');
  w.BiliSpace.update({hideAds:false});
  assert.notEqual(w.getComputedStyle(paid).display, 'none');
  w.BiliSpace.update({hideAds:true});
  assert.equal(w.getComputedStyle(paid).display, 'none');
  assert.equal(paid.parentNode, list);
});

test('a link rewrite or removed ad label invalidates queued additions in either order', async t => {
  const {d, list, promo} = await homepage(t);
  const link = d.querySelector('#old a');
  link.href = 'https://cm.bilibili.com/1';
  await Promise.resolve();
  list.insertAdjacentHTML('beforeend', card('added'));
  await Promise.resolve();
  promo.querySelector('[data-ad-label]').remove();
  await settle();
  assert.equal(d.getElementById('old').dataset.bsAd, 'true');
  assert.equal(promo.dataset.bsAd, undefined);
  assert.equal(promo.dataset.bsFeed, 'card');
  list.insertAdjacentHTML('beforeend', card('next'));
  await Promise.resolve();
  link.href = '/video/BV1234567890/';
  await settle();
  assert.equal(d.getElementById('old').dataset.bsAd, undefined);
  assert.equal(d.getElementById('next').dataset.bsFeed, 'card');
});

test('an existing span can become an ad label without any text changes', async t => {
  const {d, list} = await homepage(t);
  list.insertAdjacentHTML('beforeend', card('reused', '<span>推广</span>'));
  await settle();
  const reused = d.getElementById('reused');
  const span = reused.querySelector('span');
  assert.equal(reused.dataset.bsAd, undefined);
  span.className = 'bili-video-card__info--text-ad';
  await Promise.resolve();
  list.insertAdjacentHTML('beforeend', card('next'));
  await settle();
  assert.equal(reused.dataset.bsAd, 'true');
  span.className = '';
  await settle();
  assert.equal(reused.dataset.bsAd, undefined);
});

test('preload badges do not trigger a second pass over the whole feed', async t => {
  const {w, d, list, oldReads} = await homepage(t, {homePreload:true});
  list.insertAdjacentHTML('beforeend', card('fresh', '<div class="bili-video-card__image"></div>'));
  await settle();
  const badge = d.querySelector('#fresh .bs-pw-badge');
  assert.equal(badge.dataset.state, 'idle');
  w.BiliSpace.prewarmState('BV1234567890','ready');
  await settle();
  assert.equal(badge.dataset.state, 'ready');
  assert.equal(oldReads(), 0);
  w.BiliSpace.update({homePreload:false});
  assert.equal(badge.isConnected, false);
});

test('an older skeleton expires during appends and can recover when its image arrives', async t => {
  const {w, d, list} = await homepage(t);
  let now = w.Date.now();
  w.Date.now = () => now;
  list.insertAdjacentHTML('beforeend', '<article class="feed-card" id="skeleton"><div class="bili-video-card"><img></div></article>');
  await settle();
  const skeleton = d.getElementById('skeleton');
  assert.equal(skeleton.dataset.bsStuck, undefined);
  now += 3001;
  list.insertAdjacentHTML('beforeend', card('next'));
  await settle();
  assert.equal(skeleton.dataset.bsStuck, 'true');
  skeleton.querySelector('img').src = '/cover.jpg';
  await settle();
  assert.equal(skeleton.dataset.bsStuck, undefined);
});

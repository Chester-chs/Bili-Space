const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const {app} = require('./ui-harness.cjs');

const settle = () => new Promise(resolve => setTimeout(resolve, 260));
const card = (id, content = '') => `<article class="feed-card" id="${id}"><div class="bili-feed-card"><div class="bili-video-card"><a href="/video/BV1234567890/">视频</a>${content}</div></div></article>`;

const feedBody = `<body><main class="bili-feed4-layout"><div class="feed2">
    <div class="feed-list">${card('old')}${card('promo','<span data-ad-label>广告</span>')}</div>
    <div class="load-more-anchor"></div></div></main></body>`;

async function homepage(t, config = {}, html = feedBody) {
  const a = app({config: {experimentalControlsV1:true, ...config}, html});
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

// B站 的轮播图（laputa-home 的 SwiperArea）和卡片放在同一个格子里，被标成广告后仍挂着，每 5 秒自动换一张。
const carouselBody = `<body><main class="bili-feed4-layout"><div class="recommended-container_floor-aside"><div class="container is-version8">
  <div class="recommended-swipe"><div class="carousel"><div class="carousel-container">
    <div class="carousel-footer"><div class="carousel-footer-mask" style="background-color:rgb(1, 2, 3)"></div>
      <div class="carousel-footer-text"><div class="carousel-footer-title"><a href="https://www.bilibili.com/blackboard/one.html" target="_blank"><span>第一张</span></a></div></div>
      <div class="carousel-dots"><ul class="carousel-dots-list"><li class="carousel-dots-dot is-active"></li><li class="carousel-dots-dot"></li></ul></div>
    </div></div></div></div>
  <div class="feed-card" id="old"><div class="bili-video-card"><a href="//www.bilibili.com/video/BV1234567890/">视频</a></div></div>
</div></div></main></body>`;

for (const hideAds of [true, false]) {
  test(`the carousel rotating does not rescan the home feed (hideAds=${hideAds})`, async t => {
    const {d, oldReads} = await homepage(t, {hideAds}, carouselBody);
    const swipe = d.querySelector('.recommended-swipe');
    assert.equal(swipe.dataset.bsAd, 'true');
    const title = swipe.querySelector('.carousel-footer-title'), [first, second] = swipe.querySelectorAll('.carousel-dots-dot');
    for (let slide = 2; slide <= 3; slide++) {
      title.querySelector('a').setAttribute('href', `https://www.bilibili.com/blackboard/${slide}.html`);
      title.querySelector('span').textContent = `第${slide}张`;
      first.classList.toggle('is-active');
      second.classList.toggle('is-active');
      swipe.querySelector('.carousel-footer-mask').style.backgroundColor = `rgb(${slide}, 2, 3)`;
      // Slides with a tag render one more node in the footer title.
      if (slide === 2) title.insertAdjacentHTML('afterbegin', '<div class="carousel-footer-tag"><div>活动</div></div>');
      else title.querySelector('.carousel-footer-tag').remove();
      await settle();
    }
    assert.equal(oldReads(), 0);
    assert.equal(swipe.dataset.bsAd, 'true');
    assert.equal(d.getElementById('old').dataset.bsFeed, 'card');
  });
}

test('B站 adding spm_id_from to a clicked card link does not rescan the feed, a new target does', async t => {
  const {d, oldReads} = await homepage(t, {}, carouselBody);
  const old = d.getElementById('old'), link = old.querySelector('a');
  // What B站's click and contextmenu handler on document.body writes the first time.
  link.setAttribute('href', 'https://www.bilibili.com/video/BV1234567890/?spm_id_from=333.1007.tianma.1-1-1.click');
  await settle();
  assert.equal(oldReads(), 0);
  link.setAttribute('href', 'https://www.bilibili.com/video/BV0987654321/?spm_id_from=333.1007.tianma.1-1-1.click');
  await settle();
  assert.ok(oldReads() > 0);
  link.setAttribute('href', 'https://cm.bilibili.com/cm/api/fees/pc/sync/v2?spm_id_from=333.1007.tianma.1-1-1.click');
  await settle();
  assert.equal(old.dataset.bsAd, 'true');
});

test('only link attributes are observed with their old values', () => {
  // Old values of class or style would be copied on every player and danmaku style change,
  // and old danmaku text on every characterData change.
  const source = fs.readFileSync('assets/enhance.js', 'utf8');
  // Every options object that asks for an old value, wherever the key sits in it.
  const options = [...source.matchAll(/\b(?:attributeOldValue|characterDataOldValue)\b/g)].map(m =>
    source.slice(source.lastIndexOf('{', m.index), source.indexOf('}', m.index) + 1).replace(/\s/g, ''));
  assert.ok(options.length, 'the link observer asks for old values');
  for (const object of options) {
    assert.doesNotMatch(object, /characterDataOldValue/);
    assert.equal(object.match(/[{,]attributeFilter:\[([^\]]*)\]/)?.[1], "'href','data-target-url'", object);
  }
});

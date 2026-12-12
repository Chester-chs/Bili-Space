const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {app} = require('./ui-harness.cjs');

const settle = () => new Promise(resolve => setTimeout(resolve, 260));
// Poll instead of fixed waits: the full suite runs files in parallel.
const until = async (check, what) => {
  for (const end = Date.now() + 10000; !check(); await new Promise(resolve => setTimeout(resolve, 20)))
    if (Date.now() > end) assert.fail('timed out waiting for ' + what);
};
const feedPage = cards => `<body><div id="i_cecream"><main class="bili-feed4-layout"><div class="feed2">
  <div class="feed-list">${cards}</div>
</div></main></div></body>`;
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

test('a card appended while uploader fans are being looked up is checked once that lookup ends', async t => {
  const lookups = new Map();
  const fetchImpl = async url => {
    const mid = String(url).match(/relation\/stat\?vmid=(\d+)/)?.[1];
    if (mid) await new Promise(resolve => lookups.set(mid, resolve));
    return {ok:true, json:async () => mid ? {code:0, data:{follower:50}} : {code:-101, data:{isLogin:false}}};
  };
  const a = app({fetchImpl, config:{hideAds:true, experimentalControlsV1:true, feedMinFans:1000},
    html:`<body><div id="i_cecream"><main class="bili-feed4-layout"><div class="feed2">
      <div class="feed-list">${card(101)}</div>
    </div></main></div></body>`});
  t.after(a.close);
  const list = a.w.document.querySelector('.feed-list'), first = list.firstElementChild;
  await until(() => lookups.has('101'), 'the first lookup');
  list.insertAdjacentHTML('beforeend', card(202));
  const added = list.lastElementChild;
  await until(() => added.dataset.bsFeed === 'card', 'the appended card');
  assert.equal(lookups.has('202'), false);
  lookups.get('101')();
  await until(() => lookups.has('202'), 'the second lookup');
  lookups.get('202')();
  await until(() => added.dataset.bsFiltered === 'fans', 'the appended card to be filtered');
  assert.equal(first.dataset.bsFiltered, 'fans');
});

test('a video marked watched by another view updates earlier cards before the next append', async t => {
  const video = (bvid, uid) => card(uid).replace('BV1234567890', bvid);
  const a = app({config:{hideAds:true, experimentalControlsV1:true, feedHideWatched:true},
    html:`<body><div id="i_cecream"><main class="bili-feed4-layout"><div class="feed2">
      <div class="feed-list">${video('BV1111111111', 101)}${video('BV2222222222', 102)}</div>
    </div></main></div></body>`});
  t.after(a.close);
  await settle();
  const w = a.w, list = w.document.querySelector('.feed-list'), [watched, other] = list.children;
  assert.equal(watched.dataset.bsFiltered, undefined);
  // A video view shares this localStorage; the browser tells the home view with a storage event.
  w.localStorage.setItem('bs-watched', JSON.stringify({BV1111111111: Math.floor(Date.now() / 1000)}));
  w.dispatchEvent(new w.StorageEvent('storage', {key:'bs-watched', storageArea:w.localStorage}));
  list.insertAdjacentHTML('beforeend', video('BV3333333333', 103));
  await settle();
  assert.equal(watched.dataset.bsFiltered, 'watched');
  assert.equal(watched.dataset.bsSeen, 'true');
  assert.equal(other.dataset.bsFiltered, undefined);
  assert.equal(list.lastElementChild.dataset.bsFeed, 'card');
});

test('a failed uploader fan lookup lets the card through and waits ten minutes before asking again', async t => {
  let asked = 0, closed = false;
  // Offline, 412 risk control or a timeout: the request fails after a network round trip.
  const fetchImpl = async url => {
    if (!/relation\/stat/.test(String(url))) return {ok:true, json:async () => ({code:-101, data:{isLogin:false}})};
    if (closed) return new Promise(() => {});
    asked++;
    await new Promise(resolve => setTimeout(resolve, 5));
    throw new TypeError('Failed to fetch');
  };
  const a = app({fetchImpl, config:{hideAds:true, experimentalControlsV1:true, feedMinFans:1000},
    html:`<body><div id="i_cecream"><main class="bili-feed4-layout"><div class="feed2">
      <div class="feed-list">${card(101)}</div>
    </div></main></div></body>`});
  t.after(() => { closed = true; a.close(); });
  const w = a.w, list = w.document.querySelector('.feed-list'), first = list.firstElementChild;
  for (const end = Date.now() + 10000; !asked; await new Promise(resolve => setTimeout(resolve, 20)))
    if (Date.now() > end) assert.fail('timed out waiting for the first lookup');
  await new Promise(resolve => setTimeout(resolve, 400));
  assert.equal(asked, 1);
  assert.equal(first.dataset.bsFeed, 'card');
  assert.equal(first.dataset.bsFiltered, undefined);
  list.insertAdjacentHTML('beforeend', card(101));
  await settle();
  assert.equal(asked, 1);
  assert.equal(list.lastElementChild.dataset.bsFiltered, undefined);
  const now = w.Date.now();
  w.Date.now = () => now + 10 * 60000;
  list.insertAdjacentHTML('beforeend', card(101));
  await settle();
  await settle();
  assert.equal(asked, 2);
});

test('the feed request and the page cards share one ten-minute pause for uploaders whose fans could not be looked up', async t => {
  const asked = [];
  const video = (n, mid) => ({goto:'av', bvid:'BV000000000' + n, title:'视频', duration:300, owner:{mid, name:'up'}, stat:{view:100000}, is_followed:0});
  const fetchImpl = async url => {
    url = String(url);
    // The next recommendation page has the uploader that just failed again, and a new one. Top-up pages are empty.
    if (/index\/top\/feed\/rcmd/.test(url))
      return new Response(JSON.stringify({code:0, data:{item:/fetch_row=/.test(url) ? [video(1, 101), video(2, 202)] : []}}), {status:200});
    const mid = url.match(/relation\/stat\?vmid=(\d+)/)?.[1];
    if (!mid) return {ok:true, json:async () => ({code:-101, data:{isLogin:false}})};
    asked.push(mid);
    throw new TypeError('Failed to fetch'); // Offline or 412 risk control.
  };
  // jsdom has no navigation timing, which bridge.js reads before it hooks the home page's recommendation requests.
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'bs-feed-')), bridgeSource = path.join(dir, 'bridge.js');
  fs.writeFileSync(bridgeSource, 'performance.getEntriesByType=()=>[];\n' + fs.readFileSync('assets/bridge.js', 'utf8'));
  t.after(() => fs.rmSync(dir, {recursive:true, force:true}));
  const a = app({bridgeSource, fetchImpl, config:{hideAds:true, experimentalControlsV1:true, feedMinFans:1000}, html:feedPage(card(101))});
  t.after(a.close);
  const w = a.w, list = w.document.querySelector('.feed-list');
  w.Response = Response;
  await until(() => asked.length === 1, 'the lookup for the server-rendered card');
  await settle();
  // B站 asking for the next page goes through the feed filter's response hook.
  const page = await w.fetch('https://api.bilibili.com/x/web-interface/wbi/index/top/feed/rcmd?web_location=1430650&y_num=4&fresh_type=4&fresh_idx_1h=2&fetch_row=7&fresh_idx=2&brush=2&ps=12');
  assert.deepEqual((await page.json()).data.item.map(item => item.owner.mid), [101, 202]);
  assert.deepEqual(asked, ['101', '202']);
  // A card from the uploader the feed request just failed on is let through without asking again.
  list.insertAdjacentHTML('beforeend', card(202));
  await settle();
  await settle();
  assert.deepEqual(asked, ['101', '202']);
  assert.equal(list.lastElementChild.dataset.bsFeed, 'card');
  assert.equal(list.lastElementChild.dataset.bsFiltered, undefined);
});

test('a fan lookup that never answers is given up, and later cards are still checked', async t => {
  const signals = new Map();
  const fetchImpl = async (url, init) => {
    const mid = String(url).match(/relation\/stat\?vmid=(\d+)/)?.[1];
    if (!mid) return {ok:true, json:async () => ({code:-101, data:{isLogin:false}})};
    signals.set(mid, init?.signal);
    if (mid === '101') return new Promise(() => {}); // A stalled connection.
    return {ok:true, json:async () => ({code:0, data:{follower:50}})};
  };
  const a = app({fetchImpl, config:{hideAds:true, experimentalControlsV1:true, feedMinFans:1000}, html:feedPage('')});
  t.after(a.close);
  await settle();
  const w = a.w, list = w.document.querySelector('.feed-list'), wait = w.setTimeout;
  // Shorten only the eight-second lookup deadline.
  w.setTimeout = (fn, ms, ...rest) => wait.call(w, fn, ms === 8000 ? 500 : ms, ...rest);
  list.insertAdjacentHTML('beforeend', card(101));
  const stalled = list.lastElementChild;
  await until(() => signals.has('101'), 'the stalled lookup');
  list.insertAdjacentHTML('beforeend', card(202));
  const later = list.lastElementChild;
  await until(() => later.dataset.bsFiltered === 'fans', 'the later card to be checked');
  assert.equal(signals.get('101')?.aborted, true);
  assert.equal(stalled.dataset.bsFeed, 'card');
  assert.equal(stalled.dataset.bsFiltered, undefined);
});

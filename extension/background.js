/* BoltGet Downloader — browser extension background worker
 * (MV3 service worker in Chromium, background script in Firefox)
 *
 *  - Bridge: talks to the desktop app on 127.0.0.1 (token-paired).
 *  - Takeover: browser downloads of file types worth accelerating are
 *    cancelled and handed to BoltGet (32 connections, resume, queue).
 *  - Detection: every response is classified by URL and Content-Type, so
 *    streams (HLS .m3u8, DASH .mpd) and progressive media are found even
 *    when the page hides them behind blob: players or disables downloads.
 *  - Page mode: "grab this page's video" sends the page URL; the app's
 *    video helper resolves it (sites without a download button).
 *  - Fallback: boltget:// protocol when the app is not answering.
 *
 * MIT License — (c) 2026 Abad Umair Channa / 3S Verse
 */
'use strict';

const api = typeof browser !== 'undefined' ? browser : chrome;

const DEF = {
  autoCapture: true,  // take over browser downloads of known types
  videoPanel: true,   // hover button on page videos
  captureAll: false,  // take over every download
  port: 14599,
  token: ''
};
let SET = { ...DEF };
let online = false;
let lastProbe = 0;

const CAPTURE_EXTS = new Set(('exe msi msix appx zip rar 7z cab tar gz tgz bz2 xz zst iso img bin apk ' +
  'mp4 mkv avi mov wmv flv webm m4v m2ts mp3 flac wav ogg m4a aac opus ' +
  'pdf doc docx xls xlsx ppt pptx epub dmg pkg deb rpm jar').split(' '));

api.storage.sync.get(DEF, (s) => { SET = { ...DEF, ...s }; probe(true); });
api.storage.onChanged.addListener((ch, area) => {
  if (area !== 'sync') return;
  for (const k of Object.keys(DEF)) if (ch[k]) SET[k] = ch[k].newValue;
  probe(true);
});

/* ------------------------------------------------------------------ */
/* bridge                                                              */
/* ------------------------------------------------------------------ */
const base = () => `http://127.0.0.1:${SET.port || DEF.port}`;

async function probe(force) {
  const now = Date.now();
  if (!force && now - lastProbe < 15000) return online;
  lastProbe = now;
  for (const p of ['/status/204+boltget', '/status/204+grabstorm']) {
    try {
      const r = await fetch(base() + p, { cache: 'no-store', signal: AbortSignal.timeout(2000) });
      if (r.status === 204 || r.status === 200) { online = true; return true; }
    } catch (e) { /* app not running */ }
  }
  online = false;
  return false;
}

async function pairToken() {
  try {
    const r = await fetch(base() + '/token', { cache: 'no-store', signal: AbortSignal.timeout(2500) });
    if (!r.ok) return false;
    const j = await r.json();
    if (j && j.token) { SET.token = j.token; api.storage.sync.set({ token: j.token }); return true; }
  } catch (e) { /* not paired */ }
  return false;
}

async function cookieHeader(url) {
  try {
    const list = await api.cookies.getAll({ url });
    return list.map((c) => `${c.name}=${c.value}`).join('; ');
  } catch (e) { return ''; }
}

async function bridgeAdd(url, meta) {
  if (!(await probe(false))) return false;
  if (!SET.token) await pairToken();
  const body = JSON.stringify({
    url, referrer: meta.referrer || '', name: meta.name || '',
    size: meta.size || 0, mode: meta.mode || '', cookie: await cookieHeader(url)
  });
  for (let i = 0; i < 2; i++) {
    try {
      const r = await fetch(base() + '/add', {
        method: 'POST', cache: 'no-store', body, signal: AbortSignal.timeout(5000),
        headers: { 'Content-Type': 'application/json', 'X-BoltGet-Token': SET.token || '' }
      });
      if (r.ok) return true;
      if (r.status === 403 && i === 0 && (await pairToken())) continue;
      return false;
    } catch (e) { online = false; return false; }
  }
  return false;
}

function protocolHandOff(url, meta) {
  const q = `boltget://add?u=${encodeURIComponent(url)}&r=${encodeURIComponent(meta.referrer || '')}`;
  api.tabs.create({ url: q, active: false }).then((t) => setTimeout(() => api.tabs.remove(t.id).catch(() => {}), 4000))
    .catch(() => {});
}

async function send(url, meta) {
  if (!/^https?:/i.test(url)) return false;
  if (await bridgeAdd(url, meta)) return true;
  protocolHandOff(url, meta);
  return false;
}

/* ------------------------------------------------------------------ */
/* download takeover                                                   */
/* ------------------------------------------------------------------ */
const extOf = (u) => {
  try { const p = new URL(u).pathname; const m = /\.([a-z0-9]{1,6})$/i.exec(p); return m ? m[1].toLowerCase() : ''; }
  catch (e) { return ''; }
};
const handedOver = new Set();

api.downloads.onCreated.addListener(async (d) => {
  const url = d.finalUrl || d.url;
  if (!SET.autoCapture || !/^https?:/i.test(url) || handedOver.has(url)) return;
  const fname = (d.filename || '').split(/[\\/]/).pop();
  const ext = extOf(url) || (/\.([a-z0-9]{1,6})$/i.exec(fname) || [])[1] || '';
  if (!SET.captureAll && !CAPTURE_EXTS.has(ext.toLowerCase())) return;
  if (!(await probe(false))) return;              // app closed: let the browser have it
  try { await api.downloads.cancel(d.id); await api.downloads.erase({ id: d.id }); } catch (e) { return; }
  handedOver.add(url);
  setTimeout(() => handedOver.delete(url), 30000);
  bridgeAdd(url, { referrer: d.referrer || '', name: fname, size: d.totalBytes > 0 ? d.totalBytes : 0 });
});

/* ------------------------------------------------------------------ */
/* media detection                                                     */
/* ------------------------------------------------------------------ */
const tabMedia = new Map();    // tabId -> [{url, kind, size, type, t}]

function classify(url, ctype) {
  const ext = extOf(url);
  ctype = (ctype || '').toLowerCase();
  if (ext === 'm3u8' || ctype.includes('mpegurl')) return 'HLS';
  if (ext === 'mpd' || ctype.includes('dash+xml')) return 'DASH';
  if (ext === 'ts' || ext === 'm4s' || ctype.includes('mp2t') || ctype.includes('iso.segment')) return '';   // stream pieces
  if (ctype.startsWith('video/') || ['mp4', 'webm', 'mkv', 'mov', 'flv', 'm4v', 'avi'].includes(ext)) return 'VIDEO';
  if (ctype.startsWith('audio/') || ['mp3', 'm4a', 'aac', 'ogg', 'opus', 'flac', 'wav'].includes(ext)) return 'AUDIO';
  return '';
}

function header(hs, name) {
  const h = (hs || []).find((x) => x.name.toLowerCase() === name);
  return h ? h.value : '';
}

function remember(tabId, item) {
  if (tabId < 0) return;
  const list = tabMedia.get(tabId) || [];
  // byte-range requests of one file share a URL minus range params
  const key = item.url.replace(/([?&])(range|bytes|rn|rbuf)=[^&]*/gi, '$1');
  const old = list.find((x) => x.key === key);
  if (old) { if (item.size > old.size) old.size = item.size; return; }
  item.key = key;
  list.unshift(item);
  if (list.length > 40) list.length = 40;
  tabMedia.set(tabId, list);
  badge(tabId);
}

function badge(tabId) {
  const n = (tabMedia.get(tabId) || []).length;
  const action = api.action || api.browserAction;
  action.setBadgeBackgroundColor({ tabId, color: '#7c3aed' }).catch(() => {});
  action.setBadgeText({ tabId, text: n ? String(n) : '' }).catch(() => {});
}

api.webRequest.onHeadersReceived.addListener((d) => {
  if (d.statusCode >= 400 || d.tabId < 0) return;
  const ctype = header(d.responseHeaders, 'content-type');
  const kind = classify(d.url, ctype);
  if (!kind) return;
  let size = parseInt(header(d.responseHeaders, 'content-length'), 10) || 0;
  const cr = /\/(\d+)\s*$/.exec(header(d.responseHeaders, 'content-range'));
  if (cr) size = parseInt(cr[1], 10);
  if ((kind === 'VIDEO' || kind === 'AUDIO') && size && size < 300 * 1024) return;   // previews, beacons
  remember(d.tabId, { url: d.url, kind, size, type: ctype.split(';')[0], t: Date.now() });
}, { urls: ['<all_urls>'] }, ['responseHeaders']);

api.tabs.onUpdated.addListener((id, info) => {
  if (info.status === 'loading' && info.url) { tabMedia.delete(id); badge(id); }
});
api.tabs.onRemoved.addListener((id) => tabMedia.delete(id));

/* ------------------------------------------------------------------ */
/* context menus                                                       */
/* ------------------------------------------------------------------ */
function menus() {
  api.contextMenus.removeAll(() => {
    const m = (o) => api.contextMenus.create(o, () => void api.runtime.lastError);
    m({ id: 'bg-link', title: 'Download with BoltGet', contexts: ['link'] });
    m({ id: 'bg-media', title: 'Download this video with BoltGet', contexts: ['video', 'audio'] });
    m({ id: 'bg-page', title: "Grab this page's video (BoltGet)", contexts: ['page', 'video', 'frame'] });
    m({ id: 'bg-sel', title: 'Download selected links with BoltGet', contexts: ['selection'] });
    m({ id: 'bg-all', title: 'Download all links with BoltGet', contexts: ['page'] });
  });
}
api.runtime.onInstalled.addListener(menus);
api.runtime.onStartup && api.runtime.onStartup.addListener(menus);

async function linksFromTab(tab, selected) {
  try {
    const r = await api.tabs.sendMessage(tab.id, { type: 'bg-links', selected });
    return (r && r.links) || [];
  } catch (e) { return []; }
}

api.contextMenus.onClicked.addListener(async (info, tab) => {
  const ref = info.pageUrl || (tab && tab.url) || '';
  switch (info.menuItemId) {
  case 'bg-link': send(info.linkUrl, { referrer: ref }); break;
  case 'bg-media': {
    let url = info.srcUrl;
    if (!url || !/^https?:/i.test(url)) {           // blob: player — use the sniffed stream
      const list = (tab && tabMedia.get(tab.id)) || [];
      url = list.length ? list[0].url : '';
    }
    if (url) send(url, { referrer: ref }); else send(info.frameUrl || ref, { referrer: ref, mode: 'page' });
    break;
  }
  case 'bg-page': send(info.frameUrl || ref, { referrer: ref, mode: 'page' }); break;
  case 'bg-sel':
  case 'bg-all': {
    const links = await linksFromTab(tab, info.menuItemId === 'bg-sel');
    const want = info.menuItemId === 'bg-sel' ? links : links.filter((u) => CAPTURE_EXTS.has(extOf(u)));
    for (const u of [...new Set(want)].slice(0, 500)) await bridgeAdd(u, { referrer: ref });
    break;
  }
  }
});

/* ------------------------------------------------------------------ */
/* messages from the page button and the popup                         */
/* ------------------------------------------------------------------ */
api.runtime.onMessage.addListener((msg, sender, reply) => {
  if (!msg) return false;
  const tabId = msg.tabId || (sender.tab && sender.tab.id);
  if (msg.type === 'bg-send') {
    send(msg.url, { referrer: msg.referrer || '', size: msg.size || 0, mode: msg.mode || '', name: msg.name || '' })
      .then((ok) => reply({ ok }));
    return true;
  }
  if (msg.type === 'bg-media') {
    reply({ list: tabMedia.get(tabId) || [], panel: SET.videoPanel });
    return false;
  }
  if (msg.type === 'bg-status') {
    probe(true).then((on) => reply({ online: on, auto: SET.autoCapture, panel: SET.videoPanel }));
    return true;
  }
  return false;
});

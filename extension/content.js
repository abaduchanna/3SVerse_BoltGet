/* BoltGet Downloader — in-page download button
 * A small button appears on any video the pointer is over, even when the
 * site lays transparent overlays on top or blocks right-click. Its menu
 * lists the streams the extension detected for this tab plus
 * "Grab this page's video", which the desktop app resolves.
 * MIT License — (c) 2026 Abad Umair Channa / 3S Verse
 */
(() => {
  'use strict';
  if (window.__boltget) return;
  window.__boltget = true;
  const api = typeof browser !== 'undefined' ? browser : chrome;

  let enabled = true;
  api.runtime.sendMessage({ type: 'bg-status' }, (r) => {
    void api.runtime.lastError;
    if (r) enabled = r.panel !== false;
  });

  /* links for "download all / selected links" */
  api.runtime.onMessage.addListener((msg, _s, reply) => {
    if (msg && msg.type === 'bg-links') {
      let anchors = [...document.querySelectorAll('a[href]')];
      if (msg.selected) {
        const sel = window.getSelection();
        anchors = sel && sel.rangeCount ? anchors.filter((a) => sel.containsNode(a, true)) : [];
      }
      reply({ links: anchors.map((a) => a.href).filter((h) => /^https?:/i.test(h)) });
    }
    return false;
  });

  /* UI lives in a closed shadow root so page CSS cannot break it */
  const host = document.createElement('boltget-ui');
  host.style.cssText = 'all:initial;position:fixed;z-index:2147483647;top:0;left:0;display:none';
  const root = host.attachShadow({ mode: 'closed' });
  root.innerHTML = `
  <style>
    .btn{font:600 12px/1 system-ui,Segoe UI,sans-serif;color:#fff;cursor:pointer;border:0;
      padding:7px 11px;border-radius:9px;background:linear-gradient(90deg,#06b6d4,#d946ef);
      box-shadow:0 4px 14px rgba(0,0,0,.35);display:flex;gap:6px;align-items:center;opacity:.93}
    .btn:hover{opacity:1}
    .menu{display:none;margin-top:6px;min-width:260px;max-width:420px;background:#11131a;color:#e5e7eb;
      border:1px solid #2a2f3a;border-radius:10px;padding:6px;font:12px/1.35 system-ui,Segoe UI,sans-serif;
      box-shadow:0 10px 30px rgba(0,0,0,.5)}
    .menu.open{display:block}
    .it{padding:7px 9px;border-radius:7px;cursor:pointer;display:flex;justify-content:space-between;gap:10px}
    .it:hover{background:#1f2430}
    .k{font-weight:700;color:#67e8f9;min-width:42px}
    .u{flex:1;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:#cbd5e1}
    .s{color:#94a3b8}
    .hd{padding:4px 9px 6px;color:#94a3b8;font-size:11px}
    .ok{padding:7px 9px;color:#86efac}
  </style>
  <button class="btn" part="btn"><span>&#x2B07;</span><span>BoltGet</span></button>
  <div class="menu"></div>`;
  const btn = root.querySelector('.btn');
  const menu = root.querySelector('.menu');
  (document.body || document.documentElement).appendChild(host);

  let target = null;
  let hideTimer = 0;

  const fmt = (n) => !n ? '' : n > 1 << 30 ? (n / (1 << 30)).toFixed(2) + ' GB'
    : n > 1 << 20 ? (n / (1 << 20)).toFixed(1) + ' MB' : Math.round(n / 1024) + ' KB';

  function place(v) {
    const r = v.getBoundingClientRect();
    host.style.left = Math.max(4, r.right - 110) + 'px';
    host.style.top = Math.max(4, r.top + 8) + 'px';
    host.style.display = 'block';
  }

  function hide() {
    if (menu.classList.contains('open')) return;
    host.style.display = 'none';
    target = null;
  }

  function sendIt(url, mode) {
    api.runtime.sendMessage({ type: 'bg-send', url, mode, referrer: location.href }, () => void api.runtime.lastError);
    menu.innerHTML = '<div class="ok">Sent to BoltGet</div>';
    setTimeout(() => { menu.classList.remove('open'); hide(); }, 1100);
  }

  function item(kind, label, size, onClick) {
    const d = document.createElement('div');
    d.className = 'it';
    d.innerHTML = '<span class="k"></span><span class="u"></span><span class="s"></span>';
    d.children[0].textContent = kind;
    d.children[1].textContent = label;
    d.children[2].textContent = fmt(size);
    d.addEventListener('click', (e) => { e.stopPropagation(); onClick(); });
    menu.appendChild(d);
  }

  function openMenu() {
    api.runtime.sendMessage({ type: 'bg-media' }, (r) => {
      void api.runtime.lastError;
      const list = (r && r.list) || [];
      menu.innerHTML = '<div class="hd">Download with BoltGet</div>';
      const src = target && (target.currentSrc || target.src);
      if (src && /^https?:/i.test(src)) item('FILE', src.split('/').pop().split('?')[0] || src, 0, () => sendIt(src, ''));
      for (const m of list.slice(0, 12)) {
        const name = m.url.split('/').pop().split('?')[0] || m.url;
        item(m.kind, name, m.size, () => sendIt(m.url, ''));
      }
      item('PAGE', "Grab this page's video (best quality)", 0, () => sendIt(location.href, 'page'));
      menu.classList.add('open');
    });
  }

  btn.addEventListener('click', (e) => {
    e.preventDefault(); e.stopPropagation();
    if (menu.classList.contains('open')) menu.classList.remove('open'); else openMenu();
  });
  host.addEventListener('mouseenter', () => clearTimeout(hideTimer));
  document.addEventListener('click', () => { if (menu.classList.contains('open')) { menu.classList.remove('open'); hide(); } }, true);

  /* hit-test videos under the pointer: works through overlays */
  let last = 0;
  document.addEventListener('mousemove', (e) => {
    if (!enabled) return;
    const now = Date.now();
    if (now - last < 120) return;
    last = now;
    let hit = null;
    for (const v of document.querySelectorAll('video, audio[controls]')) {
      const r = v.getBoundingClientRect();
      if (r.width < 160 || r.height < 40) continue;
      if (e.clientX >= r.left && e.clientX <= r.right && e.clientY >= r.top && e.clientY <= r.bottom) { hit = v; break; }
    }
    if (hit) {
      clearTimeout(hideTimer);
      if (hit !== target) { target = hit; menu.classList.remove('open'); }
      place(hit);
    } else if (target) {
      clearTimeout(hideTimer);
      hideTimer = setTimeout(hide, 900);
    }
  }, { passive: true, capture: true });

  window.addEventListener('scroll', () => { if (target && !menu.classList.contains('open')) place(target); }, { passive: true });
})();

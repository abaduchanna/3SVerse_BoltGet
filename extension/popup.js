/* BoltGet Downloader — toolbar popup: media detected on the current tab */
'use strict';
const api = typeof browser !== 'undefined' ? browser : chrome;
const $ = (id) => document.getElementById(id);
const fmt = (n) => !n ? '' : n > 1 << 30 ? (n / (1 << 30)).toFixed(2) + ' GB'
  : n > 1 << 20 ? (n / (1 << 20)).toFixed(1) + ' MB' : Math.round(n / 1024) + ' KB';

api.tabs.query({ active: true, currentWindow: true }, ([tab]) => {
  const send = (url, mode) => api.runtime.sendMessage({ type: 'bg-send', url, mode, referrer: tab.url }, (r) => {
    $('msg').textContent = r && r.ok ? 'Sent to BoltGet.' : 'BoltGet app not reachable - opening it...';
  });
  api.runtime.sendMessage({ type: 'bg-status' }, (r) => { if (r && r.online) $('dot').classList.add('on'); });
  api.runtime.sendMessage({ type: 'bg-media', tabId: tab.id }, (r) => {
    const list = (r && r.list) || [];
    $('empty').style.display = list.length ? 'none' : 'block';
    for (const m of list) {
      const row = document.createElement('div');
      row.className = 'row';
      row.innerHTML = '<span class="k"></span><span class="u"></span><span class="s"></span><button>Download</button>';
      row.children[0].textContent = m.kind;
      row.children[1].textContent = m.url.split('/').pop().split('?')[0] || m.url;
      row.children[1].title = m.url;
      row.children[2].textContent = fmt(m.size);
      row.children[3].onclick = () => send(m.url, '');
      $('list').appendChild(row);
    }
  });
  $('page').onclick = () => send(tab.url, 'page');
  $('opts').onclick = () => api.runtime.openOptionsPage();
});

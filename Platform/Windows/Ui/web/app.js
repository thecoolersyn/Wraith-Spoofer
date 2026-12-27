/* Wraith Spoofer for Windows — Tauri frontend controller. */
"use strict";

const { invoke } = window.__TAURI__.core;
const { listen } = window.__TAURI__.event;

/* ------------------------------------------------------------------ */
/* Icons (inline SVG, stroke = currentColor)                           */
/* ------------------------------------------------------------------ */

const ICON_PATHS = {
  wand: '<path d="M4 20 14 10"/><path d="M12 3.5l1.4 3.4 3.4 1.4-3.4 1.4L12 13.1l-1.4-3.4L7.2 8.3l3.4-1.4L12 3.5z"/><path d="M18.5 14l.8 1.8 1.8.8-1.8.8-.8 1.8-.8-1.8-1.8-.8 1.8-.8.8-1.8z"/>',
  people: '<circle cx="9" cy="8" r="3.2"/><path d="M2.5 20c.5-3.4 3-5.6 6.5-5.6s6 2.2 6.5 5.6"/><path d="M16 5.2a3 3 0 0 1 0 5.6"/><path d="M17.5 14.8c2.2.5 3.7 2.2 4 4.7"/>',
  gear: '<circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/>',
  trash: '<path d="M3 6h18"/><path d="M8 6V4h8v2"/><path d="M19 6l-1 14H6L5 6"/><path d="M10 11v6M14 11v6"/>',
  refresh: '<path d="M20.5 12a8.5 8.5 0 1 1-2.5-6"/><path d="M20.5 3.5V9h-5.5"/>',
  check: '<path d="M20 6 9 17l-5-5"/>',
  x: '<path d="M18 6 6 18M6 6l12 12"/>',
  warning: '<path d="M12 3.2 2.6 19.6h18.8L12 3.2z"/><path d="M12 9.2v4.6"/><circle cx="12" cy="16.9" r=".8" fill="currentColor" stroke="none"/>',
  chevron: '<path d="m9 5.5 6 6.5-6 6.5"/>',
  slider: '<path d="M4 6h9M18.5 6H20M4 12h4.5M14 12h6M4 18h11.5M20 18h0"/><circle cx="15.7" cy="6" r="2"/><circle cx="11.2" cy="12" r="2"/><circle cx="17.5" cy="18" r="2"/>',
  key: '<circle cx="7.5" cy="15.5" r="4"/><path d="M10.6 12.4 20 3M16 7l3 3M14 9l2 2"/>',
  play: '<path d="M7 4.5 20 12 7 19.5v-15z" fill="currentColor" stroke="none"/>',
  wifi: '<path d="M2.5 8.6a15.5 15.5 0 0 1 19 0"/><path d="M5.8 12.2a10.5 10.5 0 0 1 12.4 0"/><path d="M9 15.7a5.5 5.5 0 0 1 6 0"/><circle cx="12" cy="19" r="1.1" fill="currentColor" stroke="none"/>',
  hash: '<path d="M4 9h16M4 15h16M10 3.5 8 20.5M16 3.5l-2 17"/>',
  barcode: '<path d="M4 5v14M7.5 5v14M10 5v9M13 5v14M15.5 5v14M18 5v14M20.5 5v14"/>',
  desktop: '<rect x="3" y="4" width="18" height="12" rx="2"/><path d="M9 20h6M12 16v4"/>',
  laptop: '<rect x="4" y="5" width="16" height="11" rx="2"/><path d="M2 19h20"/>',
  cpu: '<rect x="7" y="7" width="10" height="10" rx="2"/><path d="M9.5 3v4M14.5 3v4M9.5 17v4M14.5 17v4M3 9.5h4M3 14.5h4M17 9.5h4M17 14.5h4"/>',
  display: '<rect x="2" y="4" width="20" height="13" rx="2"/><path d="M8 21h8M12 17v4"/>',
  ram: '<rect x="3" y="7" width="18" height="10" rx="2"/><path d="M7 11h2M11 11h2M15 11h2M7 14h10"/>',
  building: '<path d="M4 21V5l8-3v19M12 8h8v13M2 21h20M7 8h1.5M7 12h1.5M7 16h1.5M15 12h2M15 16h2"/>',
  disk: '<rect x="3" y="12" width="18" height="8" rx="2"/><path d="M5 12l2-6h10l2 6"/><circle cx="7.5" cy="16" r="1.1" fill="currentColor" stroke="none"/>',
  battery: '<rect x="2" y="8" width="17" height="9" rx="2"/><path d="M22 11v3"/><path d="M6 11v3M9 11v3M12 11v3"/>',
  shield: '<path d="M12 3 4.5 6v6c0 4.5 3.2 7.6 7.5 9 4.3-1.4 7.5-4.5 7.5-9V6L12 3z"/><path d="m9 12 2 2 4-4"/>',
  info: '<circle cx="12" cy="12" r="9"/><path d="M12 11v5"/><circle cx="12" cy="7.4" r=".9" fill="currentColor" stroke="none"/>',
};

function svg(name, cls = '') {
  const body = ICON_PATHS[name] || ICON_PATHS.info;
  return `<svg class="${cls}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round">${body}</svg>`;
}

function fillIcons(root = document) {
  root.querySelectorAll('[data-icon]').forEach(el => {
    el.innerHTML = svg(el.dataset.icon);
    el.removeAttribute('data-icon');
  });
}

/* ------------------------------------------------------------------ */
/* State                                                               */
/* ------------------------------------------------------------------ */

let snap = null;
let presetsData = [];
let flow = null;          // { kind, phase, progress, logs, error } | null
let busy = false;
let warningOpen = false;
let warningAck = false;
let activeTab = 'spoof';
let cust = null;          // customize dialog state
let settingsState = { open: false, probeText: '', probing: false };
let cookieState = { open: false, busy: false, message: '', tone: '' };
let confirmOpen = false;
let launchPickerOpen = false;
let hold = null;          // { mode, btn, start, raf, progress }
let bannerTimer = null;
const avatarUrls = new Map();

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => Array.from(root.querySelectorAll(sel));

function esc(value) {
  return String(value ?? '').replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}

function clone(value) { return JSON.parse(JSON.stringify(value)); }

function brandString(company, model) {
  const c = String(company || '').trim();
  const m = String(model || '').trim();
  if (!m) return c;
  if (!c) return m;
  if (m.toLowerCase().startsWith(c.toLowerCase() + ' ')) return m;
  if (m.toLowerCase() === c.toLowerCase()) return m;
  return c + ' ' + m;
}

/* ------------------------------------------------------------------ */
/* Banner                                                              */
/* ------------------------------------------------------------------ */

function showBanner(kind, text) {
  const el = $('#banner');
  el.className = 'banner ' + kind;
  $('#banner-icon').innerHTML = svg(kind === 'success' ? 'check' : kind === 'error' ? 'warning' : 'info');
  $('#banner-text').textContent = text;
  el.classList.remove('hidden');
  clearTimeout(bannerTimer);
  bannerTimer = setTimeout(() => hideBanner(), kind === 'error' ? 12000 : 6000);
}

function hideBanner() {
  clearTimeout(bannerTimer);
  $('#banner').classList.add('hidden');
}

/* ------------------------------------------------------------------ */
/* Snapshot / rendering                                                */
/* ------------------------------------------------------------------ */

async function refresh() {
  try {
    snap = await invoke('snapshot');
  } catch (e) {
    console.error('snapshot failed', e);
    return;
  }
  if (!presetsData || presetsData.length === 0) {
    try { presetsData = await invoke('presets'); } catch { presetsData = []; }
  }
  renderAll();
}

function renderAll() {
  if (!snap) return;
  renderSidebar();
  renderSpoof();
  renderAccounts();
  if (settingsState.open) renderSettings();
}

function renderSidebar() {
  $('#nav-spoof').classList.toggle('active', activeTab === 'spoof');
  $('#nav-accounts').classList.toggle('active', activeTab === 'accounts');
  const badge = $('#acc-badge');
  if (snap.accounts.length > 0) {
    badge.textContent = String(snap.accounts.length);
    badge.classList.remove('hidden');
  } else {
    badge.classList.add('hidden');
  }
  $('#side-dot').classList.toggle('on', !!snap.active);
  $('#side-status').textContent = snap.active ? 'Spoof active' : 'Not spoofed';
  $('#side-status-sub').textContent = snap.active ? 'Ends on restart' : 'Ready when you are';
  $('#view-spoof').hidden = activeTab !== 'spoof';
  $('#view-accounts').hidden = activeTab !== 'accounts';
}

function switchTab(tab) {
  if (busy) return;
  activeTab = tab;
  renderSidebar();
  if (tab === 'accounts') renderAccounts();
}

function valueRow(iconName, label, value) {
  return `<div class="value-row">
    <div class="value-icon"><span class="nav-ic">${svg(iconName)}</span></div>
    <div class="value-text">
      <div class="value-label">${esc(label)}</div>
      <div class="value-val" title="${esc(value)}">${esc(value)}</div>
    </div>
  </div>`;
}

function renderSpoof() {
  const id = snap.identity;
  const hw = id.hardware || {};
  const advanced = !!snap.advanced;
  const battery = !!snap.hasBattery;
  const active = !!snap.active;

  $('#spoof-pill').innerHTML = active
    ? `<span class="pill success"><span class="nav-ic">${svg('shield')}</span>Already Spoofed</span>`
    : `<span class="pill"><span class="nav-ic">${svg('info')}</span>Not Spoofed</span>`;

  $('#values-sub').textContent = active
    ? (advanced ? 'Values Windows and Roblox see while this spoof is active' : 'Basic spoof active — MAC, GUID and serial numbers')
    : (advanced ? 'Randomized Windows identity — applied when you Start Spoof' : 'Default spoof — MAC, GUID, hostname, model and serial numbers');
  $('#values-pill').innerHTML = active
    ? `<span class="pill small success"><span class="nav-ic">${svg('shield')}</span>Spoofed</span>`
    : `<span class="pill small brand"><span class="nav-ic">${svg('wand')}</span>Ready</span>`;

  const rows = [];
  rows.push(['wifi', 'MAC Address · ' + (snap.primaryAdapter || 'Ethernet'), id.macAddress]);
  rows.push(['hash', 'Machine GUID', id.machineGuid]);
  rows.push(['barcode', 'Serial Number', id.serialNumber]);
  rows.push(['desktop', 'Hostname', id.hostname]);
  rows.push(['laptop', 'System Model', id.systemModel]);
  if (advanced) {
    rows.push(['cpu', 'CPU Model', brandString(hw.cpu?.company, hw.cpu?.model)]);
    rows.push(['display', 'GPU Model', brandString(hw.gpu?.company, hw.gpu?.model)]);
    rows.push(['ram', 'RAM Serial Number', hw.ram?.serial]);
    rows.push(['building', 'RAM Company', (hw.ram?.company || '') + ' · ' + (hw.ram?.model || '')]);
    rows.push(['disk', 'SSD Serial Number', hw.ssd?.serial]);
    rows.push(['building', 'SSD Company', (hw.ssd?.company || '') + ' · ' + (hw.ssd?.model || '')]);
    if (battery) {
      rows.push(['battery', 'Battery Serial Number', hw.battery?.serial]);
      rows.push(['building', 'Battery Company', (hw.battery?.company || '') + ' · ' + (hw.battery?.model || '')]);
    }
  } else {
    rows.push(['cpu', 'CPU Serial Number', hw.cpu?.serial]);
    rows.push(['display', 'GPU Serial Number', hw.gpu?.serial]);
    rows.push(['ram', 'RAM Serial Number', hw.ram?.serial]);
    rows.push(['disk', 'SSD Serial Number', hw.ssd?.serial]);
    if (battery) rows.push(['battery', 'Battery Serial Number', hw.battery?.serial]);
  }
  rows.push(['building', 'Board Serial Number', id.boardSerial]);
  rows.push(['building', 'BIOS Version', (id.biosVersion || '') + ' · ' + (id.biosDate || '')]);

  const grid = $('#values-grid');
  grid.classList.toggle('compact', rows.length > 14);
  grid.innerHTML = rows.map(r => valueRow(r[0], r[1], r[2] ?? '')).join('');
  $('#customize-trail').textContent = active ? 'Saved for the next spoof' : (advanced ? 'Company · Model · Serial' : 'Machine · Serial numbers');

  renderStateCard();
  $('#toggle-clean').checked = !!snap.cleanTraces;
  $('#toggle-clean').disabled = busy;

  renderStartButton();
  const revert = $('#btn-revert');
  revert.disabled = !active || busy;
}

function renderStateCard() {
  const host = $('#state-card');
  if (!snap.active) {
    host.hidden = true;
    host.innerHTML = '';
  } else {
    host.hidden = false;
    const applied = Number(snap.kernelApplied || 0);
    const smbios = (applied & 0x1f) !== 0;
    const disk = (applied & 0x20) !== 0;
    const nic = (applied & 0x80) !== 0;
    host.innerHTML = `<div class="active-card">
      <div class="active-top">
        <div class="active-shield"><span class="nav-ic">${svg('shield')}</span></div>
        <div style="min-width:0;flex:1">
          <div class="active-title">Already Spoofed</div>
          <div class="active-sub">Windows and Roblox see this identity while the spoof is active.</div>
        </div>
        <button class="btn primary" id="btn-launch-spoofed" ${busy ? 'disabled' : ''}>
          <span class="nav-ic">${svg('play')}</span><span>Launch Roblox</span>
        </button>
      </div>
      <div class="active-bottom">
        <div class="kernel-line">
          <span class="dot"></span>
          <span>${snap.kernelValid ? 'Kernel payload resident in pool memory — values are live' : 'Kernel values applied (one-shot driver) — restart restores them'}</span>
        </div>
        <div class="chips">
          <span class="chip ${smbios ? 'ok' : ''}"><span class="nav-ic">${svg(smbios ? 'check' : 'info')}</span>SMBIOS</span>
          <span class="chip ${disk ? 'ok' : ''}"><span class="nav-ic">${svg(disk ? 'check' : 'info')}</span>Disk</span>
          <span class="chip ${nic ? 'ok' : ''}"><span class="nav-ic">${svg(nic ? 'check' : 'info')}</span>MAC</span>
        </div>
      </div>
    </div>`;
    $('#btn-launch-spoofed').addEventListener('click', () => requestSpoofedLaunch());
  }
}

function holdButtonHTML(id, iconName, title, sub, disabled) {
  const circumference = 2 * Math.PI * 10.5;
  return `<span class="start-fill"></span>
    <span class="start-content">
      <span class="hold-ring">
        <svg viewBox="0 0 26 26"><circle class="ring-bg" cx="13" cy="13" r="10.5" fill="none" stroke-width="2.6"/><circle class="ring-fg" cx="13" cy="13" r="10.5" fill="none" stroke-width="2.6" stroke-dasharray="${circumference.toFixed(2)}" stroke-dashoffset="${circumference.toFixed(2)}"/></svg>
        <span class="nav-ic">${svg(iconName)}</span>
      </span>
      <span class="start-texts"><span class="start-title">${esc(title)}</span><span class="start-sub">${esc(sub)}</span></span>
    </span>`;
}

function renderStartButton() {
  const btn = $('#btn-start');
  const active = !!snap.active;
  if (active) {
    btn.disabled = busy;
    btn.innerHTML = `<span class="start-content">
      <span class="hold-ring" style="background:rgba(255,255,255,.2);border-radius:50%"><span class="nav-ic">${svg('refresh')}</span></span>
      <span class="start-texts"><span class="start-title">Start Spoof</span><span class="start-sub">Spoof again with a new identity</span></span>
    </span>`;
  } else {
    btn.disabled = busy;
    btn.onpointerdown = null;
    btn.onpointerup = null;
    btn.onpointercancel = null;
    btn.onlostpointercapture = null;
    btn.innerHTML = `<span class="start-content">
      <span class="hold-ring" style="background:rgba(255,255,255,.2);border-radius:50%"><span class="nav-ic">${svg('wand')}</span></span>
      <span class="start-texts"><span class="start-title">Start Spoof</span><span class="start-sub">${busy ? 'Spoof in progress…' : 'Review the warning, then hold to spoof'}</span></span>
    </span>`;
  }
}

function bindHold(btn, mode, enabled) {
  if (!enabled) return;
  btn.onpointerdown = ev => {
    if (ev.button !== undefined && ev.button !== 0) return;
    if (busy || hold) return;
    ev.preventDefault();
    try { btn.setPointerCapture(ev.pointerId); } catch (_) {}
    hold = { mode, btn, start: performance.now(), raf: 0, progress: 0, pointerId: ev.pointerId };
    tickHold();
  };
  btn.onpointerup = ev => endHold(btn, ev, false);
  btn.onpointercancel = ev => endHold(btn, ev, true);
  btn.onlostpointercapture = ev => {
    if (hold && hold.btn === btn && !hold.done) {
      if (ev.pointerId !== undefined && hold.pointerId !== undefined && ev.pointerId !== hold.pointerId) return;
      cancelHold();
      renderStartButton();
      if (confirmOpen) renderConfirm();
      if (warningOpen) renderWarning();
    }
  };
}

function tickHold() {
  if (!hold) return;
  const t = Math.min(1, (performance.now() - hold.start) / 3000);
  hold.progress = t;
  const btn = hold.btn;
  const fill = btn.querySelector('.start-fill');
  if (fill) fill.style.width = (t * 100).toFixed(1) + '%';
  const ring = btn.querySelector('.ring-fg');
  if (ring) {
    const c = 2 * Math.PI * 10.5;
    ring.style.strokeDashoffset = (c * (1 - t)).toFixed(2);
  }
  const sub = btn.querySelector('.start-sub');
  if (sub) sub.textContent = 'Keep holding… ' + Math.max(0, 3 * (1 - t)).toFixed(1) + 's';
  if (t >= 1) {
    const mode = hold.mode;
    hold.done = true;
    hold = null;
    if (mode === 'confirm') {
      confirmOpen = false;
      renderConfirm();
      if (!busy) beginFlow('spoof');
    } else if (mode === 'warning') {
      warningOpen = false;
      renderWarning();
      if (!busy) beginFlow('spoof');
    }
    return;
  }
  hold.raf = requestAnimationFrame(tickHold);
}

function cancelHold() {
  if (!hold) return;
  cancelAnimationFrame(hold.raf);
  hold = null;
}

function endHold(btn, ev, cancelled) {
  if (!hold || hold.btn !== btn) return;
  if (ev.pointerId !== undefined && hold.pointerId !== undefined && ev.pointerId !== hold.pointerId) return;
  if (hold.done) return;
  cancelHold();
  renderStartButton();
  if (confirmOpen) renderConfirm();
  if (warningOpen) renderWarning();
}

function renderConfirm() {
  const host = $('#overlay-confirm');
  if (!confirmOpen) {
    host.classList.add('hidden');
    host.innerHTML = '';
    return;
  }
  host.classList.remove('hidden');
  host.innerHTML = `<div class="modal confirm-modal">
    <div class="confirm-badge"><span class="nav-ic">${svg('refresh')}</span></div>
    <div class="confirm-title">You already spoofed</div>
    <div class="confirm-text">Do you want to spoof again? This replaces your current spoof with a brand-new identity.</div>
    <button class="start-btn" id="confirm-hold">${holdButtonHTML('confirm', 'check', 'Yes, Spoof', 'Press and hold for 3 seconds', false)}</button>
    <button class="cancel-link" id="confirm-cancel">Cancel</button>
  </div>`;
  const btn = $('#confirm-hold');
  bindHold(btn, 'confirm', true);
  $('#confirm-cancel').addEventListener('click', () => {
    cancelHold();
    confirmOpen = false;
    renderConfirm();
  });
}

function renderWarning() {
  const host = $('#overlay-warning');
  if (!host) return;
  if (!warningOpen) {
    host.classList.add('hidden');
    host.innerHTML = '';
    return;
  }
  host.classList.remove('hidden');
  host.innerHTML = `<div class="modal confirm-modal warning-modal">
    <div class="confirm-badge warning"><span class="nav-ic">${svg('warning')}</span></div>
    <div class="confirm-title">Before you spoof</div>
    <div class="confirm-text">Windows will see the new values above. A hard restart reverts every change until you spoof again.</div>
    <div class="check-row warning-check" id="warning-ack-row">
      <span class="check-box ${warningAck ? 'checked' : ''}"><span class="nav-ic">${svg('check')}</span></span>
      <span>I know that a hard restart will revert every changes</span>
    </div>
    <button class="start-btn" id="warning-hold" ${warningAck && !busy ? '' : 'disabled'}>${holdButtonHTML('warning', 'wand', 'Spoof Now', warningAck ? 'Press and hold for 3 seconds' : 'Check the box above first', !warningAck)}</button>
    <button class="cancel-link" id="warning-cancel">Cancel</button>
  </div>`;
  $('#warning-ack-row').addEventListener('click', () => {
    warningAck = !warningAck;
    renderWarning();
  });
  bindHold($('#warning-hold'), 'warning', warningAck && !busy);
  $('#warning-cancel').addEventListener('click', () => {
    cancelHold();
    warningOpen = false;
    renderWarning();
  });
}

/* ------------------------------------------------------------------ */
/* Accounts                                                            */
/* ------------------------------------------------------------------ */

function initialsFor(acc) {
  const src = (acc.displayName || acc.username || '?').trim();
  const parts = src.split(/\s+/).slice(0, 2).map(p => p[0] || '');
  return (parts.join('') || '?').toUpperCase();
}

function avatarHTML(acc) {
  const cached = acc.avatarFile ? avatarUrls.get(acc.avatarFile) : null;
  if (cached) return `<div class="avatar"><img src="${esc(cached)}" alt=""></div>`;
  return `<div class="avatar" data-avatar-file="${esc(acc.avatarFile || '')}">${esc(initialsFor(acc))}</div>`;
}

function loadAvatars() {
  if (!snap) return;
  for (const acc of snap.accounts) {
    if (!acc.avatarFile || avatarUrls.has(acc.avatarFile)) continue;
    const file = acc.avatarFile;
    invoke('avatar_data', { avatarsDir: snap.avatarsDir, file }).then(bytes => {
      if (Array.isArray(bytes) && bytes.length > 0) {
        const blob = new Blob([new Uint8Array(bytes)], { type: 'image/png' });
        const url = URL.createObjectURL(blob);
        avatarUrls.set(file, url);
        $$(`[data-avatar-file="${CSS.escape(file)}"]`).forEach(node => {
          node.innerHTML = `<img src="${url}" alt="">`;
          node.removeAttribute('data-avatar-file');
        });
      }
    }).catch(() => {});
  }
}

function renderAccounts() {
  if (!snap) return;
  const list = $('#accounts-list');
  if (snap.accounts.length === 0) {
    list.innerHTML = `<div class="empty-state">
      <div class="empty-icon"><span class="nav-ic">${svg('people')}</span></div>
      <div class="empty-title">No saved accounts</div>
      <div class="empty-text">Import a .ROBLOSECURITY cookie to save an account here.<br>Cookies are encrypted on this PC with Windows DPAPI.</div>
    </div>`;
    return;
  }
  list.innerHTML = snap.accounts.map(acc => `<div class="account-row">
    ${avatarHTML(acc)}
    <div class="account-info">
      <div class="account-name">${esc(acc.displayName || acc.username)}</div>
      <div class="account-user">@${esc(acc.username)}</div>
    </div>
    <div class="account-actions">
      <button class="btn primary" data-acc-launch="${acc.id}" ${busy ? 'disabled' : ''}>
        <span class="nav-ic">${svg('play')}</span><span>Launch Roblox</span>
      </button>
      <button class="icon-btn" data-acc-delete="${acc.id}" title="Remove account"><span class="nav-ic">${svg('trash')}</span></button>
    </div>
  </div>`).join('');
  loadAvatars();
  $$('[data-acc-launch]', list).forEach(btn => btn.addEventListener('click', () => launchRoblox(Number(btn.dataset.accLaunch))));
  $$('[data-acc-delete]', list).forEach(btn => btn.addEventListener('click', async () => {
    if (busy) return;
    try {
      snap = await invoke('remove_account', { id: Number(btn.dataset.accDelete) });
      renderAll();
    } catch (e) {
      showBanner('error', 'Could not remove the account: ' + e);
    }
  }));
}

function requestSpoofedLaunch() {
  if (!snap || busy) return;
  if (!snap.accounts || snap.accounts.length === 0) {
    launchRoblox(0);
  } else {
    launchPickerOpen = true;
    renderLaunchPicker();
  }
}

function closeLaunchPicker() {
  launchPickerOpen = false;
  const host = $('#overlay-launch');
  if (!host) return;
  host.classList.add('hidden');
  host.innerHTML = '';
}

function renderLaunchPicker() {
  const host = $('#overlay-launch');
  if (!host) return;
  if (!launchPickerOpen) {
    host.classList.add('hidden');
    host.innerHTML = '';
    return;
  }
  host.classList.remove('hidden');
  const accounts = (snap && snap.accounts) || [];
  const list = accounts.length === 0
    ? `<div class="launch-empty">
        <span class="nav-ic">${svg('people')}</span>
        <div>
          <div class="launch-empty-title">No saved accounts</div>
          <div class="launch-empty-text">Add one from the Accounts tab, or launch without an account.</div>
        </div>
      </div>`
    : accounts.map(acc => `<button class="launch-account" data-launch-account="${acc.id}">
        ${avatarHTML(acc)}
        <span class="launch-account-info">
          <span class="launch-account-name">${esc(acc.displayName || acc.username)}</span>
          <span class="launch-account-user">@${esc(acc.username)}</span>
        </span>
        <span class="nav-ic">${svg('play')}</span>
      </button>`).join('');
  host.innerHTML = `<div class="modal launch-modal">
    <div class="modal-head">
      <div>
        <div class="modal-title">Launch Roblox as</div>
        <div class="modal-sub">${snap && snap.active ? 'Pick an account to open Roblox with, or launch without one. Your spoof stays active.' : 'Pick an account to open Roblox with, or launch without one.'}</div>
      </div>
      <button class="icon-btn modal-close" id="launch-x"><span class="nav-ic">${svg('x')}</span></button>
    </div>
    <div class="launch-body">
      <div class="launch-list">${list}</div>
      <div class="launch-actions">
        <button class="btn" id="launch-none"><span class="nav-ic">${svg('play')}</span><span>Launch without an account</span></button>
        <span class="spacer"></span>
        <button class="btn" id="launch-cancel">Cancel</button>
      </div>
    </div>
  </div>`;
  loadAvatars();
  $('#launch-x').addEventListener('click', closeLaunchPicker);
  $('#launch-cancel').addEventListener('click', closeLaunchPicker);
  $('#launch-none').addEventListener('click', () => {
    closeLaunchPicker();
    launchRoblox(0);
  });
  $$('[data-launch-account]', host).forEach(btn => btn.addEventListener('click', () => {
    const id = Number(btn.dataset.launchAccount);
    closeLaunchPicker();
    launchRoblox(id);
  }));
}

async function launchRoblox(accountId) {
  if (busy) return;
  const id = Number(accountId) || 0;
  try {
    const res = await invoke('launch_roblox', { accountId: id });
    if (!res.ok) {
      showBanner('error', res.error || 'Could not launch Roblox.');
      return;
    }
    if (flow && flow.phase === 'success' && flow.kind === 'spoof') {
      flow = null;
      renderFlowOverlay();
    }
    snap = await invoke('snapshot');
    renderAll();
    const acc = snap.accounts.find(a => a.id === id);
    const who = acc ? (acc.displayName || acc.username) : '';
    if (snap.active) {
      showBanner('success', acc ? `Roblox opened as ${who} — home screen with your spoofed identity.` : 'Roblox opened — home screen with your spoofed identity.');
    } else {
      showBanner('info', acc ? `Roblox opened as ${who}. Start a spoof first to launch with a new identity.` : 'Roblox opened. Start a spoof first to launch with a new identity.');
    }
  } catch (e) {
    showBanner('error', 'Could not launch Roblox: ' + e);
  }
}

/* ------------------------------------------------------------------ */
/* Flow overlay                                                        */
/* ------------------------------------------------------------------ */

function lastLog() {
  return flow && flow.logs.length > 0 ? flow.logs[flow.logs.length - 1] : null;
}

function beginFlow(kind) {
  if (busy) return;
  busy = true;
  flow = { kind, phase: 'running', progress: 0.02, logs: [], error: '' };
  hideBanner();
  renderSpoof();
  renderFlowOverlay();
  const call = kind === 'spoof' ? invoke('start_spoof') : invoke('start_revert');
  call.catch(e => {
    busy = false;
    flow = { kind, phase: 'failed', progress: 0, logs: [], error: String(e) };
    renderSpoof();
    renderFlowOverlay();
  });
}

function handleWapiEvent(ev) {
  const kind = Number(ev.kind);
  const text = ev.text || '';
  const value = Number(ev.value || 0);
  if (!flow) {
    if (kind >= 4) refresh();
    return;
  }
  if (kind === 0) {
    flow.logs.push({ text, detail: '', state: 'running' });
  } else if (kind === 1) {
    const last = lastLog();
    if (last) { last.state = 'done'; last.detail = text; }
  } else if (kind === 2) {
    const last = lastLog();
    if (last) { last.state = 'failed'; last.detail = text; }
  } else if (kind === 3) {
    flow.progress = Math.max(0, Math.min(1, value));
  } else if (kind === 4) {
    flow.phase = 'success';
    flow.progress = 1;
    busy = false;
    finishFlow();
    return;
  } else if (kind === 5) {
    flow.phase = 'failed';
    flow.error = text || 'Unknown error';
    busy = false;
    renderSpoof();
    renderFlowOverlay();
    refresh();
    return;
  }
  renderFlowOverlay();
}

async function finishFlow() {
  const kind = flow.kind;
  await refresh();
  if (!flow) return;
  if (kind === 'revert') {
    flow = null;
    busy = false;
    renderFlowOverlay();
    renderSpoof();
    showBanner('success', 'Spoof reverted. Your real machine values are back.');
  } else {
    busy = false;
    renderSpoof();
    renderFlowOverlay();
  }
}

function flowLogHTML(log) {
  let stateIcon = '<span class="spinner"></span>';
  if (log.state === 'done') stateIcon = `<span class="nav-ic">${svg('check')}</span>`;
  else if (log.state === 'failed') stateIcon = `<span class="nav-ic">${svg('x')}</span>`;
  return `<div class="flow-log ${log.state}">
    <span class="log-state">${stateIcon}</span>
    <span class="log-body">
      <div class="log-text">${esc(log.text)}</div>
      ${log.detail ? `<div class="log-detail">${esc(log.detail)}</div>` : ''}
    </span>
  </div>`;
}

function renderFlowOverlay() {
  const host = $('#overlay-flow');
  if (!flow) {
    host.classList.add('hidden');
    host.innerHTML = '';
    return;
  }
  host.classList.remove('hidden');
  if (flow.phase === 'failed') {
    host.innerHTML = `<div class="modal flow-failed">
      <div class="big-badge fail"><span class="nav-ic">${svg('x')}</span></div>
      <div class="success-title">${flow.kind === 'spoof' ? 'Spoof failed' : 'Revert failed'}</div>
      <div class="fail-text">${esc(flow.error || 'Unknown error')}</div>
      <div class="modal-actions"><button class="btn primary" id="flow-close">Close</button></div>
    </div>`;
    $('#flow-close').addEventListener('click', () => {
      flow = null;
      renderFlowOverlay();
      renderSpoof();
    });
    return;
  }
  if (flow.phase === 'success' && flow.kind === 'spoof') {
    const id = snap ? snap.identity : {};
    const adv = !!(snap && snap.advanced);
    const lines = [
      ['MAC Address', id.macAddress || ''],
      ['Machine GUID', id.machineGuid || ''],
      ['Serial Number', id.serialNumber || ''],
    ];
    if (adv && id.hardware) {
      lines.push(['CPU', brandString(id.hardware.cpu?.company, id.hardware.cpu?.model)]);
      lines.push(['GPU', brandString(id.hardware.gpu?.company, id.hardware.gpu?.model)]);
    }
    host.innerHTML = `<div class="modal flow-success">
      <div class="big-badge ok"><span class="nav-ic">${svg('check')}</span></div>
      <div class="success-title">Spoof successful</div>
      <div class="success-sub">Launch Roblox now?</div>
      <div class="summary-box">
        ${lines.map(l => `<div class="summary-row"><span class="summary-label">${esc(l[0])}</span><span class="summary-value" title="${esc(l[1])}">${esc(l[1])}</span></div>`).join('')}
      </div>
      <div class="modal-actions">
        <button class="btn primary" id="flow-launch"><span class="nav-ic">${svg('play')}</span><span>Launch Roblox</span></button>
        <button class="btn" id="flow-finish">Finish</button>
      </div>
    </div>`;
    $('#flow-launch').addEventListener('click', () => requestSpoofedLaunch());
    $('#flow-finish').addEventListener('click', () => {
      flow = null;
      renderFlowOverlay();
    });
    return;
  }
  const pct = Math.round((flow.progress || 0) * 100);
  const c = 2 * Math.PI * 46;
  const offset = c * (1 - (flow.progress || 0));
  host.innerHTML = `<div class="modal flow-modal">
    <div class="flow-ring">
      <svg viewBox="0 0 112 112">
        <defs><linearGradient id="flowGrad" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#7d6eff"/><stop offset="1" stop-color="#ba75ff"/></linearGradient></defs>
        <circle class="ring-bg" cx="56" cy="56" r="46" fill="none" stroke-width="8"/>
        <circle class="ring-fg" cx="56" cy="56" r="46" fill="none" stroke-width="8" stroke-dasharray="${c.toFixed(2)}" stroke-dashoffset="${offset.toFixed(2)}"/>
      </svg>
      <div class="flow-percent">${pct}%</div>
    </div>
    <div class="flow-kind">${flow.kind === 'spoof' ? 'SPOOFING' : 'REVERTING'}</div>
    <div class="flow-title">${flow.kind === 'spoof' ? 'Spoofing this PC' : 'Reverting changes'}</div>
    <div class="flow-sub">${flow.kind === 'spoof' ? 'Applying a new machine identity to Windows.' : 'Putting your real machine values back.'}</div>
    <div class="flow-logs" id="flow-logs">${flow.logs.map(flowLogHTML).join('')}</div>
  </div>`;
  const logs = $('#flow-logs');
  if (logs) logs.scrollTop = logs.scrollHeight;
}

/* ------------------------------------------------------------------ */
/* Customize Value dialog                                              */
/* ------------------------------------------------------------------ */

const FIELD_SPECS = {};
function defField(n, label, get, set, reroll = false) {
  FIELD_SPECS[n] = { label, get, set, reroll };
}

defField(0, 'MACHINE GUID', id => id.machineGuid, (id, v) => { id.machineGuid = v; }, true);
defField(1, 'SERIAL NUMBER', id => id.serialNumber, (id, v) => { id.serialNumber = v; }, true);
defField(2, 'MAC ADDRESS', id => id.macAddress, (id, v) => { id.macAddress = v; }, true);
defField(3, 'HOSTNAME', id => id.hostname, (id, v) => { id.hostname = v; }, true);
defField(4, 'SYSTEM MANUFACTURER', id => id.systemManufacturer, (id, v) => { id.systemManufacturer = v; });
defField(5, 'SYSTEM MODEL', id => id.systemModel, (id, v) => { id.systemModel = v; });
defField(6, 'BOARD SERIAL NUMBER', id => id.boardSerial, (id, v) => { id.boardSerial = v; }, true);
defField(7, 'BIOS VERSION', id => id.biosVersion, (id, v) => { id.biosVersion = v; }, true);
defField(8, 'BIOS DATE (MM/DD/YYYY)', id => id.biosDate, (id, v) => { id.biosDate = v; }, true);
defField(9, 'CPU COMPANY', id => id.hardware.cpu.company, (id, v) => { id.hardware.cpu.company = v; });
defField(10, 'CPU MODEL', id => id.hardware.cpu.model, (id, v) => { id.hardware.cpu.model = v; });
defField(11, 'CPU SERIAL NUMBER (PROCESSOR ID, 16 HEX)', id => id.hardware.cpu.serial, (id, v) => { id.hardware.cpu.serial = v; }, true);
defField(12, 'GPU COMPANY', id => id.hardware.gpu.company, (id, v) => { id.hardware.gpu.company = v; });
defField(13, 'GPU MODEL', id => id.hardware.gpu.model, (id, v) => { id.hardware.gpu.model = v; });
defField(14, 'GPU SERIAL NUMBER', id => id.hardware.gpu.serial, (id, v) => { id.hardware.gpu.serial = v; }, true);
defField(15, 'RAM COMPANY', id => id.hardware.ram.company, (id, v) => { id.hardware.ram.company = v; });
defField(16, 'RAM MODEL', id => id.hardware.ram.model, (id, v) => { id.hardware.ram.model = v; });
defField(17, 'RAM SIZE (GB)', id => String(id.hardware.ramSizeGB ?? ''), (id, v) => {
  const n = parseInt(v, 10);
  if (!Number.isNaN(n)) id.hardware.ramSizeGB = n;
});
defField(18, 'RAM SERIAL NUMBER', id => id.hardware.ram.serial, (id, v) => { id.hardware.ram.serial = v; }, true);
defField(19, 'SSD COMPANY', id => id.hardware.ssd.company, (id, v) => { id.hardware.ssd.company = v; });
defField(20, 'SSD MODEL', id => id.hardware.ssd.model, (id, v) => { id.hardware.ssd.model = v; });
defField(21, 'SSD SERIAL NUMBER', id => id.hardware.ssd.serial, (id, v) => { id.hardware.ssd.serial = v; }, true);
defField(22, 'BATTERY COMPANY', id => id.hardware.battery.company, (id, v) => { id.hardware.battery.company = v; });
defField(23, 'BATTERY MODEL', id => id.hardware.battery.model, (id, v) => { id.hardware.battery.model = v; });
defField(24, 'BATTERY SERIAL NUMBER', id => id.hardware.battery.serial, (id, v) => { id.hardware.battery.serial = v; }, true);

const HARDWARE_SECTIONS = [
  { key: 'cpu', kind: 0, title: 'CPU', company: 9, model: 10, serial: 11 },
  { key: 'gpu', kind: 1, title: 'GPU', company: 12, model: 13, serial: 14 },
  { key: 'ram', kind: 2, title: 'RAM', company: 15, model: 16, serial: 18, size: 17 },
  { key: 'ssd', kind: 3, title: 'SSD', company: 19, model: 20, serial: 21 },
  { key: 'battery', kind: 4, title: 'BATTERY', company: 22, model: 23, serial: 24, batteryOnly: true },
];

const MACHINE_FIELDS = [0, 1, 2, 3, 4, 5, 6, 7, 8];

function modelKindForField(field) {
  for (const s of HARDWARE_SECTIONS) if (s.model === field) return s.kind;
  return null;
}

function openCustomize() {
  if (!snap) return;
  cust = { identity: clone(snap.draft), advanced: !!snap.advanced, error: '' };
  $('#overlay-customize').classList.remove('hidden');
  renderCustomize(0);
}

function closeCustomize() {
  cust = null;
  $('#overlay-customize').classList.add('hidden');
  $('#overlay-customize').innerHTML = '';
}

function fieldHTML(field) {
  const spec = FIELD_SPECS[field];
  const value = spec.get(cust.identity) ?? '';
  const kind = modelKindForField(field);
  return `<div class="cust-field">
    <div class="cust-field-label">${esc(spec.label)}</div>
    <div class="cust-input-row">
      <input class="cust-input" data-field="${field}" value="${esc(value)}" ${kind !== null ? `list="dl-${kind}"` : ''} spellcheck="false" autocomplete="off">
      ${spec.reroll ? `<button class="reroll-btn" data-reroll="${field}" title="Generate a new value"><span class="nav-ic">${svg('refresh')}</span></button>` : ''}
    </div>
  </div>`;
}

function presetChipsHTML(section) {
  const presets = presetsData[section.kind] || [];
  const current = String(cust.identity.hardware[section.key]?.company || '').toLowerCase();
  return `<div class="cust-presets">${presets.map((p, i) =>
    `<button class="preset-chip ${String(p.company).toLowerCase() === current ? 'selected' : ''}" data-preset-kind="${section.kind}" data-preset-index="${i}">${esc(p.label)}</button>`
  ).join('')}</div>`;
}

function datalistsHTML() {
  return HARDWARE_SECTIONS.map(section => {
    const models = [];
    const seen = new Set();
    for (const p of (presetsData[section.kind] || [])) {
      for (const m of (p.models || [])) {
        if (!seen.has(m)) { seen.add(m); models.push(m); }
      }
    }
    return `<datalist id="dl-${section.kind}">${models.map(m => `<option value="${esc(m)}"></option>`).join('')}</datalist>`;
  }).join('');
}

function renderCustomize(scrollPos = 0) {
  if (!cust) return;
  const host = $('#overlay-customize');
  const adv = cust.advanced;
  const battery = !!snap.hasBattery;
  let body = '';
  body += `<div class="cust-section">MACHINE</div>`;
  for (const f of MACHINE_FIELDS) body += fieldHTML(f);
  if (adv) {
    for (const section of HARDWARE_SECTIONS) {
      if (section.batteryOnly && !battery) continue;
      body += `<div class="cust-section">${section.title}</div>`;
      body += presetChipsHTML(section);
      body += fieldHTML(section.company);
      body += fieldHTML(section.model);
      if (section.size !== undefined) body += fieldHTML(section.size);
      body += fieldHTML(section.serial);
    }
  } else {
    body += `<div class="cust-section">SERIAL NUMBERS</div>`;
    for (const section of HARDWARE_SECTIONS) {
      if (section.batteryOnly && !battery) continue;
      body += fieldHTML(section.serial);
    }
  }
  host.innerHTML = `<div class="modal customize-modal">
    <div style="display:flex;flex-direction:column;height:100%">
      <div class="cust-top">
        <div class="modal-head" style="padding:0">
          <div>
            <div class="modal-title">Customize Value</div>
            <div class="modal-sub">Choose what Roblox sees. Defaults spoof the machine identity and serial numbers.</div>
          </div>
          <button class="icon-btn modal-close" id="cust-x"><span class="nav-ic">${svg('x')}</span></button>
        </div>
        <div class="cust-adv-row">
          <label class="switch"><input type="checkbox" id="cust-adv" ${adv ? 'checked' : ''}><span class="slider"></span></label>
          <span class="cust-adv-label">Enable Advanced Settings</span>
          <span class="help-wrap"><span class="help-dot">?</span><span class="help-tip">Enabling these values may break your game rendering.</span></span>
          <span class="cust-adv-trail">${adv ? 'CPU · GPU · RAM · SSD · Battery' : 'MAC · GUID · Serial numbers'}</span>
        </div>
      </div>
      <div class="cust-view" id="cust-view">${body}${datalistsHTML()}</div>
      <div class="cust-error" id="cust-error">${esc(cust.error || '')}</div>
      <div class="cust-footer">
        <button class="btn wand" id="cust-randomize"><span class="nav-ic">${svg('wand')}</span><span>Randomize All</span></button>
        <span class="spacer"></span>
        <button class="btn" id="cust-cancel">Cancel</button>
        <button class="btn primary" id="cust-save">Save</button>
      </div>
    </div>
  </div>`;

  const view = $('#cust-view');
  view.scrollTop = scrollPos;

  $('#cust-x').addEventListener('click', closeCustomize);
  $('#cust-cancel').addEventListener('click', closeCustomize);
  $('#cust-adv').addEventListener('change', ev => {
    cust.advanced = ev.target.checked;
    cust.error = '';
    renderCustomize(0);
  });
  view.addEventListener('input', ev => {
    const input = ev.target.closest('.cust-input');
    if (!input) return;
    const field = Number(input.dataset.field);
    const spec = FIELD_SPECS[field];
    if (spec) spec.set(cust.identity, input.value);
    cust.error = '';
    const errEl = $('#cust-error');
    if (errEl) errEl.textContent = '';
  });
  view.addEventListener('click', async ev => {
    const rerollBtn = ev.target.closest('[data-reroll]');
    if (rerollBtn) {
      const field = Number(rerollBtn.dataset.reroll);
      try {
        cust.identity = await invoke('reroll_field', { identity: cust.identity, field });
        cust.error = '';
        renderCustomize(view.scrollTop);
      } catch (e) { cust.error = String(e); renderCustomize(view.scrollTop); }
      return;
    }
    const chip = ev.target.closest('[data-preset-kind]');
    if (chip) {
      const kind = Number(chip.dataset.presetKind);
      const index = Number(chip.dataset.presetIndex);
      try {
        cust.identity = await invoke('apply_preset', { identity: cust.identity, kind, index });
        cust.error = '';
        renderCustomize(view.scrollTop);
      } catch (e) { cust.error = String(e); renderCustomize(view.scrollTop); }
    }
  });
  $('#cust-randomize').addEventListener('click', async () => {
    try {
      cust.identity = await invoke('randomize_identity', { identity: cust.identity });
      cust.error = '';
      renderCustomize(view.scrollTop);
    } catch (e) { cust.error = String(e); renderCustomize(view.scrollTop); }
  });
  $('#cust-save').addEventListener('click', async () => {
    const err = await invoke('validate_identity', { identity: cust.identity, advanced: cust.advanced, hasBattery: !!snap.hasBattery });
    if (err) {
      cust.error = err;
      const el = $('#cust-error');
      if (el) el.textContent = err;
      return;
    }
    try {
      const next = await invoke('save_customization', { identity: cust.identity, advanced: cust.advanced });
      snap = next;
      const wasActive = !!snap.active;
      closeCustomize();
      renderAll();
      showBanner('success', wasActive ? 'Values saved — spoof again to apply them. The active spoof keeps its current values.' : 'Values saved.');
    } catch (e) {
      cust.error = String(e);
      const el = $('#cust-error');
      if (el) el.textContent = cust.error;
    }
  });
}

/* ------------------------------------------------------------------ */
/* Settings dialog                                                     */
/* ------------------------------------------------------------------ */

const PROBE_HINT = 'Probe loads iQVW64.SYS, resolves ntoskrnl and the SMBIOS globals through the vulnerable driver and validates the table — it writes nothing. Run it after a Windows update to see whether the kernel path still resolves.';

function openSettings() {
  settingsState.open = true;
  $('#overlay-settings').classList.remove('hidden');
  renderSettings();
}

function closeSettings() {
  settingsState.open = false;
  $('#overlay-settings').classList.add('hidden');
  $('#overlay-settings').innerHTML = '';
}

function renderSettings() {
  if (!settingsState.open || !snap) return;
  const host = $('#overlay-settings');
  const env = snap.env || {};
  const payloadText = env.payload ? 'WraithPayload.sys' : (env.realDriver ? "Real's HyperionSpoofer driver" : 'missing');
  const payloadClass = (env.payload || env.realDriver) ? '' : 'danger';
  const kernelText = snap.active ? (snap.kernelValid ? 'active · payload resident' : 'active · one-shot') : 'not spoofed';
  const probeHtml = settingsState.probeText
    ? `<div class="probe-box" id="probe-box">${esc(settingsState.probeText)}</div>`
    : `<div class="probe-box muted">${esc(PROBE_HINT)}</div>`;
  host.innerHTML = `<div class="modal settings-modal">
    <div class="modal-head">
      <div class="modal-title">Settings</div>
      <button class="icon-btn modal-close" id="set-x"><span class="nav-ic">${svg('x')}</span></button>
    </div>
    <div class="settings-body">
      <div class="env-row"><span class="env-label">Vulnerable driver</span><span class="env-value ${env.vulnerableDriver ? '' : 'danger'}">${env.vulnerableDriver ? 'present (iQVW64.SYS)' : 'missing'}</span></div>
      <div class="env-row"><span class="env-label">Kernel payload</span><span class="env-value ${payloadClass}">${esc(payloadText)}</span></div>
      <div class="env-row"><span class="env-label">Memory integrity (HVCI)</span><span class="env-value ${env.hvci ? 'warn' : ''}">${env.hvci ? 'on — may refuse iQVW64' : 'off'}</span></div>
      <div class="env-row"><span class="env-label">Secure Boot</span><span class="env-value">${env.secureBoot ? 'on' : 'off'}</span></div>
      <div class="env-row"><span class="env-label">Kernel state</span><span class="env-value ${snap.active ? 'ok' : ''}">${esc(kernelText)}</span></div>
      <div class="settings-grid">
        <button class="btn primary" id="set-probe" ${settingsState.probing ? 'disabled' : ''}>${settingsState.probing ? 'Probing…' : 'Probe kernel targets'}</button>
        <button class="btn" id="set-folder">Open data folder</button>
        <button class="btn" id="set-bootcheck">Run boot check</button>
        <button class="btn" id="set-revert" ${snap.active && !busy ? '' : 'disabled'}>Revert now</button>
      </div>
      <div class="deep-row">
        <label class="switch"><input type="checkbox" id="set-deep" ${snap.deepDisk ? 'checked' : ''} ${busy ? 'disabled' : ''}><span class="slider"></span></label>
        <span>Deep disk mode</span>
      </div>
      ${probeHtml}
    </div>
    <div class="settings-footer">Wraith Spoofer 1.2.7 · data folder: ${esc(snap.dataFolder || '')}</div>
  </div>`;

  $('#set-x').addEventListener('click', closeSettings);
  $('#set-probe').addEventListener('click', async () => {
    if (settingsState.probing) return;
    settingsState.probing = true;
    settingsState.probeText = 'Probing the kernel path through the vulnerable driver…';
    renderSettings();
    try {
      const res = await invoke('probe');
      settingsState.probeText = (res && res.text) ? res.text : 'Probe failed.';
    } catch (e) {
      settingsState.probeText = 'Probe failed: ' + e;
    }
    settingsState.probing = false;
    renderSettings();
    const box = $('#probe-box');
    if (box) box.scrollTop = 0;
  });
  $('#set-folder').addEventListener('click', () => invoke('open_data_folder').catch(() => {}));
  $('#set-bootcheck').addEventListener('click', async () => {
    try {
      const message = await invoke('boot_check');
      snap = await invoke('snapshot');
      renderAll();
      showBanner('info', message || 'Nothing to restore.');
    } catch (e) {
      showBanner('error', 'Boot check failed: ' + e);
    }
  });
  $('#set-revert').addEventListener('click', () => {
    closeSettings();
    if (snap && snap.active && !busy) beginFlow('revert');
  });
  $('#set-deep').addEventListener('change', async ev => {
    try {
      snap = await invoke('set_flag', { name: 'deepDisk', value: ev.target.checked });
      renderAll();
    } catch (e) {
      showBanner('error', 'Could not save the setting: ' + e);
    }
  });
}

/* ------------------------------------------------------------------ */
/* Cookie import dialog                                                */
/* ------------------------------------------------------------------ */

function openCookieDialog() {
  cookieState = { open: true, busy: false, message: '', tone: '' };
  $('#overlay-cookie').classList.remove('hidden');
  renderCookieDialog();
  const input = $('#cookie-input');
  if (input) input.focus();
}

function closeCookieDialog() {
  cookieState.open = false;
  $('#overlay-cookie').classList.add('hidden');
  $('#overlay-cookie').innerHTML = '';
}

function renderCookieDialog() {
  if (!cookieState.open) return;
  const host = $('#overlay-cookie');
  host.innerHTML = `<div class="modal cookie-modal">
    <div class="modal-head">
      <div class="modal-title">Import Cookie</div>
      <button class="icon-btn modal-close" id="cookie-x"><span class="nav-ic">${svg('x')}</span></button>
    </div>
    <div class="cookie-body">
      <div class="cookie-hint">Paste a .ROBLOSECURITY cookie — the raw value, .ROBLOSECURITY=…, or a full Cookie: header.</div>
      <textarea class="cookie-input" id="cookie-input" spellcheck="false" placeholder="Paste the cookie value here…" ${cookieState.busy ? 'disabled' : ''}></textarea>
      <div class="cookie-msg ${cookieState.tone === 'busy' ? 'busy' : ''}" id="cookie-msg">${esc(cookieState.message || '')}</div>
      <div class="cookie-actions">
        <button class="btn" id="cookie-cancel" ${cookieState.busy ? 'disabled' : ''}>Cancel</button>
        <span class="spacer"></span>
        <button class="btn primary" id="cookie-import" ${cookieState.busy ? 'disabled' : ''}>${cookieState.busy ? 'Checking…' : 'Import'}</button>
      </div>
    </div>
  </div>`;
  $('#cookie-x').addEventListener('click', () => { if (!cookieState.busy) closeCookieDialog(); });
  $('#cookie-cancel').addEventListener('click', () => { if (!cookieState.busy) closeCookieDialog(); });
  $('#cookie-import').addEventListener('click', submitCookie);
  const input = $('#cookie-input');
  input.addEventListener('keydown', ev => {
    if (ev.key === 'Enter' && !ev.shiftKey) { ev.preventDefault(); submitCookie(); }
  });
}

async function submitCookie() {
  if (cookieState.busy) return;
  const input = $('#cookie-input');
  const raw = input ? input.value : '';
  if (!raw.trim()) {
    cookieState.message = 'Paste a cookie first.';
    cookieState.tone = '';
    renderCookieDialog();
    return;
  }
  cookieState.busy = true;
  cookieState.message = 'Checking the cookie with Roblox…';
  cookieState.tone = 'busy';
  renderCookieDialog();
  try {
    const res = await invoke('import_account', { cookie: raw });
    if (res && res.ok) {
      closeCookieDialog();
      snap = await invoke('snapshot');
      renderAll();
      const acc = res.account || {};
      showBanner('success', 'Roblox account added: ' + (acc.displayName || acc.username || '') + ' (@' + (acc.username || '') + ')');
    } else {
      cookieState.busy = false;
      cookieState.message = (res && res.error) ? res.error : 'Import failed.';
      cookieState.tone = '';
      renderCookieDialog();
    }
  } catch (e) {
    cookieState.busy = false;
    cookieState.message = String(e);
    cookieState.tone = '';
    renderCookieDialog();
  }
}

/* ------------------------------------------------------------------ */
/* Global bindings / boot                                              */
/* ------------------------------------------------------------------ */

function bindGlobals() {
  fillIcons(document);
  $('#nav-spoof').addEventListener('click', () => switchTab('spoof'));
  $('#nav-accounts').addEventListener('click', () => switchTab('accounts'));
  $('#btn-settings').addEventListener('click', openSettings);
  $('#btn-customize').addEventListener('click', openCustomize);
  $('#btn-import-open').addEventListener('click', openCookieDialog);
  $('#banner-close').addEventListener('click', hideBanner);
  $('#toggle-clean').addEventListener('change', async ev => {
    if (!snap) return;
    try {
      snap = await invoke('set_flag', { name: 'cleanTraces', value: ev.target.checked });
      renderAll();
    } catch (e) {
      showBanner('error', 'Could not save the setting: ' + e);
      renderSpoof();
    }
  });
  $('#btn-start').addEventListener('click', () => {
    if (!snap || busy) return;
    if (snap.active) {
      confirmOpen = true;
      renderConfirm();
    } else {
      warningOpen = true;
      warningAck = false;
      renderWarning();
    }
  });
  $('#btn-revert').addEventListener('click', () => {
    if (!snap || !snap.active || busy) return;
    beginFlow('revert');
  });
  document.addEventListener('keydown', ev => {
    if (ev.key !== 'Escape') return;
    if (warningOpen) {
      cancelHold();
      warningOpen = false;
      renderWarning();
    }
    else if (launchPickerOpen) closeLaunchPicker();
    else if (cookieState.open && !cookieState.busy) closeCookieDialog();
    else if (cust) closeCustomize();
    else if (settingsState.open) closeSettings();
    else if (confirmOpen) { confirmOpen = false; renderConfirm(); }
    else if (flow) {
      if (flow.phase === 'failed' || (flow.phase === 'success' && flow.kind === 'spoof')) {
        flow = null;
        renderFlowOverlay();
        renderSpoof();
      }
    }
  });
}

async function boot() {
  bindGlobals();
  await refresh();
  if (snap && snap.bootMessage) showBanner('info', snap.bootMessage);
  await listen('wapi-event', event => handleWapiEvent(event.payload || {}));
  renderAll();
}

window.addEventListener('DOMContentLoaded', () => { boot().catch(err => console.error(err)); });

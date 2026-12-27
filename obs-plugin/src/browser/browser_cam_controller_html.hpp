#pragma once

namespace studiocam {

inline const char* studiocam_browser_controller_html() {
    return R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no,viewport-fit=cover" />
<meta name="apple-mobile-web-app-capable" content="yes" />
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent" />
<meta name="mobile-web-app-capable" content="yes" />
<meta name="theme-color" content="#06080d" />
<link rel="manifest" href="/manifest.webmanifest" />
<link rel="icon" href="/icon.svg" type="image/svg+xml" />
<title>StudioCam Controller</title>
<style>
  :root {
    --bg: #06080d;
    --card: #0d131f;
    --card2: #11192a;
    --border: #233048;
    --text: #f8fafc;
    --muted: #94a3b8;
    --cyan: #38bdf8;
    --gold: #facc15;
    --red: #ef4444;
    --green: #00e676;
    --amber: #f59e0b;
  }
  * { box-sizing: border-box; -webkit-tap-highlight-color: transparent; }
  html, body {
    margin: 0; padding: 0; min-height: 100dvh;
    background: var(--bg); color: var(--text);
    font-family: ui-sans-serif, system-ui, -apple-system, Segoe UI, Roboto, sans-serif;
  }
  body {
    padding: max(env(safe-area-inset-top), 10px) max(env(safe-area-inset-right), 12px)
             110px max(env(safe-area-inset-left), 12px);
    max-width: 1280px; margin: 0 auto;
  }
  .topbar {
    display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between;
    gap: 10px; padding: 12px 14px; border-radius: 16px;
    background: var(--card); border: 1px solid var(--border); margin-bottom: 12px;
  }
  .brand { display: flex; align-items: center; gap: 10px; }
  .brand h1 { margin: 0; font-size: 16px; font-weight: 800; letter-spacing: 0.2px; }
  .sub { font-size: 11px; color: var(--muted); font-family: ui-monospace, monospace; }
  .pill {
    border: 1px solid var(--border); background: #161f33; color: var(--text);
    border-radius: 999px; padding: 7px 12px; font-size: 12px; font-weight: 700;
    cursor: pointer; display: inline-flex; align-items: center; gap: 6px; text-decoration: none;
    white-space: nowrap;
  }
  .pill:active { transform: scale(0.97); }
  .pill.live { background: #dc2626; border-color: #fca5a5; color: #fff; }
  .pill.pvw { background: #059669; border-color: #6ee7b7; color: #fff; }
  .pill.warn { background: #92400e; border-color: #fcd34d; color: #fef3c7; }
  .pill.cyan { background: #0c4a6e; border-color: var(--cyan); color: #e0f2fe; }
  .pill.gold { background: var(--gold); border-color: #fde047; color: #000; }
  .pill.active { background: #1d4ed8; border-color: #60a5fa; color: #fff; }

  .pgm-strip {
    display: flex; flex-wrap: wrap; align-items: center; gap: 8px;
    padding: 10px 14px; border-radius: 14px; background: var(--card);
    border: 1px solid var(--border); margin-bottom: 12px;
  }
  .status-box {
    display: inline-flex; align-items: center; gap: 6px;
    padding: 6px 10px; border-radius: 10px; background: #090e17;
    border: 1px solid var(--border); font-size: 12px; font-weight: 700;
  }
  .dot { width: 8px; height: 8px; border-radius: 50%; background: #64748b; }
  .dot.red { background: var(--red); box-shadow: 0 0 8px var(--red); }
  .dot.green { background: var(--green); box-shadow: 0 0 8px var(--green); }

  .grid {
    display: grid; grid-template-columns: 1fr; gap: 12px;
  }
  @media (min-width: 900px) {
    .grid { grid-template-columns: 1.05fr 1.25fr; align-items: start; }
  }
  .card {
    background: var(--card); border: 1px solid var(--border); border-radius: 16px;
    padding: 14px; display: flex; flex-direction: column; gap: 12px;
  }
  .card-head {
    display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between; gap: 8px;
  }
  .card-title {
    font-size: 12px; font-weight: 800; letter-spacing: 0.7px; color: var(--gold); text-transform: uppercase;
  }
  .scenes-grid {
    display: grid; grid-template-columns: repeat(auto-fill, minmax(150px, 1fr)); gap: 8px;
  }
  .scene-tile {
    background: var(--card2); border: 2px solid var(--border); border-radius: 12px;
    padding: 10px; display: flex; flex-direction: column; gap: 8px; cursor: pointer;
    transition: border-color 120ms ease, transform 80ms ease;
  }
  .scene-tile:hover { border-color: #475569; }
  .scene-tile.live { border-color: var(--red); box-shadow: 0 0 14px rgba(239,68,68,.28); }
  .scene-tile.pvw { border-color: var(--green); box-shadow: 0 0 14px rgba(0,230,118,.22); }
  .scene-name {
    font-size: 13px; font-weight: 800; word-break: break-word; line-height: 1.25;
  }
  .scene-actions { display: flex; gap: 5px; }
  .mini-btn {
    flex: 1; border: 1px solid #334155; background: #0b111e; color: #e2e8f0;
    border-radius: 8px; padding: 6px 8px; font-size: 11px; font-weight: 800; cursor: pointer;
    text-align: center;
  }
  .mini-btn.go { background: #991b1b; border-color: #ef4444; color: #fff; }
  .mini-btn.pvw-btn { background: #064e3b; border-color: #10b981; color: #ecfdf5; }
  .mini-btn.on { background: var(--gold); border-color: #fde047; color: #000; }

  .cams-list { display: flex; flex-direction: column; gap: 10px; }
  .cam-card {
    background: var(--card2); border: 1px solid var(--border); border-radius: 14px;
    padding: 12px; display: flex; flex-direction: column; gap: 9px;
  }
  .cam-card.sel { border-color: var(--cyan); box-shadow: 0 0 0 1px rgba(56,189,248,.35); }
  .cam-top { display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between; gap: 8px; }
  .cam-meta { display: flex; flex-wrap: wrap; align-items: center; gap: 6px; font-size: 11px; color: var(--muted); }
  .badge {
    padding: 3px 8px; border-radius: 999px; font-size: 10px; font-weight: 800;
    background: #1e293b; color: #cbd5e1;
  }
  .badge.live { background: var(--red); color: #fff; }
  .badge.pvw { background: var(--green); color: #000; }
  .badge.paused { background: var(--amber); color: #000; }
  .cam-controls { display: flex; flex-wrap: wrap; align-items: center; gap: 6px; }
  .zoom-row {
    display: flex; align-items: center; gap: 8px; font-size: 11px; color: #cbd5e1;
  }
  .zoom-row input[type=range] { flex: 1; accent-color: var(--cyan); }

  .cue-bar { display: flex; flex-wrap: wrap; gap: 6px; }
  .cue-input-row { display: flex; gap: 6px; }
  .field {
    flex: 1; min-width: 0; padding: 9px 11px; border-radius: 10px;
    border: 1px solid #334155; background: #070b13; color: var(--text);
    font-size: 13px; font-family: inherit;
  }

  .ptt-dock {
    position: fixed; left: 0; right: 0; bottom: 0; z-index: 40;
    background: rgba(10, 14, 23, 0.96); backdrop-filter: blur(12px);
    border-top: 1px solid var(--border);
    padding: 10px max(env(safe-area-inset-right), 14px)
             max(env(safe-area-inset-bottom), 10px) max(env(safe-area-inset-left), 14px);
  }
  .ptt-inner {
    max-width: 1256px; margin: 0 auto;
    display: flex; flex-wrap: wrap; align-items: center; gap: 8px;
  }
  .ptt-btn {
    flex: 1; min-width: 190px; border: 1px solid #fb923c; background: #c2410c; color: #fff;
    border-radius: 12px; padding: 11px 16px; font-size: 14px; font-weight: 900;
    cursor: pointer; touch-action: none; user-select: none; text-align: center;
  }
  .ptt-btn.active { background: #dc2626; border-color: #fecaca; box-shadow: 0 0 18px rgba(220,38,38,.55); }
  .vu-wrap {
    width: 110px; height: 10px; background: #090e17; border: 1px solid #263248;
    border-radius: 999px; overflow: hidden;
  }
  .vu-bar { width: 0%; height: 100%; background: var(--green); transition: width 40ms linear; }
  select.sel-box {
    background: #0b111e; color: #f8fafc; border: 1px solid #334155;
    border-radius: 10px; padding: 8px 10px; font-size: 12px; font-weight: 700;
  }
  .empty-state {
    padding: 18px; border-radius: 12px; border: 1px dashed #334155; text-align: center;
    color: var(--muted); font-size: 12px; line-height: 1.5;
  }
</style>
</head>
<body>
  <div class="topbar">
    <div class="brand">
      <svg width="28" height="28" viewBox="0 0 64 64">
        <circle cx="32" cy="32" r="26" fill="none" stroke="#ef4444" stroke-width="6"/>
        <circle cx="32" cy="32" r="10" fill="#38bdf8"/>
      </svg>
      <div>
        <h1>StudioCam Browser Controller</h1>
        <div class="sub" id="connSub">Connecting to OBS StudioCam Hub...</div>
      </div>
    </div>
    <div style="display:flex;flex-wrap:wrap;gap:6px;align-items:center;">
      <span id="wsBadge" class="pill warn"><span class="dot" style="background:var(--amber);"></span>CONNECTING</span>
      <a href="/" class="pill cyan">Open Camera</a>
      <button id="fullBtn" class="pill" onclick="toggleFullscreen()">FULL</button>
    </div>
  </div>

  <div class="pgm-strip">
    <div class="status-box"><span class="dot red"></span>PGM: <span id="pgmLbl">--</span></div>
    <div class="status-box"><span class="dot green"></span>PVW: <span id="pvwLbl">--</span></div>
    <button id="studioBtn" class="pill" onclick="sendObsCmd('toggle_studio_mode')">Studio Mode: OFF</button>
    <button id="cutBtn" class="pill gold" onclick="sendObsCmd('transition')">CUT / TRANS</button>
    <button id="streamBtn" class="pill" onclick="toggleStream()">Stream: OFF</button>
    <button id="recBtn" class="pill" onclick="toggleRec()">Rec: OFF</button>
  </div>

  <div class="grid">
    <div class="card">
      <div class="card-head">
        <div class="card-title">OBS Scenes</div>
        <button id="tapModeBtn" class="pill" style="padding:5px 10px;font-size:11px;" onclick="toggleTapMode()">Tap Tile: PVW (2x LIVE)</button>
      </div>
      <div id="scenesGrid" class="scenes-grid">
        <div class="empty-state">Waiting for OBS scene list...</div>
      </div>

      <div class="card-title" style="margin-top:4px;">Director Quick Cues</div>
      <div class="cue-bar" id="quickCueBar"></div>
      <div class="cue-input-row">
        <input id="customCueInput" class="field" placeholder="Send cue to selected camera (e.g. Hold tight 5s)" onkeydown="if(event.key==='Enter')sendCustomCue()" />
        <button class="pill active" onclick="sendCustomCue()">Send Cue</button>
      </div>
    </div>

    <div class="card">
      <div class="card-head">
        <div class="card-title">Connected Cameras & Remote PTZ</div>
        <span id="camCountLbl" class="sub">0 cameras</span>
      </div>
      <div id="camsList" class="cams-list">
        <div class="empty-state">
          No cameras paired yet.<br/>
          Open <strong>Open Camera</strong> on any phone or browser tab.
        </div>
      </div>
    </div>
  </div>

  <div class="ptt-dock">
    <div class="ptt-inner">
      <select id="targetSelect" class="sel-box" onchange="selectedDeviceId=this.value;renderCameras()"></select>
      <button id="pttBtn" class="ptt-btn">HOLD TO TALK (SPACE)</button>
      <button id="latchBtn" class="pill" onclick="toggleLatch()">LATCH</button>
      <div class="vu-wrap"><div class="vu-bar" id="vuBar"></div></div>
      <button id="ifbBtn" class="pill pvw" onclick="toggleMonitor()">MONITOR ON</button>
    </div>
  </div>

<div id="pinModal" style="display:none;position:fixed;inset:0;z-index:99;background:rgba(5,7,12,.9);align-items:center;justify-content:center;padding:20px;">
  <div class="card" style="width:min(360px,100%);gap:10px;">
    <strong style="font-size:15px;">Pairing PIN Required</strong>
    <p class="sub" style="margin:0;">Enter the Pairing PIN shown in the OBS StudioCam dock.</p>
    <input id="pinInput" class="field" placeholder="Pairing PIN" autocomplete="off" onkeydown="if(event.key==='Enter')submitPin()" />
    <button class="pill active" style="justify-content:center;" onclick="submitPin()">Connect</button>
  </div>
</div>

<script>
(() => {
  let ws = null;
  // PIN arrives in the QR / dock link (#pin=...), then gets remembered on this device
  const hashPin = new URLSearchParams(location.hash.slice(1)).get('pin');
  if (hashPin) {
    localStorage.setItem('sc_pin', hashPin);
    history.replaceState(null, '', location.pathname);
  }
  let pairingPin = localStorage.getItem('sc_pin') || '';
  let pinRejected = false;
  let lastRxMs = 0;
  let linkOpened = false;
  let linkFails = 0;
  let roster = { scenes: [], cameras: [], programScene: '', previewScene: '', studioMode: false, streaming: false, recording: false };
  let selectedDeviceId = 'ALL';
  let tapDirectLive = false;
  let audioCtx = null;
  let nextAudioTime = 0;
  let monitorOn = true;
  let pttActive = false;
  let latchOn = false;
  let micProc = null;
  let micSource = null;
  let micZeroGain = null;
  let icomSeq = Math.floor(Math.random() * 0x7fffffff);
  const dedupSeen = new Set();
  const dedupOrder = [];
  const quickCues = ['ZOOM IN', 'WIDER', 'HOLD', 'PAN LEFT', 'PAN RIGHT', 'FOCUS CHECK', 'GOING LIVE', 'STAND DOWN'];

  const cueBar = document.getElementById('quickCueBar');
  quickCues.forEach(c => {
    const b = document.createElement('button');
    b.className = 'pill';
    b.style.padding = '5px 10px';
    b.style.fontSize = '11px';
    b.textContent = c;
    b.onclick = () => sendCue(c);
    cueBar.appendChild(b);
  });

  function ensureAudioCtx() {
    if (!audioCtx) {
      const AC = window.AudioContext || window.webkitAudioContext;
      audioCtx = new AC({ sampleRate: 48000, latencyHint: 'interactive' });
    }
    if (audioCtx.state === 'suspended') audioCtx.resume().catch(() => {});
  }
  ['pointerdown', 'touchstart', 'click'].forEach(ev => {
    document.addEventListener(ev, () => ensureAudioCtx(), { passive: true });
  });

  function connectWs() {
    if (ws) { try { ws.close(); } catch (_) {} ws = null; }
    const proto = (location.protocol === 'https:') ? 'wss:' : 'ws:';
    ws = new WebSocket(proto + '//' + location.host + '/ws');
    ws.binaryType = 'arraybuffer';
    pinRejected = false;

    ws.onopen = () => {
      lastRxMs = Date.now();
      linkOpened = true;
      ws.send(JSON.stringify({
        type: 'hello',
        role: 'director',
        pin: pairingPin,
        deviceId: 'web-controller-' + (localStorage.getItem('sc_ctrl_id') || (() => {
          const id = Math.random().toString(36).slice(2, 8);
          localStorage.setItem('sc_ctrl_id', id);
          return id;
        })()),
        name: 'Browser Controller'
      }));
      ws.send(JSON.stringify({ type: 'get_roster' }));
    };

    ws.onmessage = (ev) => {
      lastRxMs = Date.now();
      if (typeof ev.data === 'string') {
        const msg = JSON.parse(ev.data);
        if (msg.type === 'hello_ack') {
          const b = document.getElementById('wsBadge');
          b.className = 'pill pvw';
          b.innerHTML = '<span class="dot green"></span>OBS CONNECTED';
          document.getElementById('connSub').textContent = location.host + ' • Director Link';
        } else if (msg.type === 'auth_error') {
          pinRejected = true;
          document.getElementById('pinInput').value = pairingPin;
          document.getElementById('pinModal').style.display = 'flex';
        } else if (msg.type === 'ping') {
          ws.send(JSON.stringify({ type: 'pong', ts: msg.ts || Date.now() }));
        } else if (msg.type === 'roster_sync') {
          roster = msg;
          renderAll();
        }
      } else if (ev.data instanceof ArrayBuffer) {
        handleBinary(new Uint8Array(ev.data));
      }
    };

    ws.onclose = () => {
      const b = document.getElementById('wsBadge');
      b.className = 'pill warn';
      b.innerHTML = '<span class="dot" style="background:var(--amber);"></span>RECONNECTING';
      // The page loaded but its WebSocket never opens: the certificate is not trusted yet
      if (!linkOpened && ++linkFails === 2 && location.protocol === 'https:') {
        fetch('/health', { cache: 'no-store' })
          .then(r => r.json())
          .then(j => j.httpPort || 47474)
          .catch(() => 47474)
          .then((port) => {
            location.href = 'http://' + location.hostname + ':' + port + '/controller?setup#pin=' + encodeURIComponent(pairingPin);
          });
      }
      setTimeout(() => { if (!pinRejected && (!ws || ws.readyState > 1)) connectWs(); }, 1500);
    };
  }
  connectWs();

  window.submitPin = () => {
    pairingPin = document.getElementById('pinInput').value.trim();
    localStorage.setItem('sc_pin', pairingPin);
    document.getElementById('pinModal').style.display = 'none';
    connectWs();
  };

  // OBS pings every 2s, so silence means the link is dead even if the socket looks open
  setInterval(() => {
    if (ws && ws.readyState === 1 && Date.now() - lastRxMs > 6500) ws.close();
  }, 1000);

  function sendJson(obj) {
    if (ws && ws.readyState === 1) ws.send(JSON.stringify(obj));
  }

  window.sendObsCmd = (action, extra) => {
    sendJson(Object.assign({ type: 'obs_cmd', action }, extra || {}));
    if (action === 'add_camera_to_scene') showControllerNotice('Added camera to current OBS scene');
  };

  window.toggleStream = () => {
    sendObsCmd(roster.streaming ? 'stop_streaming' : 'start_streaming');
  };

  window.toggleRec = () => {
    sendObsCmd(roster.recording ? 'stop_recording' : 'start_recording');
  };

  window.toggleTapMode = () => {
    tapDirectLive = !tapDirectLive;
    document.getElementById('tapModeBtn').textContent = tapDirectLive ? 'Tap Tile: GO LIVE' : 'Tap Tile: PVW (2x LIVE)';
    document.getElementById('tapModeBtn').classList.toggle('live', tapDirectLive);
  };

  function showControllerNotice(msg, isWarn) {
    const sub = document.getElementById('connSub');
    if (!sub) return;
    sub.textContent = msg;
    sub.style.color = isWarn ? '#facc15' : '#6ee7b7';
    clearTimeout(sub._t);
    sub._t = setTimeout(() => {
      sub.textContent = location.host + ' • Director Link';
      sub.style.color = '';
    }, 2400);
  }

  window.sendCue = (cueText) => {
    if (!cueText) return;
    sendJson({
      type: 'director_cue',
      targetDeviceId: selectedDeviceId || 'ALL',
      from: 'Controller',
      cue: cueText,
      pttActive: pttActive
    });
    showControllerNotice('Cue sent: "' + cueText + '"');
  };

  window.sendCustomCue = () => {
    const inp = document.getElementById('customCueInput');
    const txt = inp.value.trim();
    if (!txt) return;
    sendCue(txt);
    inp.value = '';
  };

  function renderAll() {
    document.getElementById('pgmLbl').textContent = roster.programScene || '--';
    document.getElementById('pvwLbl').textContent = roster.previewScene || roster.programScene || '--';

    const sBtn = document.getElementById('studioBtn');
    sBtn.textContent = 'Studio Mode: ' + (roster.studioMode ? 'ON' : 'OFF');
    sBtn.classList.toggle('active', !!roster.studioMode);

    const stBtn = document.getElementById('streamBtn');
    stBtn.textContent = 'Stream: ' + (roster.streaming ? 'LIVE' : 'OFF');
    stBtn.classList.toggle('live', !!roster.streaming);

    const rcBtn = document.getElementById('recBtn');
    rcBtn.textContent = 'Rec: ' + (roster.recording ? 'RECORDING' : 'OFF');
    rcBtn.classList.toggle('live', !!roster.recording);

    renderScenes();
    renderTargetSelect();
    renderCameras();
  }

  function renderScenes() {
    const box = document.getElementById('scenesGrid');
    const list = roster.scenes || [];
    if (!list.length) {
      box.innerHTML = '<div class="empty-state">No OBS scenes found yet.</div>';
      return;
    }
    box.innerHTML = '';
    list.forEach(name => {
      const isLive = name === roster.programScene;
      const isPvw = roster.studioMode && name === roster.previewScene && !isLive;
      const tile = document.createElement('div');
      tile.className = 'scene-tile' + (isLive ? ' live' : (isPvw ? ' pvw' : ''));

      let tapTimer = null;
      tile.onclick = (ev) => {
        if (ev.target.tagName === 'BUTTON') return;
        if (tapDirectLive) {
          sendObsCmd('set_program_scene', { scene: name });
        } else if (tapTimer) {
          clearTimeout(tapTimer); tapTimer = null;
          sendObsCmd('set_program_scene', { scene: name });
        } else {
          tapTimer = setTimeout(() => {
            tapTimer = null;
            sendObsCmd('set_preview_scene', { scene: name });
          }, 220);
        }
      };

      const title = document.createElement('div');
      title.className = 'scene-name';
      title.textContent = name;

      const actions = document.createElement('div');
      actions.className = 'scene-actions';

      const pvwBtn = document.createElement('button');
      pvwBtn.className = 'mini-btn pvw-btn';
      pvwBtn.textContent = 'PVW';
      pvwBtn.onclick = () => sendObsCmd('set_preview_scene', { scene: name });

      const goBtn = document.createElement('button');
      goBtn.className = 'mini-btn go';
      goBtn.textContent = 'GO LIVE';
      goBtn.onclick = () => sendObsCmd('set_program_scene', { scene: name });

      actions.appendChild(pvwBtn);
      actions.appendChild(goBtn);
      tile.appendChild(title);
      tile.appendChild(actions);
      box.appendChild(tile);
    });
  }

  function renderTargetSelect() {
    const sel = document.getElementById('targetSelect');
    const cams = roster.cameras || [];
    const prev = selectedDeviceId;
    sel.innerHTML = '';
    const allOpt = document.createElement('option');
    allOpt.value = 'ALL';
    allOpt.textContent = 'Talk: ALL CAMERAS';
    sel.appendChild(allOpt);
    cams.forEach(c => {
      const opt = document.createElement('option');
      opt.value = c.deviceId;
      opt.textContent = '#' + c.camId + ' ' + c.name;
      sel.appendChild(opt);
    });
    if (prev === 'ALL' || cams.some(c => c.deviceId === prev)) {
      sel.value = prev;
    } else {
      selectedDeviceId = 'ALL';
      sel.value = 'ALL';
    }
  }

  window.renderCameras = function renderCameras() {
    const list = document.getElementById('camsList');
    const cams = roster.cameras || [];
    document.getElementById('camCountLbl').textContent = cams.length + (cams.length === 1 ? ' camera' : ' cameras');
    if (!cams.length) {
      list.innerHTML = '<div class="empty-state">No cameras connected yet.<br/>Open <strong>Open Camera</strong> on your phone or Chrome/Safari tab.</div>';
      return;
    }
    list.innerHTML = '';
    cams.forEach(c => {
      const card = document.createElement('div');
      card.className = 'cam-card' + (selectedDeviceId === c.deviceId ? ' sel' : '');

      const top = document.createElement('div');
      top.className = 'cam-top';

      const titleWrap = document.createElement('div');
      titleWrap.innerHTML = '<strong>#' + c.camId + ' ' + escHtml(c.name) + '</strong> <span class="sub">(' + escHtml(c.os || 'cam') + (c.batteryPct >= 0 ? (' • ' + c.batteryPct + '%') : '') + ')</span>';

      const badges = document.createElement('div');
      badges.style.cssText = 'display:flex;gap:5px;flex-wrap:wrap;align-items:center;';
      const tBadge = document.createElement('span');
      const tally = c.videoPaused ? 'paused' : (c.tally || 'standby');
      tBadge.className = 'badge ' + (tally === 'program' ? 'live' : (tally === 'preview' ? 'pvw' : (tally === 'paused' ? 'paused' : '')));
      tBadge.textContent = tally === 'program' ? 'ON AIR' : (tally === 'preview' ? 'PVW' : (tally === 'paused' ? 'PAUSED' : 'STANDBY'));
      badges.appendChild(tBadge);

      if (c.headsetConnected) {
        const hb = document.createElement('span');
        hb.className = 'badge';
        hb.style.background = '#064e3b'; hb.style.color = '#6ee7b7';
        hb.textContent = 'IFB';
        badges.appendChild(hb);
      }

      top.appendChild(titleWrap);
      top.appendChild(badges);

      const meta = document.createElement('div');
      meta.className = 'cam-meta';
      meta.textContent = (c.sourceName ? ('OBS Source: ' + c.sourceName) : 'Not added to OBS scene yet') + (c.lastAck ? (' • ' + c.lastAck) : '');

      const ctrls = document.createElement('div');
      ctrls.className = 'cam-controls';

      const addBtn = document.createElement('button');
      addBtn.className = 'mini-btn pvw-btn';
      addBtn.textContent = '+ Add to Scene';
      addBtn.onclick = () => sendObsCmd('add_camera_to_scene', { deviceId: c.deviceId });

      const talkBtn = document.createElement('button');
      talkBtn.className = 'mini-btn' + (selectedDeviceId === c.deviceId ? ' on' : '');
      talkBtn.textContent = 'Talk';
      talkBtn.onclick = () => {
        selectedDeviceId = c.deviceId;
        document.getElementById('targetSelect').value = c.deviceId;
        renderCameras();
      };

      const pauseBtn = document.createElement('button');
      pauseBtn.className = 'mini-btn' + (c.videoPaused ? ' on' : '');
      pauseBtn.textContent = c.videoPaused ? 'Resume' : 'Pause';
      pauseBtn.onclick = () => sendJson({ type: 'cam_set', targetDeviceId: c.deviceId, paused: !c.videoPaused });

      ctrls.appendChild(addBtn);
      ctrls.appendChild(talkBtn);
      ctrls.appendChild(pauseBtn);

      [['0.5x', 'ultra_wide'], ['1x', 'wide'], ['2x', 'telephoto']].forEach(([lbl, val]) => {
        const lb = document.createElement('button');
        lb.className = 'mini-btn';
        lb.style.flex = '0 0 auto';
        lb.textContent = lbl;
        lb.onclick = () => sendJson({ type: 'cam_set', targetDeviceId: c.deviceId, lens: val });
        ctrls.appendChild(lb);
      });

      const zoomRow = document.createElement('div');
      zoomRow.className = 'zoom-row';
      const zLbl = document.createElement('span');
      zLbl.textContent = 'Zoom: 1.0x';
      const zSlider = document.createElement('input');
      zSlider.type = 'range'; zSlider.min = '10'; zSlider.max = '60'; zSlider.value = '10';
      zSlider.oninput = () => {
        const z = zSlider.value / 10;
        zLbl.textContent = 'Zoom: ' + z.toFixed(1) + 'x';
        sendJson({ type: 'cam_set', targetDeviceId: c.deviceId, zoom: z, ptz: { zoom: z, panX: 0, panY: 0, autoFrame: false } });
      };
      const afBtn = document.createElement('button');
      afBtn.className = 'mini-btn';
      afBtn.style.flex = '0 0 auto';
      afBtn.textContent = 'Auto-Frame';
      let af = false;
      afBtn.onclick = () => {
        af = !af;
        afBtn.classList.toggle('on', af);
        sendJson({ type: 'cam_set', targetDeviceId: c.deviceId, ptz: { zoom: zSlider.value / 10, panX: 0, panY: 0, autoFrame: af } });
      };
      zoomRow.appendChild(zLbl);
      zoomRow.appendChild(zSlider);
      zoomRow.appendChild(afBtn);

      card.appendChild(top);
      card.appendChild(meta);
      card.appendChild(ctrls);
      card.appendChild(zoomRow);
      list.appendChild(card);
    });
  };

  function escHtml(s) {
    return String(s || '').replace(/[&<>"']/g, ch => ({ '&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;' }[ch]));
  }

  function packMediaFrame(typeByte, flagsByte, payloadBytes) {
    const out = new Uint8Array(16 + payloadBytes.length);
    const dv = new DataView(out.buffer);
    out[0] = 0x53; out[1] = 0x43;
    out[2] = typeByte;
    out[3] = flagsByte;
    const us = Math.floor(performance.now() * 1000);
    dv.setUint32(4, Math.floor(us / 4294967296), false);
    dv.setUint32(8, us >>> 0, false);
    dv.setUint32(12, payloadBytes.length, false);
    out.set(payloadBytes, 16);
    return out;
  }

  function targetCamIdNumeric() {
    if (!selectedDeviceId || selectedDeviceId === 'ALL') return 0;
    const found = (roster.cameras || []).find(c => c.deviceId === selectedDeviceId);
    return found ? (found.camId || 0) : 0;
  }

  function sendIntercomPcmChunk(pcm16Bytes) {
    if (!ws || ws.readyState !== 1) return;
    const si = new Uint8Array(18 + pcm16Bytes.length);
    const dv = new DataView(si.buffer);
    si[0] = 0x53; si[1] = 0x49;
    si[2] = 0x02; // PROTO_VERSION = 2
    si[3] = 0x01 | 0x02 | 0x08; // ptt_active | is_director | pcm16
    dv.setUint32(4, 1000, false); // Distinct Controller Director source ID (avoids seq collision with OBS Dock id=0)
    dv.setUint32(8, targetCamIdNumeric(), false);
    dv.setUint32(12, (icomSeq++) >>> 0, false);
    dv.setUint16(16, pcm16Bytes.length, false);
    si.set(pcm16Bytes, 18);
    ws.send(packMediaFrame(3, 0x20, si));
  }

  let ctrlWorkletReady = false;
  async function ensureCtrlWorklet() {
    if (ctrlWorkletReady || !audioCtx.audioWorklet) return ctrlWorkletReady;
    const code = "class ScCtrlPttProc extends AudioWorkletProcessor{constructor(){super();this.s=false;this.r=sampleRate/48000;this.p=0;this.a=new Int16Array(480);this.l=0;this.q=0;this.port.onmessage=e=>{if(e.data==='stop')this.s=true};}process(i){if(this.s)return false;const x=i[0]&&i[0][0];if(!x||!x.length)return true;const n=x.length;while(this.p<n){const k=Math.floor(this.p),f=this.p-k,s0=x[k],s1=x[k+1<n?k+1:n-1],v=Math.max(-1,Math.min(1,s0+(s1-s0)*f));this.q+=v*v;this.a[this.l++]=v<0?v*32768:v*32767;if(this.l===480){const o=new Int16Array(this.a),rms=Math.sqrt(this.q/480);this.port.postMessage({buf:o.buffer,rms},[o.buffer]);this.l=0;this.q=0;}this.p+=this.r;}this.p-=n;return true;}}registerProcessor('sc-ctrl-ptt-proc',ScCtrlPttProc);";
    const url = URL.createObjectURL(new Blob([code], { type: 'application/javascript' }));
    try { await audioCtx.audioWorklet.addModule(url); ctrlWorkletReady = true; }
    finally { URL.revokeObjectURL(url); }
    return ctrlWorkletReady;
  }

  async function startPtt() {
    if (pttActive) return;
    ensureAudioCtx();
    pttActive = true;
    const btn = document.getElementById('pttBtn');
    btn.classList.add('active');
    btn.textContent = 'TALKING LIVE...';
    sendJson({ type: 'director_cue', targetDeviceId: selectedDeviceId || 'ALL', from: 'Controller', cue: '', pttActive: true });
    try {
      const mstream = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: true, noiseSuppression: true, autoGainControl: true, channelCount: 1 } });
      if (!pttActive) { mstream.getTracks().forEach(t => t.stop()); return; }
      micSource = audioCtx.createMediaStreamSource(mstream);
      micZeroGain = audioCtx.createGain();
      micZeroGain.gain.value = 0; // Strictly zero local sidetone feedback
      let usedWorklet = false;
      if (audioCtx.audioWorklet && typeof AudioWorkletNode !== 'undefined') {
        try {
          if (await ensureCtrlWorklet()) {
            if (!pttActive) { mstream.getTracks().forEach(t => t.stop()); return; }
            const node = new AudioWorkletNode(audioCtx, 'sc-ctrl-ptt-proc', { numberOfInputs: 1, numberOfOutputs: 1, channelCount: 1 });
            node._mstream = mstream;
            node.port.onmessage = (ev) => {
              if (!pttActive || !ws || ws.readyState !== 1 || !ev.data || !ev.data.buf) return;
              const pcm = new Uint8Array(ev.data.buf);
              document.getElementById('vuBar').style.width = Math.min(100, Math.round((ev.data.rms || 0) * 320)) + '%';
              sendIntercomPcmChunk(pcm);
            };
            micProc = node;
            usedWorklet = true;
          }
        } catch (_) { usedWorklet = false; }
      }
      if (!usedWorklet) {
        if (!pttActive) { mstream.getTracks().forEach(t => t.stop()); return; }
        const sp = audioCtx.createScriptProcessor(512, 1, 1);
        sp._mstream = mstream;
        const ratio = (audioCtx.sampleRate || 48000) / 48000.0;
        sp.onaudioprocess = (ev) => {
          if (!pttActive || !ws || ws.readyState !== 1) return;
          const f32 = ev.inputBuffer.getChannelData(0);
          let rms = 0;
          const outLen = Math.max(1, Math.floor(f32.length / ratio));
          const pcm = new Uint8Array(outLen * 2);
          const dv = new DataView(pcm.buffer);
          for (let i = 0; i < outLen; i++) {
            const pos = Math.min(f32.length - 1, i * ratio), idx = Math.floor(pos), frac = pos - idx;
            const s = Math.max(-1, Math.min(1, f32[idx] + (f32[Math.min(f32.length - 1, idx + 1)] - f32[idx]) * frac));
            rms += s * s;
            dv.setInt16(i * 2, Math.floor(s < 0 ? s * 32768 : s * 32767), true);
          }
          document.getElementById('vuBar').style.width = Math.min(100, Math.round(Math.sqrt(rms / outLen) * 320)) + '%';
          for (let off = 0; off < pcm.length; off += 960) {
            sendIntercomPcmChunk(pcm.subarray(off, Math.min(pcm.length, off + 960)));
          }
        };
        micProc = sp;
      }
      micSource.connect(micProc);
      micProc.connect(micZeroGain);
      micZeroGain.connect(audioCtx.destination);
    } catch (e) {
      showControllerNotice('Mic access blocked — allow microphone for Walkie-Talkie', true);
      stopPtt();
    }
  }

  function stopPtt() {
    if (!pttActive) return;
    pttActive = false;
    latchOn = false;
    document.getElementById('latchBtn').classList.remove('active');
    const btn = document.getElementById('pttBtn');
    btn.classList.remove('active');
    btn.textContent = 'HOLD TO TALK (SPACE)';
    document.getElementById('vuBar').style.width = '0%';
    sendJson({ type: 'director_cue', targetDeviceId: selectedDeviceId || 'ALL', from: 'Controller', cue: '', pttActive: false });
    if (micProc) {
      try { if (micProc.port) micProc.port.postMessage('stop'); } catch (_) {}
      try { micProc.disconnect(); micProc._mstream?.getTracks().forEach(t => t.stop()); } catch (_) {}
      micProc = null;
    }
    if (micZeroGain) { try { micZeroGain.disconnect(); } catch (_) {} micZeroGain = null; }
    if (micSource) { try { micSource.disconnect(); } catch (_) {} micSource = null; }
  }

  window.toggleLatch = () => {
    if (latchOn) { stopPtt(); return; }
    latchOn = true;
    document.getElementById('latchBtn').classList.add('active');
    startPtt();
  };

  const pttBtnEl = document.getElementById('pttBtn');
  pttBtnEl.addEventListener('pointerdown', (e) => { e.preventDefault(); if (!latchOn) startPtt(); });
  window.addEventListener('pointerup', () => { if (!latchOn) stopPtt(); });
  window.addEventListener('pointercancel', () => { if (!latchOn) stopPtt(); });
  window.addEventListener('keydown', (e) => {
    if (e.code === 'Space' && !e.repeat && document.activeElement?.tagName !== 'INPUT') {
      e.preventDefault();
      if (!latchOn) startPtt();
    }
  });
  window.addEventListener('keyup', (e) => {
    if (e.code === 'Space' && !latchOn && document.activeElement?.tagName !== 'INPUT') {
      e.preventDefault();
      stopPtt();
    }
  });

  window.toggleMonitor = () => {
    ensureAudioCtx();
    monitorOn = !monitorOn;
    const b = document.getElementById('ifbBtn');
    b.className = 'pill ' + (monitorOn ? 'pvw' : 'warn');
    b.textContent = monitorOn ? 'MONITOR ON' : 'MONITOR OFF';
  };

  function handleBinary(bytes) {
    if (bytes.length < 16 || bytes[0] !== 0x53 || bytes[1] !== 0x43) return;
    if (bytes[2] !== 3 || !monitorOn) return;
    const si = bytes.subarray(16);
    if (si.length <= 18 || si[0] !== 0x53 || si[1] !== 0x49) return;
    const srcId = (si[4] << 24) | (si[5] << 16) | (si[6] << 8) | si[7];
    const seq = ((si[12] << 24) | (si[13] << 16) | (si[14] << 8) | si[15]) >>> 0;
    const key = srcId + ':' + seq;
    if (dedupSeen.has(key)) return;
    dedupSeen.add(key); dedupOrder.push(key);
    if (dedupOrder.length > 128) dedupSeen.delete(dedupOrder.shift());
    ensureAudioCtx();
    const b = document.getElementById('ifbBtn');
    if (b) {
      b.className = 'pill live';
      b.textContent = 'CAM #' + srcId + ' TALKING';
      clearTimeout(b._t);
      b._t = setTimeout(() => {
        b.className = 'pill ' + (monitorOn ? 'pvw' : 'warn');
        b.textContent = monitorOn ? 'MONITOR ON' : 'MONITOR OFF';
      }, 450);
    }
    const pcmBytes = si.subarray(18);
    const samples = pcmBytes.length >> 1;
    if (!samples) return;
    const abuf = audioCtx.createBuffer(1, samples, 48000);
    const ch = abuf.getChannelData(0);
    const dv = new DataView(pcmBytes.buffer, pcmBytes.byteOffset, pcmBytes.byteLength);
    for (let i = 0; i < samples; i++) ch[i] = dv.getInt16(i * 2, true) / 32768.0;
    const srcNode = audioCtx.createBufferSource();
    srcNode.buffer = abuf;
    srcNode.connect(audioCtx.destination);
    if (nextAudioTime - audioCtx.currentTime > 0.08) nextAudioTime = audioCtx.currentTime + 0.015;
    nextAudioTime = Math.max(audioCtx.currentTime, nextAudioTime);
    srcNode.start(nextAudioTime);
    nextAudioTime += abuf.duration;
  }

  function updateFullBtn() {
    const isFs = !!(document.fullscreenElement || document.webkitFullscreenElement);
    const fb = document.getElementById('fullBtn');
    if (fb) {
      fb.textContent = isFs ? 'EXIT' : 'FULL';
      fb.classList.toggle('gold', isFs);
    }
  }
  document.addEventListener('fullscreenchange', updateFullBtn);
  document.addEventListener('webkitfullscreenchange', updateFullBtn);

  window.toggleFullscreen = () => {
    const el = document.documentElement;
    if (document.fullscreenElement || document.webkitFullscreenElement) {
      (document.exitFullscreen || document.webkitExitFullscreen)?.call(document)?.catch?.(() => {});
      return;
    }
    if (el.requestFullscreen) el.requestFullscreen({ navigationUI: 'hide' }).catch(() => {});
    else if (el.webkitRequestFullscreen) el.webkitRequestFullscreen();
  };
})();
</script>
</body>
</html>
)HTML";
}

} // namespace studiocam

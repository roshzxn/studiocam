#pragma once

namespace studiocam {

inline const char* studiocam_browser_html() {
    return R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no,viewport-fit=cover" />
<meta name="apple-mobile-web-app-capable" content="yes" />
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent" />
<title>StudioCam Web Camera</title>
<style>
  :root {
    --bg: #06080d;
    --pill: rgba(17, 22, 34, 0.84);
    --border: rgba(255, 255, 255, 0.18);
    --cyan: #38bdf8;
    --gold: #facc15;
    --red: #ff1e2d;
    --green: #00e676;
    --amber: #f59e0b;
  }
  * { box-sizing: border-box; -webkit-tap-highlight-color: transparent; user-select: none; }
  html, body {
    margin: 0; padding: 0; width: 100%; height: 100dvh; overflow: hidden;
    background: #000; color: #f8fafc; font-family: ui-monospace, SFMono-Regular, Menlo, monospace;
  }
  #stage {
    position: fixed; inset: 0; background: #000; overflow: hidden;
  }
  video#vf {
    position: absolute; inset: 0; width: 100%; height: 100%;
    object-fit: cover; background: #000;
  }
  video#vf.fit { object-fit: contain; }
  #gridCanvas {
    position: absolute; inset: 0; width: 100%; height: 100%; pointer-events: none;
  }
  #tallyFrame {
    position: fixed; inset: 0; pointer-events: none; z-index: 20;
    border: 3px solid #2a2f3a; border-radius: 12px; transition: border-color 120ms ease;
  }
  #tallyFrame.program { border: 7px solid var(--red); box-shadow: inset 0 0 26px rgba(255,30,45,.55); }
  #tallyFrame.preview { border: 6px solid var(--green); box-shadow: inset 0 0 20px rgba(0,230,118,.45); }
  #tallyFrame.lost { border: 6px solid var(--amber); box-shadow: inset 0 0 22px rgba(245,158,11,.5); }

  #hud {
    position: fixed; inset: 0; z-index: 30; pointer-events: none;
    padding: max(env(safe-area-inset-top), 10px) max(env(safe-area-inset-right), 12px)
             max(env(safe-area-inset-bottom), 10px) max(env(safe-area-inset-left), 12px);
    display: flex; flex-direction: column; justify-content: space-between;
  }
  #hud.clean .hud-item { opacity: 0; pointer-events: none; }
  .hud-item { pointer-events: auto; }
  .top-bar {
    display: flex; align-items: center; gap: 6px; flex-wrap: nowrap; overflow-x: auto; scrollbar-width: none;
  }
  .top-bar::-webkit-scrollbar { display: none; }
  .spacer { flex: 1; min-width: 6px; }
  .pill {
    border: 1px solid var(--border); background: var(--pill); color: #fff;
    border-radius: 999px; padding: 6px 10px; font-size: 11px; font-weight: 800;
    white-space: nowrap; cursor: pointer; display: inline-flex; align-items: center; gap: 5px;
  }
  .pill.active { background: rgba(14,27,46,.9); color: var(--cyan); border-color: var(--cyan); }
  .pill.gold { background: rgba(30,41,59,.92); color: var(--gold); border-color: var(--gold); }
  .pill.live { background: var(--red); border-color: #fca5a5; color: #fff; }
  .pill.pvw { background: var(--green); border-color: #86efac; color: #000; }
  .pill.lost { background: #b45309; border-color: #fcd34d; color: #fff; }
  .pill.green { background: rgba(16,185,129,.92); border-color: #6ee7b7; color: #000; }
  .pill.warn { background: rgba(245,158,11,.92); border-color: #fde68a; color: #000; }
  .pill.red { background: rgba(239,68,68,.95); border-color: #fca5a5; color: #fff; }

  .mid-row {
    flex: 1; display: flex; align-items: flex-end; justify-content: space-between; gap: 10px; padding: 8px 0;
  }
  .rail {
    background: rgba(10, 14, 22, 0.72); border: 1px solid rgba(255,255,255,0.14);
    border-radius: 16px; padding: 6px; display: flex; flex-direction: column; gap: 6px;
  }
  .rail.hidden { display: none; }
  .rail-btn {
    border: 1px solid rgba(255,255,255,0.18); background: #161e2e; color: #fff;
    border-radius: 999px; padding: 8px 10px; font-size: 11px; font-weight: 800; cursor: pointer;
    min-width: 58px; text-align: center; touch-action: none;
  }
  .rail-btn.on { background: var(--gold); color: #000; border-color: #fde047; }
  .rail-btn.blue { background: #1d4ed8; border-color: #60a5fa; }
  .rail-btn.orange { background: #c2410c; border-color: #fb923c; }
  .rail-btn.red { background: #dc2626; border-color: #fca5a5; }
  .rail-btn.green { background: #10b981; color: #000; border-color: #6ee7b7; }

  .vu-wrap { width: 100%; height: 6px; background: #0f172a; border-radius: 4px; overflow: hidden; }
  .vu-bar { width: 0%; height: 100%; background: #10b981; transition: width 50ms linear; }

  #sceneBar {
    display: flex; align-items: center; gap: 6px; max-width: 65vw; overflow-x: auto;
    background: rgba(10,14,22,.82); border: 1px solid rgba(255,255,255,.15);
    border-radius: 999px; padding: 5px 10px; scrollbar-width: none;
  }
  #sceneBar.hidden { display: none; }

  #cueBanner {
    display: none; align-self: center; align-items: center; gap: 10px;
    background: var(--gold); color: #000; font-weight: 900; padding: 8px 14px;
    border-radius: 12px; margin-top: 6px; pointer-events: auto;
  }
  #cueBanner.show { display: inline-flex; }

  #pauseOverlay, #pairModal {
    position: fixed; inset: 0; z-index: 40; display: flex; align-items: center; justify-content: center;
    background: rgba(5, 7, 12, 0.94); padding: 20px;
  }
  #pauseOverlay { z-index: 25; display: none; }
  #pauseOverlay.show { display: flex; }
  #pairModal.hidden { display: none; }
  .card {
    width: min(400px, 100%); background: #0d131f; border: 1px solid #263248;
    border-radius: 18px; padding: 20px; display: flex; flex-direction: column; gap: 12px;
    box-shadow: 0 20px 50px rgba(0,0,0,.6);
  }
  .card h2 { margin: 0; font-size: 16px; color: #f8fafc; }
  .card p { margin: 0; font-size: 12px; color: #94a3b8; line-height: 1.45; }
  .field {
    width: 100%; padding: 10px 12px; border-radius: 10px; border: 1px solid #334155;
    background: #06080d; color: var(--gold); font-size: 15px; font-weight: 800; font-family: inherit;
    user-select: text;
  }
  .primary-btn {
    padding: 11px 14px; border-radius: 10px; border: 1px solid #60a5fa;
    background: #1d4ed8; color: #fff; font-weight: 800; font-size: 13px; cursor: pointer;
  }
  #proDrawer {
    position: fixed; right: 12px; top: 54px; bottom: 12px; width: min(320px, 86vw);
    z-index: 38; background: rgba(12,16,24,0.95); border: 1px solid #334155;
    border-radius: 16px; padding: 14px; overflow-y: auto; display: none; flex-direction: column; gap: 10px;
  }
  #proDrawer.open { display: flex; }
  .sec-title { font-size: 10px; color: var(--gold); font-weight: 800; letter-spacing: .8px; margin-top: 4px; }
  .row-wrap { display: flex; gap: 6px; flex-wrap: wrap; }
  #dimOverlay { position: fixed; inset: 0; z-index: 50; background: rgba(0,0,0,0.92); display: none; }
  #dimOverlay.show { display: block; }
  .err { color: #f87171; font-size: 12px; min-height: 16px; }
</style>
</head>
<body>
<div id="stage">
  <video id="vf" autoplay playsinline muted></video>
  <canvas id="gridCanvas"></canvas>
</div>
<div id="tallyFrame"></div>

<div id="pauseOverlay">
  <div class="card" style="text-align:center; align-items:center;">
    <svg width="56" height="56" viewBox="0 0 64 64">
      <circle cx="32" cy="32" r="26" fill="none" stroke="#ef4444" stroke-width="5"/>
      <circle cx="32" cy="32" r="10" fill="#38bdf8"/>
    </svg>
    <h2 style="color:#facc15;">CAMERA OFF (PAUSED)</h2>
    <p>Browser camera track stopped • OBS source deactivated • Tally & Walkie-Talkie live</p>
    <button class="primary-btn" style="background:#10b981;color:#000;border-color:#6ee7b7;" onclick="togglePause(false)">▶ TURN CAMERA BACK ON</button>
  </div>
</div>

<div id="hud">
  <div>
    <div class="top-bar">
      <svg class="hud-item" width="22" height="22" viewBox="0 0 64 64" style="flex-shrink:0;">
        <circle cx="32" cy="32" r="26" fill="none" stroke="#ef4444" stroke-width="6"/>
        <circle cx="32" cy="32" r="10" fill="#38bdf8"/>
      </svg>
      <button id="tallyPill" class="pill hud-item" onclick="openPairModal()">STANDBY</button>
      <button id="statsPill" class="pill hud-item" onclick="openPairModal()">● CONNECTING • --fps</button>
      <div class="spacer"></div>
      <button id="ifbPill" class="pill warn hud-item" onclick="toggleAudioMonitor()">🔇 MUTED</button>
      <button id="lensToggleBtn" class="pill active hud-item" onclick="toggleHudPart('lens')">LENS</button>
      <button id="toolsToggleBtn" class="pill active hud-item" onclick="toggleHudPart('tools')">TOOLS</button>
      <button id="scenesToggleBtn" class="pill active hud-item" onclick="toggleHudPart('scenes')">SCENES</button>
      <button class="pill hud-item" onclick="setCleanMode(true)">CLEAN</button>
      <button class="pill hud-item" onclick="toggleFull()">FULL</button>
      <button class="pill hud-item" onclick="toggleDim(true)">DIM</button>
      <button class="pill gold hud-item" onclick="togglePro()">⚙ PRO</button>
    </div>
    <div style="display:flex;justify-content:center;">
      <div id="cueBanner">
        <span id="cueText">DIRECTOR: --</span>
        <button class="pill" style="background:#000;color:#fff;" onclick="sendCueAck()">👍 COPY</button>
      </div>
    </div>
  </div>

  <div class="mid-row">
    <div id="lensRail" class="rail hud-item">
      <button class="rail-btn" id="lensUW" onclick="switchLensMode('uw')">0.5x</button>
      <button class="rail-btn on" id="lensW" onclick="switchLensMode('w')">1x</button>
      <button class="rail-btn" id="lensT" onclick="switchLensMode('t')">2x</button>
      <button class="rail-btn" id="torchBtn" onclick="toggleTorch()">⚡ LED</button>
    </div>

    <div id="sceneBar" class="hud-item hidden"></div>

    <div id="toolsRail" class="rail hud-item">
      <button class="rail-btn" id="gridBtn" onclick="cycleGrid()">GRID</button>
      <button class="rail-btn" id="pauseBtn" onclick="togglePause()">⏸ PAUSE</button>
      <button class="rail-btn blue" onclick="sendCueAck()">👍 COPY</button>
      <button class="rail-btn orange" id="pttBtn">🎙 PTT</button>
      <div class="vu-wrap"><div class="vu-bar" id="vuBar"></div></div>
    </div>
  </div>
</div>

<div id="proDrawer">
  <div style="display:flex;justify-content:space-between;align-items:center;">
    <strong style="color:#facc15;">StudioCam Browser Pro</strong>
    <button class="pill" onclick="togglePro(false)">✕</button>
  </div>
  <div class="sec-title">OBS PAIRING & CAMERA</div>
  <input id="proPinInput" class="field" placeholder="OBS Dock 6-digit PIN" />
  <select id="camSelect" class="field" style="font-size:12px;"></select>
  <button class="primary-btn" onclick="applyProConnect()">Reconnect & Apply Camera</button>

  <div class="sec-title">VIDEO FORMAT</div>
  <div class="row-wrap">
    <button class="rail-btn on" id="btn1080" onclick="setRes(1920,1080)">1080p</button>
    <button class="rail-btn" id="btn720" onclick="setRes(1280,720)">720p</button>
    <button class="rail-btn on" id="btn30" onclick="setFps(30)">30 FPS</button>
    <button class="rail-btn" id="btn20" onclick="setFps(20)">20 FPS</button>
  </div>
  <div class="row-wrap">
    <button class="rail-btn on" id="btnFill" onclick="setFit(false)">FULL FILL</button>
    <button class="rail-btn" id="btnFit" onclick="setFit(true)">16:9 FIT</button>
  </div>

  <div class="sec-title">ZOOM & QUALITY</div>
  <label style="font-size:11px;color:#cbd5e1;">Zoom: <span id="zoomLbl">1.0x</span></label>
  <input type="range" id="zoomSlider" min="10" max="40" value="10" oninput="setZoom(this.value/10)" />
  <label style="font-size:11px;color:#cbd5e1;">JPEG Quality: <span id="qLbl">78%</span></label>
  <input type="range" id="qSlider" min="45" max="95" value="78" oninput="jpegQuality=this.value/100;document.getElementById('qLbl').textContent=this.value+'%'" />
</div>

<div id="pairModal">
  <div class="card">
    <h2>StudioCam Browser Camera</h2>
    <p>Pair with your OBS StudioCam Pro Console Dock using the 6-digit PIN shown inside OBS.</p>
    <input id="camNameInput" class="field" placeholder="Camera Name (e.g. Safari Cam)" />
    <input id="pinInput" class="field" inputmode="numeric" placeholder="Enter OBS Dock Pairing PIN" />
    <div id="pairErr" class="err"></div>
    <button class="primary-btn" onclick="startFromModal()">Pair & Start Camera</button>
  </div>
</div>

<div id="dimOverlay" onclick="toggleDim(false)"></div>

<script>
(() => {
  const vf = document.getElementById('vf');
  const tallyFrame = document.getElementById('tallyFrame');
  const tallyPill = document.getElementById('tallyPill');
  const statsPill = document.getElementById('statsPill');
  const ifbPill = document.getElementById('ifbPill');
  const sceneBar = document.getElementById('sceneBar');
  const cueBanner = document.getElementById('cueBanner');
  const cueText = document.getElementById('cueText');
  const pauseOverlay = document.getElementById('pauseOverlay');
  const vuBar = document.getElementById('vuBar');

  let ws = null;
  let stream = null;
  let audioCtx = null;
  let nextAudioTime = 0;
  let micProc = null;
  let micSource = null;
  let wakeLock = null;
  let reqW = 1920, reqH = 1080, targetFps = 30;
  window.jpegQuality = 0.78;
  let currentDeviceId = localStorage.getItem('sc_browser_dev_id') || ('browser-' + Math.random().toString(36).slice(2, 10));
  localStorage.setItem('sc_browser_dev_id', currentDeviceId);
  let camName = localStorage.getItem('sc_cam_name') || (navigator.userAgent.includes('Safari') && !navigator.userAgent.includes('Chrome') ? 'Safari Cam' : 'Chrome Cam');
  let pairingPin = localStorage.getItem('sc_pin') || '';
  let selectedVideoDeviceId = '';
  let paused = false;
  let torchOn = false;
  let gridMode = 0; // 0: off, 1: 3x3, 2: 2.39:1, 3: 9:16
  let showLens = true, showTools = true, showScenes = true;
  let hasScenes = false;
  let cleanMode = false;
  let audioMonitorOn = false;
  let pttActive = false;
  let icomSeq = 1;
  let lastCue = '';
  let framesSent = 0;
  let fpsCount = 0;
  let measuredFps = 0;
  let lastRxMs = 0;
  let everConnected = false;
  const dedupSeen = new Set();
  const dedupOrder = [];

  document.getElementById('camNameInput').value = camName;
  document.getElementById('pinInput').value = pairingPin;
  document.getElementById('proPinInput').value = pairingPin;

  const capCanvas = document.createElement('canvas');
  const capCtx = capCanvas.getContext('2d', { alpha: false });

  function isPttReady() { return pttActive && ws && ws.readyState === 1; }

  function ensureAudioCtx() {
    if (!audioCtx) {
      const AC = window.AudioContext || window.webkitAudioContext;
      audioCtx = new AC({ sampleRate: 48000 });
    }
    if (audioCtx.state === 'suspended') audioCtx.resume().catch(() => {});
  }

  window.openPairModal = () => document.getElementById('pairModal').classList.remove('hidden');

  window.startFromModal = async () => {
    ensureAudioCtx();
    pairingPin = document.getElementById('pinInput').value.trim();
    camName = document.getElementById('camNameInput').value.trim() || camName;
    localStorage.setItem('sc_pin', pairingPin);
    localStorage.setItem('sc_cam_name', camName);
    document.getElementById('proPinInput').value = pairingPin;
    document.getElementById('pairErr').textContent = '';

    try {
      await startCameraStream();
      if ('wakeLock' in navigator) navigator.wakeLock.request('screen').then(w => wakeLock = w).catch(() => {});
      connectWs();
    } catch (e) {
      document.getElementById('pairErr').textContent = 'Camera access failed: ' + e.message;
    }
  };

  async function populateCameraChoices() {
    if (!navigator.mediaDevices || !navigator.mediaDevices.enumerateDevices) return;
    const devs = await navigator.mediaDevices.enumerateDevices();
    const cams = devs.filter(d => d.kind === 'videoinput');
    const rear = cams.filter(d => !/front|user|facetime/i.test(d.label));
    const usable = rear.length ? rear : cams;
    const sel = document.getElementById('camSelect');
    sel.innerHTML = '';
    usable.forEach((d, idx) => {
      const opt = document.createElement('option');
      opt.value = d.deviceId;
      opt.textContent = d.label || ('Camera ' + (idx + 1));
      if (d.deviceId === selectedVideoDeviceId) opt.selected = true;
      sel.appendChild(opt);
    });
  }

  async function startCameraStream() {
    stopCameraStream();
    if (paused) return;
    const videoConstraints = selectedVideoDeviceId
      ? { deviceId: { exact: selectedVideoDeviceId }, width: { ideal: reqW }, height: { ideal: reqH }, frameRate: { ideal: targetFps } }
      : { facingMode: { ideal: 'environment' }, width: { ideal: reqW }, height: { ideal: reqH }, frameRate: { ideal: targetFps } };
    stream = await navigator.mediaDevices.getUserMedia({ video: videoConstraints, audio: false });
    vf.srcObject = stream;
    await vf.play().catch(() => {});
    const track = stream.getVideoTracks()[0];
    if (track) selectedVideoDeviceId = track.getSettings().deviceId || selectedVideoDeviceId;
    await populateCameraChoices();
  }

  function stopCameraStream() {
    if (stream) {
      stream.getTracks().forEach(t => t.stop());
      stream = null;
    }
    vf.srcObject = null;
    torchOn = false;
    document.getElementById('torchBtn').classList.remove('on');
  }

  function connectWs() {
    if (ws) { try { ws.close(); } catch (_) {} ws = null; }
    const proto = (location.protocol === 'https:') ? 'wss:' : 'ws:';
    ws = new WebSocket(proto + '//' + location.host + '/ws');
    ws.binaryType = 'arraybuffer';

    ws.onopen = () => {
      lastRxMs = Date.now();
      ws.send(JSON.stringify({
        type: 'hello',
        role: 'camera',
        pin: pairingPin,
        deviceId: currentDeviceId,
        name: camName,
        os: /iPhone|iPad|Macintosh|Safari/.test(navigator.userAgent) && !/Chrome/.test(navigator.userAgent) ? 'safari' : 'browser',
        transport: 'browser_ws',
        lenses: ['ultra_wide', 'wide', 'telephoto'],
        codecs: ['mjpeg'],
        batteryPct: 100,
        thermal: 'nominal',
        headsetConnected: audioMonitorOn,
        intercomMode: 'ifb_one_way'
      }));
    };

    ws.onmessage = (ev) => {
      lastRxMs = Date.now();
      if (typeof ev.data === 'string') {
        handleJson(JSON.parse(ev.data));
      } else if (ev.data instanceof ArrayBuffer) {
        handleBinary(new Uint8Array(ev.data));
      }
    };

    ws.onclose = () => {
      if (everConnected) markConnectionLost();
      setTimeout(() => { if (!ws || ws.readyState > 1) connectWs(); }, 2000);
    };
  }

  function markConnectionLost() {
    tallyFrame.className = 'lost';
    tallyPill.className = 'pill lost hud-item';
    tallyPill.textContent = '⚠ OBS LOST';
    statsPill.textContent = '● OFFLINE • Reconnecting...';
  }

  function handleJson(msg) {
    switch (msg.type) {
      case 'hello_ack':
        everConnected = true;
        document.getElementById('pairModal').classList.add('hidden');
        document.getElementById('pairErr').textContent = '';
        break;
      case 'auth_error':
        document.getElementById('pairErr').textContent = msg.reason || 'Invalid PIN';
        openPairModal();
        break;
      case 'ping':
        if (ws && ws.readyState === 1) ws.send(JSON.stringify({ type: 'pong', ts: msg.ts || Date.now() }));
        break;
      case 'tally_state': {
        const st = msg.state || 'standby';
        const air = msg.onAir && (msg.onAir.streaming || msg.onAir.recording) ? 'ON AIR' : 'LIVE';
        tallyFrame.className = st;
        if (st === 'program') {
          tallyPill.className = 'pill live hud-item';
          tallyPill.textContent = '● ' + air + (msg.programScene ? ' • ' + msg.programScene : '');
        } else if (st === 'preview') {
          tallyPill.className = 'pill pvw hud-item';
          tallyPill.textContent = '◐ PVW' + (msg.previewScene ? ' • ' + msg.previewScene : '');
        } else {
          tallyPill.className = 'pill hud-item';
          tallyPill.textContent = 'STANDBY';
        }
        break;
      }
      case 'director_cue':
        if (msg.cue) {
          lastCue = msg.cue;
          cueText.textContent = (msg.from || 'DIRECTOR') + ': ' + msg.cue;
          cueBanner.classList.add('show');
          if (navigator.vibrate) navigator.vibrate([80, 40, 80]);
        }
        break;
      case 'roster_sync':
        rebuildScenes(msg);
        break;
      case 'cam_set':
        if (msg.zoom) setZoom(msg.zoom);
        break;
    }
  }

  function rebuildScenes(roster) {
    sceneBar.innerHTML = '';
    if (!roster.allowMobileSceneSwitch) {
      hasScenes = false; applyHudVis(); return;
    }
    const slots = (roster.customScenes && roster.customScenes.length)
      ? roster.customScenes
      : (roster.scenes || []).map(s => ({ label: s, scene: s }));
    if (!slots.length) { hasScenes = false; applyHudVis(); return; }
    hasScenes = true; applyHudVis();

    const hint = document.createElement('span');
    hint.textContent = '1x PVW • 2x LIVE';
    hint.style.cssText = 'font-size:10px;color:#94a3b8;white-space:nowrap;';
    sceneBar.appendChild(hint);

    slots.forEach(slot => {
      const isLive = slot.scene === roster.programScene;
      const isPvw = roster.studioMode && slot.scene === roster.previewScene && !isLive;
      const b = document.createElement('button');
      b.className = 'pill ' + (isLive ? 'live' : (isPvw ? 'pvw' : ''));
      b.textContent = isLive ? ('● ' + slot.label) : (isPvw ? ('◐ ' + slot.label) : slot.label);
      let clickTimer = null;
      b.onclick = () => {
        if (clickTimer) {
          clearTimeout(clickTimer); clickTimer = null;
          ws?.send(JSON.stringify({ type: 'obs_cmd', action: 'switch_custom_scene', scene: slot.scene, pin: pairingPin }));
        } else {
          clickTimer = setTimeout(() => {
            clickTimer = null;
            ws?.send(JSON.stringify({ type: 'obs_cmd', action: 'set_preview_scene', scene: slot.scene, pin: pairingPin }));
          }, 240);
        }
      };
      sceneBar.appendChild(b);
    });
  }

  function handleBinary(bytes) {
    if (bytes.length < 16 || bytes[0] !== 0x53 || bytes[1] !== 0x43) return;
    if (bytes[2] !== 3 || !audioMonitorOn) return; // PacketType::IntercomOpus
    const si = bytes.subarray(16);
    if (si.length <= 18 || si[0] !== 0x53 || si[1] !== 0x49) return;
    if ((si[3] & 0x08) === 0) return;

    const srcId = (si[4] << 24) | (si[5] << 16) | (si[6] << 8) | si[7];
    const seq = ((si[12] << 24) | (si[13] << 16) | (si[14] << 8) | si[15]) >>> 0;
    const key = srcId + ':' + seq;
    if (dedupSeen.has(key)) return;
    dedupSeen.add(key); dedupOrder.push(key);
    if (dedupOrder.length > 128) dedupSeen.delete(dedupOrder.shift());

    ensureAudioCtx();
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
    nextAudioTime = Math.max(audioCtx.currentTime, nextAudioTime);
    srcNode.start(nextAudioTime);
    nextAudioTime += abuf.duration;
  }

  function packMediaFrame(type, flags, payloadBytes) {
    const out = new Uint8Array(16 + payloadBytes.length);
    const dv = new DataView(out.buffer);
    out[0] = 0x53; out[1] = 0x43; out[2] = type; out[3] = flags;
    const us = Math.floor(performance.now() * 1000);
    dv.setUint32(4, Math.floor(us / 4294967296), false);
    dv.setUint32(8, us >>> 0, false);
    dv.setUint32(12, payloadBytes.length, false);
    out.set(payloadBytes, 16);
    return out;
  }

  let encodingBusy = false;
  let lastFrameAt = 0;
  function pumpVideoFrame(now) {
    requestAnimationFrame(pumpVideoFrame);
    if (paused || !ws || ws.readyState !== 1 || !stream || vf.videoWidth === 0) return;
    if (now - lastFrameAt < (1000 / targetFps) * 0.9 || encodingBusy) return;
    if (ws.bufferedAmount > 512 * 1024) return;
    lastFrameAt = now;
    encodingBusy = true;

    const tw = reqW, th = reqH;
    if (capCanvas.width !== tw || capCanvas.height !== th) { capCanvas.width = tw; capCanvas.height = th; }
    capCtx.drawImage(vf, 0, 0, tw, th);
    capCanvas.toBlob(async (blob) => {
      try {
        if (blob && ws && ws.readyState === 1 && !paused) {
          const ab = await blob.arrayBuffer();
          const pkt = packMediaFrame(1, 0x03 | 0x10, new Uint8Array(ab)); // FLAG_CODEC_MJPEG + KEYFRAME
          ws.send(pkt);
          fpsCount++;
        }
      } finally {
        encodingBusy = false;
      }
    }, 'image/jpeg', window.jpegQuality);
  }
  requestAnimationFrame(pumpVideoFrame);

  setInterval(() => {
    measuredFps = fpsCount; fpsCount = 0;
    if (ws && ws.readyState === 1) {
      statsPill.textContent = '● OBS LIVE • ' + reqH + 'p•' + measuredFps + 'f';
      statsPill.style.color = '#10b981';
      if (lastRxMs && Date.now() - lastRxMs > 6500) {
        markConnectionLost();
        try { ws.close(); } catch (_) {}
      }
    }
  }, 1000);

  // PTT Microphone (48kHz mono PCM16 -> 'S','I' wrapped in 'S','C' PacketType 3)
  const pttBtn = document.getElementById('pttBtn');
  async function startPtt() {
    if (pttActive) return;
    pttActive = true;
    pttBtn.classList.remove('orange'); pttBtn.classList.add('red'); pttBtn.textContent = 'TALK...';
    ensureAudioCtx();
    try {
      const mstream = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: true, noiseSuppression: true }, video: false });
      if (!pttActive) { mstream.getTracks().forEach(t => t.stop()); return; }
      micSource = audioCtx.createMediaStreamSource(mstream);
      micProc = audioCtx.createScriptProcessor(1024, 1, 1);
      micProc._mstream = mstream;
      const inRate = audioCtx.sampleRate || 48000;
      micProc.onaudioprocess = (ev) => {
        if (!isPttReady()) return;
        const input = ev.inputBuffer.getChannelData(0);
        let peak = 0;
        const ratio = inRate / 48000.0;
        const outLen = Math.max(1, Math.floor(input.length / ratio));
        const pcm = new Uint8Array(outLen * 2);
        const dv = new DataView(pcm.buffer);
        for (let i = 0; i < outLen; i++) {
          const s = Math.max(-1, Math.min(1, input[Math.min(input.length - 1, Math.floor(i * ratio))]));
          peak = Math.max(peak, Math.abs(s));
          dv.setInt16(i * 2, Math.floor(s * 32767), true);
        }
        vuBar.style.width = Math.min(100, Math.round(peak * 140)) + '%';
        for (let off = 0; off < pcm.length; off += 960) {
          const chunk = pcm.subarray(off, Math.min(pcm.length, off + 960));
          const si = new Uint8Array(18 + chunk.length);
          const sdv = new DataView(si.buffer);
          si[0] = 0x53; si[1] = 0x49; si[2] = 2; si[3] = 0x01 | 0x08;
          sdv.setUint32(4, 1, false);
          sdv.setUint32(8, 0, false);
          sdv.setUint32(12, (icomSeq++) >>> 0, false);
          sdv.setUint16(16, chunk.length, false);
          si.set(chunk, 18);
          ws.send(packMediaFrame(3, 0x20, si));
        }
      };
      micSource.connect(micProc);
      micProc.connect(audioCtx.destination);
    } catch (_) { stopPtt(); }
  }
  function stopPtt() {
    pttActive = false;
    pttBtn.classList.remove('red'); pttBtn.classList.add('orange'); pttBtn.textContent = '🎙 PTT';
    vuBar.style.width = '0%';
    if (micProc) {
      try { micProc.disconnect(); micProc._mstream?.getTracks().forEach(t => t.stop()); } catch (_) {}
      micProc = null;
    }
    if (micSource) { try { micSource.disconnect(); } catch (_) {} micSource = null; }
  }
  pttBtn.addEventListener('pointerdown', (e) => { e.preventDefault(); startPtt(); });
  window.addEventListener('pointerup', stopPtt);
  window.addEventListener('pointercancel', stopPtt);

  window.toggleAudioMonitor = () => {
    ensureAudioCtx();
    audioMonitorOn = !audioMonitorOn;
    ifbPill.className = 'pill ' + (audioMonitorOn ? 'green' : 'warn') + ' hud-item';
    ifbPill.textContent = audioMonitorOn ? '🎧 IFB' : '🔇 MUTED';
    if (ws && ws.readyState === 1) {
      ws.send(JSON.stringify({ type: 'telemetry', headsetConnected: audioMonitorOn, videoPaused: paused }));
    }
  };

  window.togglePause = async (forceVal) => {
    paused = (typeof forceVal === 'boolean') ? forceVal : !paused;
    pauseOverlay.classList.toggle('show', paused);
    const pbtn = document.getElementById('pauseBtn');
    pbtn.className = 'rail-btn ' + (paused ? 'green' : '');
    pbtn.textContent = paused ? '▶ PLAY' : '⏸ PAUSE';
    if (paused) stopCameraStream(); else await startCameraStream().catch(() => {});
    if (ws && ws.readyState === 1) {
      ws.send(JSON.stringify({ type: 'telemetry', headsetConnected: audioMonitorOn, videoPaused: paused }));
    }
  };

  window.sendCueAck = () => {
    cueBanner.classList.remove('show');
    if (ws && ws.readyState === 1) ws.send(JSON.stringify({ type: 'cue_ack', deviceId: currentDeviceId, cue: lastCue || 'READY' }));
  };

  window.switchLensMode = async (mode) => {
    ['lensUW','lensW','lensT'].forEach(id => document.getElementById(id).classList.remove('on'));
    document.getElementById(mode === 'uw' ? 'lensUW' : mode === 't' ? 'lensT' : 'lensW').classList.add('on');
    setZoom(mode === 'uw' ? 1.0 : mode === 't' ? 2.0 : 1.0);
  };

  window.setZoom = (z) => {
    document.getElementById('zoomLbl').textContent = z.toFixed(1) + 'x';
    const track = stream?.getVideoTracks()[0];
    if (track && track.getCapabilities && track.getCapabilities().zoom) {
      track.applyConstraints({ advanced: [{ zoom: z }] }).catch(() => {});
    } else {
      vf.style.transform = z > 1.01 ? ('scale(' + z + ')') : '';
    }
  };

  window.toggleTorch = () => {
    const track = stream?.getVideoTracks()[0];
    if (!track || !track.getCapabilities || !track.getCapabilities().torch) return;
    torchOn = !torchOn;
    track.applyConstraints({ advanced: [{ torch: torchOn }] }).catch(() => { torchOn = false; });
    document.getElementById('torchBtn').classList.toggle('on', torchOn);
  };

  function drawGrid() {
    const c = document.getElementById('gridCanvas');
    c.width = c.clientWidth; c.height = c.clientHeight;
    const ctx = c.getContext('2d');
    ctx.clearRect(0, 0, c.width, c.height);
    if (!gridMode) return;
    ctx.strokeStyle = 'rgba(255,255,255,0.35)';
    ctx.lineWidth = 1;
    if (gridMode === 1) {
      for (let i = 1; i <= 2; i++) {
        ctx.beginPath(); ctx.moveTo(c.width * i / 3, 0); ctx.lineTo(c.width * i / 3, c.height); ctx.stroke();
        ctx.beginPath(); ctx.moveTo(0, c.height * i / 3); ctx.lineTo(c.width, c.height * i / 3); ctx.stroke();
      }
    } else if (gridMode === 2) {
      const targetH = c.width / 2.39, pad = Math.max(0, (c.height - targetH) / 2);
      ctx.strokeRect(0, pad, c.width, c.height - pad * 2);
    } else if (gridMode === 3) {
      const targetW = c.height * (9 / 16), pad = Math.max(0, (c.width - targetW) / 2);
      ctx.strokeRect(pad, 0, c.width - pad * 2, c.height);
    }
  }
  window.cycleGrid = () => { gridMode = (gridMode + 1) % 4; drawGrid(); };
  window.addEventListener('resize', drawGrid);

  function applyHudVis() {
    document.getElementById('lensRail').classList.toggle('hidden', !showLens);
    document.getElementById('toolsRail').classList.toggle('hidden', !showTools);
    sceneBar.classList.toggle('hidden', !(showScenes && hasScenes));
    document.getElementById('lensToggleBtn').classList.toggle('active', showLens);
    document.getElementById('toolsToggleBtn').classList.toggle('active', showTools);
    document.getElementById('scenesToggleBtn').classList.toggle('active', showScenes);
  }
  window.toggleHudPart = (p) => {
    if (p === 'lens') showLens = !showLens;
    if (p === 'tools') showTools = !showTools;
    if (p === 'scenes') showScenes = !showScenes;
    applyHudVis();
  };
  window.setCleanMode = (on) => { cleanMode = on; document.getElementById('hud').classList.toggle('clean', on); };
  document.getElementById('stage').addEventListener('click', () => { if (cleanMode) setCleanMode(false); });
  window.toggleDim = (on) => document.getElementById('dimOverlay').classList.toggle('show', on);
  window.togglePro = (force) => {
    const d = document.getElementById('proDrawer');
    const next = (typeof force === 'boolean') ? force : !d.classList.contains('open');
    d.classList.toggle('open', next);
  };
  window.toggleFull = () => {
    if (!document.fullscreenElement) document.documentElement.requestFullscreen?.().catch(() => {});
    else document.exitFullscreen?.().catch(() => {});
  };
  window.setRes = async (w, h) => {
    reqW = w; reqH = h;
    document.getElementById('btn1080').classList.toggle('on', w === 1920);
    document.getElementById('btn720').classList.toggle('on', w === 1280);
    await startCameraStream().catch(() => {});
  };
  window.setFps = (f) => {
    targetFps = f;
    document.getElementById('btn30').classList.toggle('on', f === 30);
    document.getElementById('btn20').classList.toggle('on', f === 20);
  };
  window.setFit = (fit) => {
    vf.classList.toggle('fit', fit);
    document.getElementById('btnFill').classList.toggle('on', !fit);
    document.getElementById('btnFit').classList.toggle('on', fit);
  };
  window.applyProConnect = async () => {
    pairingPin = document.getElementById('proPinInput').value.trim();
    document.getElementById('pinInput').value = pairingPin;
    localStorage.setItem('sc_pin', pairingPin);
    selectedVideoDeviceId = document.getElementById('camSelect').value || selectedVideoDeviceId;
    await startCameraStream().catch(() => {});
    connectWs();
    togglePro(false);
  };
})();
</script>
</body>
</html>
)HTML";
}

} // namespace studiocam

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
<meta name="mobile-web-app-capable" content="yes" />
<meta name="theme-color" content="#06080d" />
<link rel="manifest" href="/manifest.webmanifest" />
<link rel="apple-touch-icon" href="/icon.svg" />
<title>StudioCam Web Camera</title>
<style>
  :root {
    --bg: #06080d;
    --pill: rgba(17, 22, 34, 0.86);
    --border: rgba(255, 255, 255, 0.20);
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
    position: fixed; inset: 0; background: #000; overflow: hidden; touch-action: none;
  }
  video#vf {
    position: absolute; left: 50%; top: 50%; width: 100%; height: 100%;
    transform: translate(-50%, -50%);
    object-fit: cover; background: #000; transition: transform 80ms linear;
  }
  video#vf.fit { object-fit: contain; }
  #gridCanvas {
    position: absolute; inset: 0; width: 100%; height: 100%; pointer-events: none;
  }
  #focusReticle {
    position: fixed; width: 64px; height: 64px; margin: -32px 0 0 -32px;
    border: 2px solid var(--gold); border-radius: 10px; pointer-events: none;
    z-index: 22; opacity: 0; transform: scale(1.2); transition: opacity 160ms, transform 160ms;
    box-shadow: 0 0 12px rgba(250, 204, 21, 0.45);
  }
  #focusReticle.show { opacity: 1; transform: scale(1); }
  #tallyFrame {
    position: fixed; inset: 0; pointer-events: none; z-index: 20;
    border: 3px solid #2a2f3a; border-radius: 12px; transition: border-color 120ms ease;
  }
  #tallyFrame.program { border: 7px solid var(--red); box-shadow: inset 0 0 26px rgba(255,30,45,.55); }
  #tallyFrame.preview { border: 6px solid var(--green); box-shadow: inset 0 0 20px rgba(0,230,118,.45); }
  #tallyFrame.lost { border: 6px solid var(--amber); box-shadow: inset 0 0 22px rgba(245,158,11,.5); }

  #hud {
    position: fixed; inset: 0; z-index: 30; pointer-events: none;
    padding: max(env(safe-area-inset-top), 8px) max(env(safe-area-inset-right), 10px)
             max(env(safe-area-inset-bottom), 8px) max(env(safe-area-inset-left), 10px);
    display: flex; flex-direction: column; justify-content: space-between;
  }
  #hud.clean .hud-item { opacity: 0; pointer-events: none; }
  .hud-item { pointer-events: auto; }
  .top-bar {
    display: flex; align-items: center; gap: 5px; width: 100%;
  }
  .top-scroll {
    display: flex; align-items: center; gap: 5px; flex: 1; min-width: 0;
    overflow-x: auto; scrollbar-width: none;
  }
  .top-scroll::-webkit-scrollbar { display: none; }
  .top-pinned {
    display: flex; align-items: center; gap: 5px; flex-shrink: 0;
  }
  .pill {
    border: 1px solid var(--border); background: var(--pill); color: #fff;
    border-radius: 999px; padding: 6px 10px; font-size: 11px; font-weight: 800;
    white-space: nowrap; cursor: pointer; display: inline-flex; align-items: center; gap: 5px;
    backdrop-filter: blur(8px);
  }
  .pill.hidden { display: none; }
  .pill.active { background: rgba(14,27,46,.92); color: var(--cyan); border-color: var(--cyan); }
  .pill.gold { background: rgba(30,41,59,.94); color: var(--gold); border-color: var(--gold); }
  .pill.live { background: var(--red); border-color: #fca5a5; color: #fff; }
  .pill.pvw { background: var(--green); border-color: #86efac; color: #000; }
  .pill.lost { background: #b45309; border-color: #fcd34d; color: #fff; }
  .pill.green { background: rgba(16,185,129,.92); border-color: #6ee7b7; color: #000; }
  .pill.warn { background: rgba(245,158,11,.92); border-color: #fde68a; color: #000; }

  .mid-row {
    flex: 1; display: flex; align-items: flex-end; justify-content: space-between; gap: 8px; padding: 6px 0;
  }
  .rail {
    background: rgba(10, 14, 22, 0.78); border: 1px solid rgba(255,255,255,0.14);
    border-radius: 16px; padding: 6px; display: flex; flex-direction: column; gap: 6px;
    backdrop-filter: blur(8px);
  }
  .rail.hidden { display: none; }
  .rail-btn {
    border: 1px solid rgba(255,255,255,0.18); background: #161e2e; color: #fff;
    border-radius: 999px; padding: 7px 10px; font-size: 11px; font-weight: 800; cursor: pointer;
    min-width: 56px; text-align: center; touch-action: none;
  }
  .rail-btn.hidden { display: none; }
  .rail-btn.on { background: var(--gold); color: #000; border-color: #fde047; }
  .rail-btn.blue { background: #1d4ed8; border-color: #60a5fa; }
  .rail-btn.orange { background: #c2410c; border-color: #fb923c; }
  .rail-btn.red { background: #dc2626; border-color: #fca5a5; }
  .rail-btn.green { background: #10b981; color: #000; border-color: #6ee7b7; }

  .vu-wrap { width: 100%; height: 6px; background: #0f172a; border-radius: 4px; overflow: hidden; }
  .vu-wrap.hidden { display: none; }
  .vu-bar { width: 0%; height: 100%; background: #10b981; transition: width 40ms linear; }

  #sceneBar {
    display: flex; align-items: center; gap: 6px; max-width: 62vw; overflow-x: auto;
    background: rgba(10,14,22,.82); border: 1px solid rgba(255,255,255,.15);
    border-radius: 999px; padding: 5px 10px; scrollbar-width: none;
  }
  #sceneBar.hidden { display: none; }

  #cueBanner {
    display: none; align-self: center; align-items: center; gap: 10px;
    background: var(--gold); color: #000; font-weight: 900; padding: 7px 14px;
    border-radius: 12px; margin-top: 6px; pointer-events: auto;
  }
  #cueBanner.show { display: inline-flex; }

  #pauseOverlay, #pairModal, #iosFsModal {
    position: fixed; inset: 0; z-index: 40; display: flex; align-items: center; justify-content: center;
    background: rgba(5, 7, 12, 0.94); padding: 20px;
  }
  #pauseOverlay { z-index: 25; display: none; }
  #pauseOverlay.show { display: flex; }
  #pairModal.hidden, #iosFsModal.hidden { display: none; }
  .card {
    width: min(400px, 100%); background: #0d131f; border: 1px solid #263248;
    border-radius: 18px; padding: 20px; display: flex; flex-direction: column; gap: 12px;
    box-shadow: 0 20px 50px rgba(0,0,0,.65);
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
    position: fixed; right: 10px; top: 50px; bottom: 10px; width: min(330px, 88vw);
    z-index: 38; background: rgba(12,16,24,0.96); border: 1px solid #334155;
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
<div id="focusReticle"></div>
<div id="tallyFrame"></div>

<div id="pauseOverlay">
  <div class="card" style="text-align:center; align-items:center;">
    <svg width="56" height="56" viewBox="0 0 64 64">
      <circle cx="32" cy="32" r="26" fill="none" stroke="#ef4444" stroke-width="5"/>
      <circle cx="32" cy="32" r="10" fill="#38bdf8"/>
    </svg>
    <h2 style="color:#facc15;">CAMERA OFF (PAUSED)</h2>
    <p>Browser camera track stopped • OBS source deactivated • Tally & Walkie-Talkie live</p>
    <button class="primary-btn" style="background:#10b981;color:#000;border-color:#6ee7b7;" onclick="togglePause(false)">TURN CAMERA BACK ON</button>
  </div>
</div>

<div id="hud">
  <div>
    <div class="top-bar">
      <div class="top-scroll">
        <svg class="hud-item" width="22" height="22" viewBox="0 0 64 64" style="flex-shrink:0;">
          <circle cx="32" cy="32" r="26" fill="none" stroke="#ef4444" stroke-width="6"/>
          <circle cx="32" cy="32" r="10" fill="#38bdf8"/>
        </svg>
        <button id="tallyPill" class="pill hud-item" onclick="togglePro()">STANDBY</button>
        <button id="statsPill" class="pill hud-item" onclick="togglePro()">CONNECTING • --fps</button>
        <button id="ifbPill" class="pill green hud-item" onclick="toggleAudioMonitor()">IFB ON</button>
        <button id="lensToggleBtn" class="pill active hud-item" onclick="toggleHudPart('lens')">LENS</button>
        <button id="toolsToggleBtn" class="pill active hud-item" onclick="toggleHudPart('tools')">TOOLS</button>
        <button id="scenesToggleBtn" class="pill active hud-item" onclick="toggleHudPart('scenes')">SCENES</button>
        <button class="pill hud-item" onclick="setCleanMode(true)">CLEAN</button>
        <button class="pill hud-item" onclick="toggleDim(true)">DIM</button>
      </div>
      <div class="top-pinned">
        <button id="rotPill" class="pill hud-item" title="Rotate Camera Orientation" onclick="cycleManualRotate()">ROT 0°</button>
        <button class="pill active hud-item" title="Open Browser Controller" onclick="location.href='/controller'">CTRL</button>
        <button id="fullBtn" class="pill active hud-item" title="Fullscreen (Hide Search Bar)" onclick="toggleFullscreenBarless()">FULL</button>
        <button class="pill gold hud-item" onclick="togglePro()">PRO</button>
      </div>
    </div>
    <div style="display:flex;justify-content:center;">
      <div id="cueBanner">
        <span id="cueText">DIRECTOR: --</span>
        <button class="pill" style="background:#000;color:#fff;" onclick="sendCueAck()">COPY</button>
      </div>
    </div>
  </div>

  <div class="mid-row">
    <div id="lensRail" class="rail hud-item">
      <button class="rail-btn" id="lensUW" onclick="switchLensMode('uw')">0.5x</button>
      <button class="rail-btn on" id="lensW" onclick="switchLensMode('w')">1x</button>
      <button class="rail-btn" id="lensT" onclick="switchLensMode('t')">2x</button>
      <button class="rail-btn" id="torchBtn" onclick="toggleTorch()">LED</button>
    </div>

    <div id="sceneBar" class="hud-item hidden"></div>

    <div id="toolsRail" class="rail hud-item">
      <button class="rail-btn" id="gridBtn" onclick="cycleGrid()">GRID</button>
      <button class="rail-btn" id="pauseBtn" onclick="togglePause()">PAUSE</button>
      <button class="rail-btn blue" id="copyBtn" onclick="sendCueAck()">COPY</button>
      <button class="rail-btn orange" id="pttBtn">PTT</button>
      <div class="vu-wrap" id="vuWrap"><div class="vu-bar" id="vuBar"></div></div>
    </div>
  </div>
</div>

<div id="proDrawer">
  <div style="display:flex;justify-content:space-between;align-items:center;">
    <strong style="color:#facc15;">StudioCam Browser Pro</strong>
    <button class="pill" onclick="togglePro(false)">Close</button>
  </div>
  <div class="sec-title">CAMERA & CONTROLLER</div>
  <input id="proNameInput" class="field" placeholder="Camera Name (e.g. Chrome Cam)" />
  <select id="camSelect" class="field" style="font-size:12px;"></select>
  <button class="primary-btn" onclick="applyProConnect()">Apply Camera & Reconnect</button>
  <button class="rail-btn blue" style="padding:9px 12px;" onclick="location.href='/controller'">Open Browser Controller</button>

  <div class="sec-title">VIDEO ENCODING & FPS</div>
  <div class="row-wrap">
    <button class="rail-btn on" id="btn1080" onclick="setRes(1920,1080)">1080p</button>
    <button class="rail-btn" id="btn720" onclick="setRes(1280,720)">720p</button>
    <button class="rail-btn" id="btn30" onclick="setFps(30)">30 FPS</button>
    <button class="rail-btn on" id="btn60" onclick="setFps(60)">60 FPS</button>
  </div>
  <div class="row-wrap">
    <button class="rail-btn on" id="btnFill" onclick="setFit(false)">FULL FILL</button>
    <button class="rail-btn" id="btnFit" onclick="setFit(true)">16:9 FIT</button>
    <button class="rail-btn on" id="btnCodecAuto" onclick="toggleEncoderMode()">H.264 / AUTO</button>
  </div>
  <div class="row-wrap">
    <button class="rail-btn on" id="btnOrientAuto" onclick="setOrientPref('auto')">ORIENT: AUTO</button>
    <button class="rail-btn" id="btnOrientLand" onclick="setOrientPref('landscape')">LOCK LANDSCAPE</button>
    <button class="rail-btn" id="btnOrientPort" onclick="setOrientPref('portrait')">LOCK PORTRAIT</button>
  </div>

  <div class="sec-title">ZOOM & QUALITY</div>
  <label style="font-size:11px;color:#cbd5e1;">Zoom: <span id="zoomLbl">1.0x</span></label>
  <input type="range" id="zoomSlider" min="10" max="60" value="10" oninput="setZoom(this.value/10)" />
  <label style="font-size:11px;color:#cbd5e1;">Fallback JPEG Quality: <span id="qLbl">74%</span></label>
  <input type="range" id="qSlider" min="45" max="95" value="74" oninput="jpegQuality=this.value/100;document.getElementById('qLbl').textContent=this.value+'%'" />

  <div class="sec-title">CUSTOMIZE HUD (TAP TO HIDE / SHOW)</div>
  <div class="row-wrap" id="customizeRow"></div>
</div>

<div id="pairModal" class="hidden">
  <div class="card">
    <h2>StudioCam 60 FPS Browser Camera</h2>
    <p>Enter the Pairing PIN shown in the OBS StudioCam dock. Scanning the QR code fills it in for you.</p>
    <input id="camNameInput" class="field" placeholder="Camera Name (e.g. Chrome Cam)" />
    <input id="pinInput" class="field" placeholder="Pairing PIN" autocomplete="off" />
    <div id="pairErr" class="err"></div>
    <button class="primary-btn" onclick="startFromModal()">Start 60 FPS Camera</button>
  </div>
</div>

<div id="iosFsModal" class="hidden">
  <div class="card">
    <h2>Hide Search Bar on iPhone Safari</h2>
    <p>Apple blocks standard web fullscreen on iPhone tabs. To run StudioCam 100% barless like a native app:</p>
    <p style="color:#f8fafc;">1. Tap the Safari <strong>Share</strong> button.<br/>2. Choose <strong>Add to Home Screen</strong>.<br/>3. Open <strong>StudioCam</strong> from your Home Screen.</p>
    <button class="primary-btn" onclick="document.getElementById('iosFsModal').classList.add('hidden')">Got It</button>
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
  const fullBtn = document.getElementById('fullBtn');
  const reticle = document.getElementById('focusReticle');

  let ws = null;
  let stream = null;
  let audioCtx = null;
  let nextAudioTime = 0;
  let micProc = null;
  let micSource = null;
  let micZeroGain = null;
  let wakeLock = null;
  let reqW = 1920, reqH = 1080;
  let targetFps = parseInt(localStorage.getItem('sc_target_fps') || '60', 10) || 60;
  let orientPref = 'landscape'; // Landscape-only enforcement per user request
  let manualRotateDeg = parseInt(localStorage.getItem('sc_rotate_deg') || '0', 10) || 0;
  let orientSyncBusy = false;
  let orientDebounceTimer = null;
  let myCamId = 1;
  window.jpegQuality = 0.74;
  let currentDeviceId = localStorage.getItem('sc_browser_dev_id') || ('browser-' + Math.random().toString(36).slice(2, 10));
  localStorage.setItem('sc_browser_dev_id', currentDeviceId);
  const isSafari = /Safari/.test(navigator.userAgent) && !/Chrome|Chromium|Edg/.test(navigator.userAgent);
  const isIosSafari = /iPhone|iPad|iPod/.test(navigator.userAgent) && isSafari;
  let camName = localStorage.getItem('sc_cam_name') || (isSafari ? 'Safari Cam' : 'Chrome Cam');
  // PIN arrives in the QR / dock link (#pin=...), then gets remembered on this device
  const hashPin = new URLSearchParams(location.hash.slice(1)).get('pin');
  if (hashPin) {
    localStorage.setItem('sc_pin', hashPin);
    history.replaceState(null, '', location.pathname);
  }
  let pairingPin = localStorage.getItem('sc_pin') || '';
  let pinRejected = false;

  let selectedVideoDeviceId = '';
  let rearDevices = []; // sorted cameras when multiple rear lenses are exposed
  let paused = false;
  let torchOn = false;
  let gridMode = 0;
  let currentZoom = 1.0;
  let showLens = localStorage.getItem('sc_hud_lens') !== '0';
  let showTools = localStorage.getItem('sc_hud_tools') !== '0';
  let showScenes = localStorage.getItem('sc_hud_scenes') !== '0';
  const hudFlags = {
    stats: localStorage.getItem('sc_hud_stats') !== '0',
    ifb: localStorage.getItem('sc_hud_ifb') !== '0',
    led: localStorage.getItem('sc_hud_led') !== '0',
    grid: localStorage.getItem('sc_hud_grid') !== '0',
    pause: localStorage.getItem('sc_hud_pause') !== '0',
    copy: localStorage.getItem('sc_hud_copy') !== '0',
    ptt: localStorage.getItem('sc_hud_ptt') !== '0',
  };
  let hasScenes = false;
  let cleanMode = false;
  let audioMonitorOn = true;
  let pttActive = false;
  let icomSeq = Math.floor(Math.random() * 0x7fffffff);
  let lastCue = '';
  let fpsCount = 0;
  let bytesSentSec = 0;
  let batteryPct = 100;
  let lastRxMs = 0;
  let everConnected = false;
  let linkOpened = false;  // the WebSocket opened at least once
  let linkFails = 0;
  const dedupSeen = new Set();
  const dedupOrder = [];

  // VideoEncoder hardware H.264 state (zero-copy high-FPS)
  const hasWebCodecs = typeof VideoEncoder !== 'undefined' && typeof VideoFrame !== 'undefined';
  let preferWebCodecs = hasWebCodecs;
  let hwEncoder = null;
  let activeEncoderCfg = '';
  let hwFrameCount = 0;
  let activeCodecName = 'H264';
  let pendingJpeg = false;
  let forceKeyframeNext = true;

  // Wi-Fi pacing. OBS confirms every frame, so we know how far behind the link is and
  // skip frames before encoding them instead of letting seconds of video pile up.
  const MIN_BPS = 1200000;
  const JPEG_MAX_BPS = 40000000;
  let maxBps = 9000000;
  let targetBps = 0;       // 0 = start from the maximum
  let inFlight = [];       // [{ ts, at, bytes }] sent, not confirmed yet
  let ackedBytes = 0;
  let ackedSteps = [];     // bytes confirmed in each of the last 4 pacing steps
  let linkBusy = false;    // the link was behind at some point since the last pacing step
  let minRtt = 0;
  let busySteps = [];      // was the link behind in each of the last 4 pacing steps
  let pacingStep = 0;
  let holdSteps = 0;
  let lastKeyMs = 0;
  let halfRate = false;    // send every 2nd frame
  let halfRateSkip = false;

  function resetPacing() {
    inFlight = []; ackedBytes = 0; ackedSteps = []; linkBusy = false; minRtt = 0; busySteps = []; holdSteps = 0;
  }
  function onFrameAck(ts, needKey) {
    const now = performance.now();
    while (inFlight.length && inFlight[0].ts <= ts) {
      const f = inFlight.shift();
      const rtt = now - f.at;
      ackedBytes += f.bytes;
      minRtt = minRtt ? Math.min(minRtt * 1.002, rtt) : rtt;
      if (rtt > minRtt + 100 && !afterKeyframe()) linkBusy = true;
    }
    if (needKey) forceKeyframeNext = true;
  }
  // One keyframe is as big as a dozen normal frames, a short bump after it is not a slow link
  function afterKeyframe() { return performance.now() - lastKeyMs < 350; }
  function linkBehind() {
    if (!inFlight.length) return false;
    const waited = performance.now() - inFlight[0].at;
    if (waited > 2000) inFlight = []; // never wait forever for a confirmation, try a frame again
    const behind = waited > minRtt + 90;
    if (behind && !afterKeyframe()) linkBusy = true;
    return behind;
  }
  function trackSent(ts, bytes) {
    inFlight.push({ ts, at: performance.now(), bytes });
    fpsCount++;
    bytesSentSec += bytes;
  }
  // Runs 4x a second: back off fast when the link is behind, creep up when it is calm
  setInterval(() => {
    const top = preferWebCodecs ? maxBps : JPEG_MAX_BPS;
    if (!targetBps || targetBps > top) targetBps = top;
    ackedSteps.push(ackedBytes);
    if (ackedSteps.length > 4) ackedSteps.shift();
    ackedBytes = 0;
    const measured = ackedSteps.reduce((a, b) => a + b, 0) * 8 * 4 / ackedSteps.length;
    if (holdSteps > 0) holdSteps--;
    busySteps.push(linkBusy);
    if (busySteps.length > 4) busySteps.shift();
    const busy = busySteps.filter(Boolean).length;
    pacingStep++;
    // One short hiccup (OBS opening a window, a Wi-Fi scan) is no reason to lose quality
    if (busy >= 3) {
      if (holdSteps === 0) {
        targetBps = Math.max(MIN_BPS, Math.min(targetBps * 0.85, Math.max(measured * 0.9, targetBps * 0.6)));
        holdSteps = 3;
      }
    } else if (busy <= 1 && !linkBusy && busySteps.length === 4 && measured > 0 && pacingStep % 2 === 0) {
      targetBps = Math.min(top, targetBps * 1.1);
    }
    linkBusy = false;
    if (!preferWebCodecs) window.jpegQuality = Math.max(0.35, Math.min(0.74, 0.35 + 0.39 * targetBps / 25000000));
    applyEncoderBitrate();
  }, 250);

  document.getElementById('camNameInput').value = camName;
  document.getElementById('pinInput').value = pairingPin;
  document.getElementById('proNameInput').value = camName;
  document.getElementById('btn30').classList.toggle('on', targetFps === 30);
  document.getElementById('btn60').classList.toggle('on', targetFps === 60);

  const capCanvas = document.createElement('canvas');
  const capCtx = capCanvas.getContext('2d', { alpha: false });

  function isPttReady() { return pttActive && ws && ws.readyState === 1; }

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

  async function requestKeepAwake() {
    if ('wakeLock' in navigator) {
      try { wakeLock = await navigator.wakeLock.request('screen'); } catch (_) {}
    }
  }
  document.addEventListener('visibilitychange', () => {
    if (document.visibilityState === 'visible' && everConnected) requestKeepAwake();
  });

  if (navigator.getBattery) {
    navigator.getBattery().then(b => {
      const upd = () => { batteryPct = Math.round((b.level || 1) * 100); };
      upd();
      b.addEventListener('levelchange', upd);
    }).catch(() => {});
  }

  window.openPairModal = () => document.getElementById('pairModal').classList.remove('hidden');

  async function bootCameraAndLink(fromUserTap) {
    if (fromUserTap) ensureAudioCtx();
    document.getElementById('pairErr').textContent = '';
    try {
      await startCameraStream();
      requestKeepAwake();
      document.getElementById('pairModal').classList.add('hidden');
      connectWs();
    } catch (e) {
      document.getElementById('pairErr').textContent = 'Camera access required: ' + e.message;
      document.getElementById('pairModal').classList.remove('hidden');
      connectWs();
    }
  }

  window.startFromModal = async () => {
    camName = document.getElementById('camNameInput').value.trim() || camName;
    localStorage.setItem('sc_cam_name', camName);
    document.getElementById('proNameInput').value = camName;
    pairingPin = document.getElementById('pinInput').value.trim();
    localStorage.setItem('sc_pin', pairingPin);
    await bootCameraAndLink(true);
  };

  async function populateCameraChoices() {
    if (!navigator.mediaDevices || !navigator.mediaDevices.enumerateDevices) return;
    const devs = await navigator.mediaDevices.enumerateDevices();
    const cams = devs.filter(d => d.kind === 'videoinput');
    const rear = cams.filter(d => !/front|user|facetime/i.test(d.label));
    rearDevices = rear.length ? rear : cams;
    const sel = document.getElementById('camSelect');
    sel.innerHTML = '';
    rearDevices.forEach((d, idx) => {
      const opt = document.createElement('option');
      opt.value = d.deviceId;
      opt.textContent = d.label || ('Camera ' + (idx + 1));
      if (d.deviceId === selectedVideoDeviceId) opt.selected = true;
      sel.appendChild(opt);
    });
  }

  function isScreenLandscape() {
    if (screen.orientation && screen.orientation.type) {
      return screen.orientation.type.startsWith('landscape');
    }
    if (typeof window.orientation === 'number') {
      return Math.abs(window.orientation) === 90;
    }
    return window.innerWidth >= window.innerHeight;
  }

  function getOrientationTarget() {
    // Always enforce Landscape output dimensions (hi x lo)
    const wantLandscape = (orientPref !== 'portrait');
    const hi = Math.max(reqW, reqH), lo = Math.min(reqW, reqH);
    const wantW = wantLandscape ? hi : lo;
    const wantH = wantLandscape ? lo : hi;
    return { wantLandscape, wantW, wantH, aspect: wantW / wantH };
  }

  function getEffectiveRotateDeg() {
    if (manualRotateDeg !== 0) return manualRotateDeg;
    // If browser sensor is still portrait while landscape is enforced, auto-rotate 270 deg to output landscape
    if (orientPref === 'landscape' && vf.videoWidth > 0 && vf.videoHeight > 0 && vf.videoWidth < vf.videoHeight) {
      return 270;
    }
    return 0;
  }

  function updateVideoTransform() {
    const effRot = getEffectiveRotateDeg();
    const swapped = (effRot % 180) !== 0;
    if (swapped) {
      vf.style.width = window.innerHeight + 'px';
      vf.style.height = window.innerWidth + 'px';
    } else {
      vf.style.width = '100%';
      vf.style.height = '100%';
    }
    const parts = ['translate(-50%, -50%)'];
    if (effRot) parts.push('rotate(' + effRot + 'deg)');
    if (currentZoom > 1.01) parts.push('scale(' + currentZoom + ')');
    vf.style.transform = parts.join(' ');
    const rp = document.getElementById('rotPill');
    if (rp) {
      rp.textContent = manualRotateDeg ? ('ROT ' + manualRotateDeg + '°') : (effRot ? 'ROT LAND' : 'ROT 0°');
      rp.classList.toggle('gold', effRot !== 0);
    }
  }

  window.cycleManualRotate = () => {
    manualRotateDeg = (manualRotateDeg + 90) % 360;
    localStorage.setItem('sc_rotate_deg', String(manualRotateDeg));
    closeHwEncoder();
    forceKeyframeNext = true;
    updateVideoTransform();
  };

  window.setOrientPref = async (pref) => {
    orientPref = pref;
    localStorage.setItem('sc_orient_pref', pref);
    document.getElementById('btnOrientAuto').classList.toggle('on', pref === 'auto');
    document.getElementById('btnOrientLand').classList.toggle('on', pref === 'landscape');
    document.getElementById('btnOrientPort').classList.toggle('on', pref === 'portrait');
    updateVideoTransform();
    drawGrid();
    closeHwEncoder();
    forceKeyframeNext = true;
    scheduleOrientationSync();
  };

  async function syncOrientationWithStream(forceRestartIfMismatch) {
    if (paused || !stream || orientSyncBusy) return;
    updateVideoTransform();
    const { wantLandscape, wantW, wantH, aspect } = getOrientationTarget();
    const vw = vf.videoWidth || 0, vh = vf.videoHeight || 0;
    if (vw > 0 && vh > 0 && (vw > vh) === wantLandscape) return;

    orientSyncBusy = true;
    try {
      const track = stream.getVideoTracks()[0];
      if (track && track.applyConstraints) {
        await track.applyConstraints({
          width: { ideal: wantW },
          height: { ideal: wantH },
          aspectRatio: { ideal: aspect },
          frameRate: { ideal: targetFps }
        }).catch(() => {});
      }
      await new Promise(r => setTimeout(r, 220));
      const nw = vf.videoWidth || 0, nh = vf.videoHeight || 0;
      if (nw > 0 && nh > 0 && (nw > nh) !== wantLandscape && forceRestartIfMismatch !== false) {
        await startCameraStream().catch(() => {});
      }
      updateVideoTransform();
      closeHwEncoder();
      forceKeyframeNext = true;
    } finally {
      orientSyncBusy = false;
    }
  }

  function scheduleOrientationSync() {
    updateVideoTransform();
    clearTimeout(orientDebounceTimer);
    orientDebounceTimer = setTimeout(() => {
      updateVideoTransform();
      drawGrid();
      syncOrientationWithStream(true);
    }, 180);
  }
  if (screen.orientation && screen.orientation.addEventListener) {
    screen.orientation.addEventListener('change', scheduleOrientationSync);
  }
  window.addEventListener('orientationchange', scheduleOrientationSync);
  window.addEventListener('resize', scheduleOrientationSync);
  vf.addEventListener('resize', () => {
    updateVideoTransform();
    closeHwEncoder();
    forceKeyframeNext = true;
    drawGrid();
  });
  vf.addEventListener('loadedmetadata', () => {
    setTimeout(() => syncOrientationWithStream(true), 120);
  });

  async function startCameraStream() {
    stopCameraStream();
    if (paused) return;
    const { wantW, wantH, aspect } = getOrientationTarget();
    const videoConstraints = selectedVideoDeviceId
      ? { deviceId: { exact: selectedVideoDeviceId }, width: { ideal: wantW }, height: { ideal: wantH }, aspectRatio: { ideal: aspect }, frameRate: { ideal: targetFps } }
      : { facingMode: { ideal: 'environment' }, width: { ideal: wantW }, height: { ideal: wantH }, aspectRatio: { ideal: aspect }, frameRate: { ideal: targetFps } };
    stream = await navigator.mediaDevices.getUserMedia({ video: videoConstraints, audio: false });
    vf.srcObject = stream;
    await vf.play().catch(() => {});
    const track = stream.getVideoTracks()[0];
    if (track) selectedVideoDeviceId = track.getSettings().deviceId || selectedVideoDeviceId;
    await populateCameraChoices();
    forceKeyframeNext = true;
    updateVideoTransform();
    scheduleFramePump();
  }

  function stopCameraStream() {
    closeHwEncoder();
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
    pinRejected = false;
    const proto = (location.protocol === 'https:') ? 'wss:' : 'ws:';
    ws = new WebSocket(proto + '//' + location.host + '/ws');
    ws.binaryType = 'arraybuffer';

    ws.onopen = () => {
      lastRxMs = Date.now();
      linkOpened = true;
      resetPacing();
      forceKeyframeNext = true;
      ws.send(JSON.stringify({
        type: 'hello',
        role: 'camera',
        pin: pairingPin,
        deviceId: currentDeviceId,
        name: camName,
        os: isSafari ? 'safari' : 'chrome',
        transport: 'browser_ws',
        lenses: ['ultra_wide', 'wide', 'telephoto'],
        codecs: preferWebCodecs && ('VideoEncoder' in window) ? ['h264', 'mjpeg'] : ['mjpeg'],
        batteryPct: batteryPct,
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
      if (!linkOpened && ++linkFails === 2 && location.protocol === 'https:') showCertHelp();
      setTimeout(() => { if (!pinRejected && (!ws || ws.readyState > 1)) connectWs(); }, 2000);
    };
  }

  // The page loaded but its WebSocket is refused: some browsers (iPhone Safari) do that
  // until the certificate is really trusted, accepting the warning is not enough
  async function showCertHelp() {
    let port = 47474;
    try { port = (await (await fetch('/health', { cache: 'no-store' })).json()).httpPort || port; } catch (_) {}
    const a = document.createElement('a');
    a.href = 'http://' + location.hostname + ':' + port + '/?setup#pin=' + encodeURIComponent(pairingPin);
    a.textContent = 'Install the certificate';
    a.style.color = '#38bdf8';
    const err = document.getElementById('pairErr');
    err.textContent = 'This device blocks the video link to OBS. ';
    err.appendChild(a);
    openPairModal();
  }

  function markConnectionLost() {
    tallyFrame.className = 'lost';
    tallyPill.className = 'pill lost hud-item';
    tallyPill.textContent = 'OBS LOST';
    statsPill.textContent = 'OFFLINE • Reconnecting...';
  }

  function handleJson(msg) {
    switch (msg.type) {
      case 'hello_ack':
        everConnected = true;
        forceKeyframeNext = true;
        if (msg.camId) myCamId = msg.camId;
        document.getElementById('pairModal').classList.add('hidden');
        document.getElementById('pairErr').textContent = '';
        break;
      case 'auth_error':
        pinRejected = true; // wait for a new PIN instead of retrying the wrong one
        document.getElementById('pairErr').textContent = msg.reason || 'Invalid PIN';
        openPairModal();
        break;
      case 'vack':
        onFrameAck(msg.ts, msg.key);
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
          tallyPill.textContent = air + (msg.programScene ? ' • ' + msg.programScene : '');
        } else if (st === 'preview') {
          tallyPill.className = 'pill pvw hud-item';
          tallyPill.textContent = 'PVW' + (msg.previewScene ? ' • ' + msg.previewScene : '');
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
        if (typeof msg.paused === 'boolean') togglePause(msg.paused);
        if (msg.zoom) setZoom(msg.zoom);
        if (msg.lens) switchLensMode(msg.lens === 'ultra_wide' ? 'uw' : (msg.lens === 'telephoto' ? 't' : 'w'));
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
      b.textContent = slot.label;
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
    if (bytes[2] !== 3 || !audioMonitorOn) return;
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
    if (audioCtx.state === 'suspended') {
      ifbPill.className = 'pill warn hud-item';
      ifbPill.textContent = 'TAP FOR IFB';
      audioCtx.resume().catch(() => {});
    } else {
      ifbPill.className = 'pill live hud-item';
      ifbPill.textContent = 'DIRECTOR';
      clearTimeout(ifbPill._t);
      ifbPill._t = setTimeout(() => {
        ifbPill.className = 'pill ' + (audioMonitorOn ? 'green' : 'warn') + ' hud-item';
        ifbPill.textContent = audioMonitorOn ? 'IFB ON' : 'MUTED';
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
    if (nextAudioTime - audioCtx.currentTime > 0.08) {
      nextAudioTime = audioCtx.currentTime + 0.015;
    }
    nextAudioTime = Math.max(audioCtx.currentTime, nextAudioTime);
    srcNode.start(nextAudioTime);
    nextAudioTime += abuf.duration;
  }

  function packMediaFrame(type, flags, payloadBytes, tsUs) {
    const out = new Uint8Array(16 + payloadBytes.length);
    const dv = new DataView(out.buffer);
    out[0] = 0x53; out[1] = 0x43; out[2] = type; out[3] = flags;
    const us = tsUs || Math.floor(performance.now() * 1000);
    dv.setUint32(4, Math.floor(us / 4294967296), false);
    dv.setUint32(8, us >>> 0, false);
    dv.setUint32(12, payloadBytes.length, false);
    out.set(payloadBytes, 16);
    return out;
  }

  function closeHwEncoder() {
    if (hwEncoder) {
      try { if (hwEncoder.state !== 'closed') hwEncoder.close(); } catch (_) {}
      hwEncoder = null;
    }
    activeEncoderCfg = '';
    hwFrameCount = 0;
  }

  let encoderInitPromise = null;
  let encoderInitKey = '';
  let encoderCfg = null;

  function applyEncoderBitrate() {
    if (!hwEncoder || hwEncoder.state !== 'configured' || !encoderCfg) return;
    const cur = encoderCfg.bitrate;
    // Small steps are not worth restarting the encoder's rate control for
    if (targetBps > cur * 0.85 && targetBps < cur * 1.25 && !(targetBps === maxBps && cur < maxBps)) return;
    // On a weak link 30 clean frames look better than 60 smeared ones
    halfRate = targetFps >= 50 && targetBps < maxBps * 0.4;
    encoderCfg = { ...encoderCfg, bitrate: Math.round(targetBps), framerate: halfRate ? targetFps / 2 : targetFps };
    try { hwEncoder.configure(encoderCfg); } catch (_) { closeHwEncoder(); }
  }

  function initHwEncoderFor(w, h, fps) {
    if (!preferWebCodecs || typeof VideoEncoder === 'undefined' || typeof VideoFrame === 'undefined') return null;
    const key = w + 'x' + h + '@' + fps;
    if (hwEncoder && activeEncoderCfg === key && hwEncoder.state === 'configured') return hwEncoder;
    if (encoderInitPromise && encoderInitKey === key) return null;

    encoderInitKey = key;
    encoderInitPromise = (async () => {
      closeHwEncoder();
      maxBps = h >= 1080 ? (fps >= 50 ? 9000000 : 7000000) : (fps >= 50 ? 5500000 : 4000000);
      const bps = Math.round(targetBps ? Math.min(targetBps, maxBps) : maxBps);
      // Constrained Baseline L4.2 first -> guarantees zero B-frame reordering latency at 1080p60.
      // Then the same without hardware: software H.264 still beats JPEG, which needs ~10x the Wi-Fi.
      const configs = [];
      for (const hw of ['prefer-hardware', 'no-preference']) {
        for (const codec of ['avc1.42002A', 'avc1.42E02A', 'avc1.4D002A', 'avc1.64002A', 'avc1.420028', 'avc1.42E01F']) {
          configs.push({ codec, width: w, height: h, bitrate: bps, framerate: fps, hardwareAcceleration: hw, latencyMode: 'realtime', avc: { format: 'annexb' } });
        }
      }
      let chosen = null;
      for (const c of configs) {
        try {
          const sup = await VideoEncoder.isConfigSupported(c);
          if (sup && sup.supported) { chosen = c; break; }
        } catch (_) {}
      }
      if (!chosen) {
        preferWebCodecs = false;
        activeCodecName = 'MJPEG';
        encoderInitPromise = null;
        return;
      }

      const enc = new VideoEncoder({
        output: (chunk) => {
          if (!ws || ws.readyState !== 1 || paused) return;
          const raw = new Uint8Array(chunk.byteLength);
          chunk.copyTo(raw);
          const flags = 0x01 | (chunk.type === 'key' ? 0x10 : 0x00); // FLAG_CODEC_H264 | FLAG_KEYFRAME
          const pkt = packMediaFrame(1, flags, raw, chunk.timestamp);
          ws.send(pkt);
          trackSent(chunk.timestamp, pkt.byteLength);
        },
        error: () => {
          preferWebCodecs = false;
          activeCodecName = 'MJPEG';
          closeHwEncoder();
        }
      });
      enc.configure(chosen);
      encoderCfg = chosen;
      halfRate = false;
      hwEncoder = enc;
      activeEncoderCfg = key;
      activeCodecName = 'H264';
      forceKeyframeNext = true;
      encoderInitPromise = null;
    })().catch(() => { encoderInitPromise = null; });
    return null;
  }

  function compute16x9Crop(vw, vh, tw, th) {
    const srcRatio = vw / Math.max(1, vh);
    const dstRatio = tw / Math.max(1, th);
    let sx = 0, sy = 0, sw = vw, sh = vh;
    if (srcRatio > dstRatio + 0.01) {
      sw = Math.round(vh * dstRatio);
      sx = Math.round((vw - sw) / 2);
    } else if (srcRatio < dstRatio - 0.01) {
      sh = Math.round(vw / dstRatio);
      sy = Math.round((vh - sh) / 2);
    }
    return { sx, sy, sw, sh };
  }

  let pumpHandle = null;
  let lastSendTs = 0;
  function processOneVideoFrame(nowTs, isRvfc) {
    if (paused || !ws || ws.readyState !== 1 || !stream || vf.videoWidth === 0) return;
    if (!isRvfc) {
      const minInterval = 1000 / Math.max(15, targetFps) * 0.90;
      if (nowTs - lastSendTs < minInterval) return;
    }

    if (linkBehind()) return;
    if (preferWebCodecs && halfRate) {
      halfRateSkip = !halfRateSkip;
      if (halfRateSkip) return;
    }

    const vw = vf.videoWidth, vh = vf.videoHeight;
    const effRot = getEffectiveRotateDeg();
    const swapDims = (effRot % 180) !== 0;
    const rawW = swapDims ? vh : vw;
    const rawH = swapDims ? vw : vh;
    const encW = rawW & ~1, encH = rawH & ~1;
    if (encW < 2 || encH < 2) return;

    if (preferWebCodecs && typeof VideoEncoder !== 'undefined' && typeof VideoFrame !== 'undefined') {
      const enc = initHwEncoderFor(encW, encH, targetFps);
      if (enc && enc.state === 'configured') {
        if (enc.encodeQueueSize > 1) return;
        lastSendTs = nowTs;
        let vframe = null;
        if (!effRot && vw === encW && vh === encH) {
          // 100% Zero-copy direct GPU VideoFrame from <video> at native landscape resolution
          vframe = new VideoFrame(vf, { timestamp: Math.floor(performance.now() * 1000) });
        } else {
          if (capCanvas.width !== encW || capCanvas.height !== encH) { capCanvas.width = encW; capCanvas.height = encH; }
          capCtx.save();
          capCtx.translate(encW / 2, encH / 2);
          if (effRot) capCtx.rotate(effRot * Math.PI / 180);
          const drawW = swapDims ? encH : encW;
          const drawH = swapDims ? encW : encH;
          capCtx.drawImage(vf, -drawW / 2, -drawH / 2, drawW, drawH);
          capCtx.restore();
          vframe = new VideoFrame(capCanvas, { timestamp: Math.floor(performance.now() * 1000) });
        }
        // Nothing gets lost on the way, and OBS asks when it needs a keyframe, so they can be rare
        const isKey = (forceKeyframeNext && nowTs - lastKeyMs > 250) || hwFrameCount === 0 || nowTs - lastKeyMs > 10000;
        if (isKey) { forceKeyframeNext = false; lastKeyMs = nowTs; }
        hwFrameCount++;
        enc.encode(vframe, { keyFrame: isKey });
        vframe.close();
      }
      return;
    }

    // Fallback MJPEG path (when WebCodecs H.264 is unavailable)
    activeCodecName = 'MJPEG';
    if (pendingJpeg) return;
    lastSendTs = nowTs;
    pendingJpeg = true;
    const fbSwap = (effRot % 180) !== 0;
    const fallbackW = Math.min(Math.max(reqW, reqH), 1280);
    const fallbackH = Math.min(Math.min(reqW, reqH), 720);
    if (capCanvas.width !== fallbackW || capCanvas.height !== fallbackH) {
      capCanvas.width = fallbackW; capCanvas.height = fallbackH;
    }
    if (!effRot) {
      const c = compute16x9Crop(vw, vh, fallbackW, fallbackH);
      capCtx.drawImage(vf, c.sx, c.sy, c.sw, c.sh, 0, 0, fallbackW, fallbackH);
    } else {
      capCtx.save();
      capCtx.translate(fallbackW / 2, fallbackH / 2);
      capCtx.rotate(effRot * Math.PI / 180);
      const dw = fbSwap ? fallbackH : fallbackW;
      const dh = fbSwap ? fallbackW : fallbackH;
      capCtx.drawImage(vf, -dw / 2, -dh / 2, dw, dh);
      capCtx.restore();
    }
    capCanvas.toBlob(async (blob) => {
      try {
        if (blob && ws && ws.readyState === 1 && !paused) {
          const ab = await blob.arrayBuffer();
          const ts = Math.floor(performance.now() * 1000);
          const pkt = packMediaFrame(1, 0x03 | 0x10, new Uint8Array(ab), ts);
          ws.send(pkt);
          trackSent(ts, pkt.byteLength);
        }
      } finally {
        pendingJpeg = false;
      }
    }, 'image/jpeg', window.jpegQuality);
  }

  function scheduleFramePump() {
    if (pumpHandle) return;
    const tick = (now, isRvfc) => {
      pumpHandle = 0;
      processOneVideoFrame(now || performance.now(), isRvfc);
      if (vf.requestVideoFrameCallback && stream) {
        pumpHandle = vf.requestVideoFrameCallback((t) => tick(t, true));
      } else {
        pumpHandle = requestAnimationFrame((t) => tick(t, false));
      }
    };
    if (vf.requestVideoFrameCallback) {
      pumpHandle = vf.requestVideoFrameCallback((t) => tick(t, true));
    } else {
      pumpHandle = requestAnimationFrame((t) => tick(t, false));
    }
  }
  scheduleFramePump();

  setInterval(() => {
    const fps = fpsCount; fpsCount = 0;
    const kbps = Math.round((bytesSentSec * 8) / 1000); bytesSentSec = 0;
    if (ws && ws.readyState === 1) {
      const effSwap = (getEffectiveRotateDeg() % 180) !== 0;
      const curW = effSwap ? (vf.videoHeight || reqW) : (vf.videoWidth || reqW);
      const curH = effSwap ? (vf.videoWidth || reqH) : (vf.videoHeight || reqH);
      statsPill.textContent = curW + 'x' + curH + ' • ' + fps + 'fps • ' + activeCodecName + ' • ' + kbps + 'k • ' + batteryPct + '%';
      statsPill.style.color = '#10b981';
      ws.send(JSON.stringify({ type: 'telemetry', batteryPct: batteryPct, headsetConnected: audioMonitorOn, videoPaused: paused }));
      if (lastRxMs && Date.now() - lastRxMs > 6500) {
        markConnectionLost();
        try { ws.close(); } catch (_) {}
      }
    }
  }, 1000);

  // PTT Microphone (AudioWorklet off-main-thread 48kHz PCM16 <= 960B chunks, GainNode=0)
  const pttBtn = document.getElementById('pttBtn');
  let pttWorkletReady = false;
  function emitCamIntercomChunk(pcmBytes, rmsLevel) {
    if (!isPttReady()) return;
    vuBar.style.width = Math.min(100, Math.round(rmsLevel * 220)) + '%';
    for (let off = 0; off < pcmBytes.length; off += 960) {
      const chunk = pcmBytes.subarray(off, Math.min(pcmBytes.length, off + 960));
      const si = new Uint8Array(18 + chunk.length);
      const sdv = new DataView(si.buffer);
      si[0] = 0x53; si[1] = 0x49; si[2] = 2; si[3] = 0x01 | 0x08;
      sdv.setUint32(4, myCamId, false);
      sdv.setUint32(8, 0, false);
      sdv.setUint32(12, (icomSeq++) >>> 0, false);
      sdv.setUint16(16, chunk.length, false);
      si.set(chunk, 18);
      ws.send(packMediaFrame(3, 0x20, si));
    }
  }
  async function ensureCamPttWorklet() {
    if (pttWorkletReady || !audioCtx.audioWorklet) return pttWorkletReady;
    const code = "class ScPttProc extends AudioWorkletProcessor{constructor(){super();this.s=false;this.r=sampleRate/48000;this.p=0;this.a=new Int16Array(480);this.l=0;this.q=0;this.port.onmessage=e=>{if(e.data==='stop')this.s=true};}process(i){if(this.s)return false;const x=i[0]&&i[0][0];if(!x||!x.length)return true;const n=x.length;while(this.p<n){const k=Math.floor(this.p),f=this.p-k,s0=x[k],s1=x[k+1<n?k+1:n-1],v=Math.max(-1,Math.min(1,s0+(s1-s0)*f));this.q+=v*v;this.a[this.l++]=v<0?v*32768:v*32767;if(this.l===480){const o=new Int16Array(this.a),rms=Math.sqrt(this.q/480);this.port.postMessage({buf:o.buffer,rms},[o.buffer]);this.l=0;this.q=0;}this.p+=this.r;}this.p-=n;return true;}}registerProcessor('sc-ptt-proc',ScPttProc);";
    const url = URL.createObjectURL(new Blob([code], { type: 'application/javascript' }));
    try { await audioCtx.audioWorklet.addModule(url); pttWorkletReady = true; }
    finally { URL.revokeObjectURL(url); }
    return pttWorkletReady;
  }
  async function startPtt() {
    if (pttActive) return;
    pttActive = true;
    pttBtn.classList.remove('orange'); pttBtn.classList.add('red'); pttBtn.textContent = 'TALK...';
    ensureAudioCtx();
    try {
      const mstream = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: true, noiseSuppression: true, autoGainControl: true, channelCount: 1 }, video: false });
      if (!pttActive) { mstream.getTracks().forEach(t => t.stop()); return; }
      micSource = audioCtx.createMediaStreamSource(mstream);
      micZeroGain = audioCtx.createGain();
      micZeroGain.gain.value = 0.0;
      let usedWorklet = false;
      if (audioCtx.audioWorklet && typeof AudioWorkletNode !== 'undefined') {
        try {
          if (await ensureCamPttWorklet()) {
            if (!pttActive) { mstream.getTracks().forEach(t => t.stop()); return; }
            const node = new AudioWorkletNode(audioCtx, 'sc-ptt-proc', { numberOfInputs: 1, numberOfOutputs: 1, channelCount: 1 });
            node._mstream = mstream;
            node.port.onmessage = (ev) => {
              if (ev.data && ev.data.buf) emitCamIntercomChunk(new Uint8Array(ev.data.buf), ev.data.rms || 0);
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
          if (!isPttReady()) return;
          const input = ev.inputBuffer.getChannelData(0);
          let sq = 0;
          const outLen = Math.max(1, Math.floor(input.length / ratio));
          const pcm = new Uint8Array(outLen * 2);
          const dv = new DataView(pcm.buffer);
          for (let i = 0; i < outLen; i++) {
            const pos = Math.min(input.length - 1, i * ratio), idx = Math.floor(pos), frac = pos - idx;
            const s = Math.max(-1, Math.min(1, input[idx] + (input[Math.min(input.length - 1, idx + 1)] - input[idx]) * frac));
            sq += s * s;
            dv.setInt16(i * 2, Math.floor(s < 0 ? s * 32768 : s * 32767), true);
          }
          emitCamIntercomChunk(pcm, Math.sqrt(sq / outLen));
        };
        micProc = sp;
      }
      micSource.connect(micProc);
      micProc.connect(micZeroGain);
      micZeroGain.connect(audioCtx.destination);
    } catch (_) { stopPtt(); }
  }
  function stopPtt() {
    pttActive = false;
    pttBtn.classList.remove('red'); pttBtn.classList.add('orange'); pttBtn.textContent = 'PTT';
    vuBar.style.width = '0%';
    if (micProc) {
      try { if (micProc.port) micProc.port.postMessage('stop'); } catch (_) {}
      try { micProc.disconnect(); micProc._mstream?.getTracks().forEach(t => t.stop()); } catch (_) {}
      micProc = null;
    }
    if (micZeroGain) { try { micZeroGain.disconnect(); } catch (_) {} micZeroGain = null; }
    if (micSource) { try { micSource.disconnect(); } catch (_) {} micSource = null; }
  }
  pttBtn.addEventListener('pointerdown', (e) => { e.preventDefault(); startPtt(); });
  window.addEventListener('pointerup', stopPtt);
  window.addEventListener('pointercancel', stopPtt);

  // Fullscreen & Hide Search Bar for Chrome + Safari
  function updateFullBtn() {
    const isFs = !!(document.fullscreenElement || document.webkitFullscreenElement || navigator.standalone);
    fullBtn.textContent = isFs ? 'EXIT' : 'FULL';
    fullBtn.classList.toggle('gold', isFs);
  }
  document.addEventListener('fullscreenchange', updateFullBtn);
  document.addEventListener('webkitfullscreenchange', updateFullBtn);

  window.toggleFullscreenBarless = async () => {
    const el = document.documentElement;
    const isFs = !!(document.fullscreenElement || document.webkitFullscreenElement);
    if (isFs) {
      (document.exitFullscreen || document.webkitExitFullscreen)?.call(document)?.catch?.(() => {});
      return;
    }
    if (isIosSafari && !navigator.standalone) {
      window.scrollTo(0, 1);
      document.getElementById('iosFsModal').classList.remove('hidden');
      return;
    }
    try {
      if (el.requestFullscreen) {
        await el.requestFullscreen({ navigationUI: 'hide' });
      } else if (el.webkitRequestFullscreen) {
        el.webkitRequestFullscreen();
      }
      if (orientPref === 'landscape' && screen.orientation && screen.orientation.lock) {
        screen.orientation.lock('landscape').catch(() => {});
      } else if (orientPref === 'auto' && screen.orientation && screen.orientation.unlock) {
        try { screen.orientation.unlock(); } catch (_) {}
      }
    } catch (_) {
      if (isSafari) document.getElementById('iosFsModal').classList.remove('hidden');
    }
  };

  window.toggleAudioMonitor = () => {
    ensureAudioCtx();
    audioMonitorOn = !audioMonitorOn;
    ifbPill.className = 'pill ' + (audioMonitorOn ? 'green' : 'warn') + ' hud-item';
    ifbPill.textContent = audioMonitorOn ? 'IFB ON' : 'MUTED';
    if (ws && ws.readyState === 1) {
      ws.send(JSON.stringify({ type: 'telemetry', batteryPct: batteryPct, headsetConnected: audioMonitorOn, videoPaused: paused }));
    }
  };

  window.togglePause = async (forceVal) => {
    paused = (typeof forceVal === 'boolean') ? forceVal : !paused;
    pauseOverlay.classList.toggle('show', paused);
    const pbtn = document.getElementById('pauseBtn');
    pbtn.className = 'rail-btn ' + (paused ? 'green' : '');
    pbtn.textContent = paused ? 'PLAY' : 'PAUSE';
    if (paused) stopCameraStream(); else await startCameraStream().catch(() => {});
    if (ws && ws.readyState === 1) {
      ws.send(JSON.stringify({ type: 'telemetry', batteryPct: batteryPct, headsetConnected: audioMonitorOn, videoPaused: paused }));
    }
  };

  window.sendCueAck = () => {
    cueBanner.classList.remove('show');
    if (ws && ws.readyState === 1) ws.send(JSON.stringify({ type: 'cue_ack', deviceId: currentDeviceId, cue: lastCue || 'READY' }));
  };

  window.switchLensMode = async (mode) => {
    ['lensUW','lensW','lensT'].forEach(id => document.getElementById(id).classList.remove('on'));
    document.getElementById(mode === 'uw' ? 'lensUW' : mode === 't' ? 'lensT' : 'lensW').classList.add('on');
    if (rearDevices.length > 1) {
      const idx = mode === 'uw' ? 0 : (mode === 't' ? rearDevices.length - 1 : Math.min(1, rearDevices.length - 1));
      const targetId = rearDevices[idx]?.deviceId;
      if (targetId && targetId !== selectedVideoDeviceId) {
        selectedVideoDeviceId = targetId;
        await startCameraStream().catch(() => {});
        return;
      }
    }
    setZoom(mode === 'uw' ? 1.0 : mode === 't' ? 2.0 : 1.0);
  };

  window.setZoom = (z) => {
    const track = stream?.getVideoTracks()[0];
    const cap = track?.getCapabilities?.();
    if (cap && cap.zoom) {
      const clamped = Math.max(cap.zoom.min || 1, Math.min(cap.zoom.max || 6, z));
      currentZoom = clamped;
      track.applyConstraints({ advanced: [{ zoom: clamped }] }).catch(() => {});
    } else {
      currentZoom = Math.max(1.0, Math.min(6.0, z));
      updateVideoTransform();
    }
    document.getElementById('zoomLbl').textContent = currentZoom.toFixed(1) + 'x';
    document.getElementById('zoomSlider').value = Math.round(currentZoom * 10);
  };

  // Pinch-to-Zoom + Tap-to-Focus reticle + Clean Mode tap-restore
  const stage = document.getElementById('stage');
  let pinchDist0 = 0, pinchZoom0 = 1.0;
  stage.addEventListener('touchstart', (e) => {
    if (e.touches.length === 2) {
      pinchDist0 = Math.hypot(e.touches[0].clientX - e.touches[1].clientX, e.touches[0].clientY - e.touches[1].clientY);
      pinchZoom0 = currentZoom;
    }
  }, { passive: true });
  stage.addEventListener('touchmove', (e) => {
    if (e.touches.length === 2 && pinchDist0 > 10) {
      const d = Math.hypot(e.touches[0].clientX - e.touches[1].clientX, e.touches[0].clientY - e.touches[1].clientY);
      setZoom(pinchZoom0 * (d / pinchDist0));
    }
  }, { passive: true });
  stage.addEventListener('click', (e) => {
    if (cleanMode) { setCleanMode(false); return; }
    reticle.style.left = e.clientX + 'px';
    reticle.style.top = e.clientY + 'px';
    reticle.classList.add('show');
    clearTimeout(reticle._t);
    reticle._t = setTimeout(() => reticle.classList.remove('show'), 1100);
    const track = stream?.getVideoTracks()[0];
    if (track?.applyConstraints) {
      const nx = Math.max(0, Math.min(1, e.clientX / Math.max(1, window.innerWidth)));
      const ny = Math.max(0, Math.min(1, e.clientY / Math.max(1, window.innerHeight)));
      track.applyConstraints({ advanced: [{ focusMode: 'continuous', pointsOfInterest: [{ x: nx, y: ny }] }] }).catch(() => {});
    }
  });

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
  window.cycleGrid = () => {
    gridMode = (gridMode + 1) % 4;
    const labels = ['GRID', '3x3', '2.39:1', '9:16'];
    const gb = document.getElementById('gridBtn');
    if (gb) {
      gb.textContent = labels[gridMode];
      gb.classList.toggle('on', gridMode > 0);
    }
    drawGrid();
  };
  window.addEventListener('resize', drawGrid);

  function applyHudVis() {
    document.getElementById('lensRail').classList.toggle('hidden', !showLens);
    document.getElementById('toolsRail').classList.toggle('hidden', !showTools);
    sceneBar.classList.toggle('hidden', !(showScenes && hasScenes));
    document.getElementById('lensToggleBtn').classList.toggle('active', showLens);
    document.getElementById('toolsToggleBtn').classList.toggle('active', showTools);
    document.getElementById('scenesToggleBtn').classList.toggle('active', showScenes);
    statsPill.classList.toggle('hidden', !hudFlags.stats);
    ifbPill.classList.toggle('hidden', !hudFlags.ifb);
    document.getElementById('torchBtn').classList.toggle('hidden', !hudFlags.led);
    document.getElementById('gridBtn').classList.toggle('hidden', !hudFlags.grid);
    document.getElementById('pauseBtn').classList.toggle('hidden', !hudFlags.pause);
    document.getElementById('copyBtn').classList.toggle('hidden', !hudFlags.copy);
    pttBtn.classList.toggle('hidden', !hudFlags.ptt);
    document.getElementById('vuWrap').classList.toggle('hidden', !hudFlags.ptt);
  }

  function buildCustomizeChips() {
    const row = document.getElementById('customizeRow');
    row.innerHTML = '';
    const defs = [['stats','STATS'],['ifb','IFB'],['led','LED'],['grid','GRID'],['pause','PAUSE'],['copy','COPY'],['ptt','PTT+VU']];
    defs.forEach(([k, label]) => {
      const b = document.createElement('button');
      b.className = 'rail-btn' + (hudFlags[k] ? ' on' : '');
      b.textContent = label;
      b.onclick = () => {
        hudFlags[k] = !hudFlags[k];
        localStorage.setItem('sc_hud_' + k, hudFlags[k] ? '1' : '0');
        b.classList.toggle('on', hudFlags[k]);
        applyHudVis();
      };
      row.appendChild(b);
    });
  }
  buildCustomizeChips();
  applyHudVis();

  window.toggleHudPart = (p) => {
    if (p === 'lens') { showLens = !showLens; localStorage.setItem('sc_hud_lens', showLens ? '1' : '0'); }
    if (p === 'tools') { showTools = !showTools; localStorage.setItem('sc_hud_tools', showTools ? '1' : '0'); }
    if (p === 'scenes') { showScenes = !showScenes; localStorage.setItem('sc_hud_scenes', showScenes ? '1' : '0'); }
    applyHudVis();
  };
  window.setCleanMode = (on) => { cleanMode = on; document.getElementById('hud').classList.toggle('clean', on); };
  window.toggleDim = (on) => document.getElementById('dimOverlay').classList.toggle('show', on);
  window.togglePro = (force) => {
    const d = document.getElementById('proDrawer');
    const next = (typeof force === 'boolean') ? force : !d.classList.contains('open');
    d.classList.toggle('open', next);
  };
  window.setRes = async (w, h) => {
    reqW = w; reqH = h;
    document.getElementById('btn1080').classList.toggle('on', w === 1920);
    document.getElementById('btn720').classList.toggle('on', w === 1280);
    await startCameraStream().catch(() => {});
  };
  window.setFps = async (f) => {
    targetFps = f;
    localStorage.setItem('sc_target_fps', String(f));
    document.getElementById('btn30').classList.toggle('on', f === 30);
    document.getElementById('btn60').classList.toggle('on', f === 60);
    closeHwEncoder();
    await startCameraStream().catch(() => {});
  };
  window.setFit = (fit) => {
    vf.classList.toggle('fit', fit);
    document.getElementById('btnFill').classList.toggle('on', !fit);
    document.getElementById('btnFit').classList.toggle('on', fit);
  };
  window.toggleEncoderMode = () => {
    preferWebCodecs = hasWebCodecs && !preferWebCodecs;
    targetBps = 0;
    closeHwEncoder();
    document.getElementById('btnCodecAuto').textContent = preferWebCodecs ? 'H.264 / AUTO' : 'MJPEG ONLY';
    document.getElementById('btnCodecAuto').classList.toggle('on', preferWebCodecs);
  };
  window.applyProConnect = async () => {
    camName = document.getElementById('proNameInput').value.trim() || camName;
    document.getElementById('camNameInput').value = camName;
    localStorage.setItem('sc_cam_name', camName);
    selectedVideoDeviceId = document.getElementById('camSelect').value || selectedVideoDeviceId;
    await startCameraStream().catch(() => {});
    connectWs();
    togglePro(false);
  };

  document.getElementById('btn30').classList.toggle('on', targetFps === 30);
  document.getElementById('btn60').classList.toggle('on', targetFps === 60);
  document.getElementById('btnOrientAuto').classList.toggle('on', orientPref === 'auto');
  document.getElementById('btnOrientLand').classList.toggle('on', orientPref === 'landscape');
  document.getElementById('btnOrientPort').classList.toggle('on', orientPref === 'portrait');
  updateVideoTransform();

  bootCameraAndLink(false);
})();
</script>
</body>
</html>
)HTML";
}

} // namespace studiocam

#pragma once

namespace studiocam {

// Served on plain http to other devices. Moves on to https by itself once the device trusts
// this PC, otherwise shows how to do that. __HTTPS_PORT__ is filled in by the server.
inline const char* studiocam_browser_setup_html() {
    return R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover" />
<meta name="theme-color" content="#06080d" />
<title>StudioCam Setup</title>
<style>
  * { box-sizing: border-box; }
  body { margin: 0; padding: 24px 18px 40px; background: #06080d; color: #e2e8f0; font: 16px/1.5 system-ui, sans-serif; }
  main { max-width: 460px; margin: 0 auto; }
  h1 { font-size: 22px; margin: 0 0 6px; color: #f8fafc; }
  p { margin: 0 0 14px; color: #a3b1c6; }
  section { background: #0d131f; border: 1px solid #263248; border-radius: 14px; padding: 16px; margin: 16px 0; }
  h2 { font-size: 16px; margin: 0 0 8px; color: #f8fafc; }
  ol { margin: 0 0 14px; padding-left: 22px; }
  li { margin: 6px 0; }
  b { color: #facc15; font-weight: 700; }
  a.btn { display: block; text-align: center; padding: 13px; border-radius: 10px; background: #1d4ed8; color: #fff; font-weight: 700; text-decoration: none; }
  a.alt { background: #1a2233; border: 1px solid #334155; }
  small { display: block; color: #7f8ea3; margin-top: 10px; }
  .hidden { display: none; }
</style>
</head>
<body>
<main>
  <div id="checking"><h1>Connecting to OBS...</h1></div>
  <div id="setup" class="hidden">
    <h1>Set up this device once</h1>
    <p>Browsers only allow the camera on a secure page, so this device has to trust your OBS PC first.</p>
    <p id="retry" class="hidden"><b>This device let the page open but blocked the video link.</b> Installing the certificate fixes that.</p>
    <section id="install">
      <h2 id="installTitle">Install the certificate</h2>
      <ol id="steps"></ol>
      <a class="btn" href="/studiocam.crt">Download certificate</a>
      <a class="btn alt" style="margin-top:10px" id="openBtn">Done, open StudioCam</a>
      <small>No more warnings on this device, even if the PC gets a new address. Only do this for a PC you trust.</small>
    </section>
    <section id="quick">
      <h2 id="quickTitle">Or skip the install</h2>
      <p id="quickText"></p>
      <a class="btn alt" id="quickBtn">Continue with a warning</a>
    </section>
  </div>
</main>
<script>
(() => {
  const $ = (id) => document.getElementById(id);
  const base = 'https://' + location.hostname + ':__HTTPS_PORT__';
  const target = base + location.pathname + location.hash;
  const forced = location.search === '?setup'; // sent back here because the video link was blocked
  const ua = navigator.userAgent;
  const ios = /iPhone|iPad|iPod/.test(ua) || (/Macintosh/.test(ua) && navigator.maxTouchPoints > 1);
  const android = /Android/.test(ua);

  const steps = ios ? [
    'Open this page in <b>Safari</b>, tap the button below and choose <b>Allow</b>.',
    'Open <b>Settings</b>, tap <b>Profile Downloaded</b> near the top, then <b>Install</b>.',
    'Go to <b>Settings > General > About > Certificate Trust Settings</b> and switch on <b>StudioCam</b>.',
    'Come back here.'
  ] : android ? [
    'Tap the button below to download the certificate.',
    'Open <b>Settings</b> and search for <b>CA certificate</b>.',
    'Tap it, choose <b>Install anyway</b> and pick <b>studiocam.crt</b>.',
    'Come back here.'
  ] : [
    'Download the certificate below.',
    'Import it as a <b>trusted root certificate</b> in your system or browser settings.',
    'Restart the browser and come back here.'
  ];
  $('steps').innerHTML = steps.map(s => '<li>' + s + '</li>').join('');
  $('quickText').innerHTML = ios
    ? 'Tap <b>Show Details</b>, then <b>visit this website</b>. Some iPhones still block the video after that, then you need the install.'
    : 'Your browser shows a warning. Tap <b>Advanced</b>, then <b>Proceed</b>.';
  $('openBtn').href = $('quickBtn').href = target;
  $('retry').classList.toggle('hidden', !forced);
  $('quick').classList.toggle('hidden', forced);
  if (!ios && !forced) { // accepting the warning is enough here, so offer that first
    $('quickTitle').textContent = 'Quick start';
    $('installTitle').textContent = 'Or get rid of the warning for good';
    $('quickBtn').classList.remove('alt');
    $('setup').insertBefore($('quick'), $('install'));
  }

  async function trusted() {
    const stop = new AbortController();
    const timer = setTimeout(() => stop.abort(), 4000);
    try { return (await fetch(base + '/health', { cache: 'no-store', signal: stop.signal })).ok; }
    catch (_) { return false; }
    finally { clearTimeout(timer); }
  }
  async function check() {
    if (!forced && await trusted()) { location.replace(target); return; }
    $('checking').classList.add('hidden');
    $('setup').classList.remove('hidden');
  }
  check();
  document.addEventListener('visibilitychange', () => { if (document.visibilityState === 'visible') check(); });
})();
</script>
</body>
</html>
)HTML";
}

} // namespace studiocam

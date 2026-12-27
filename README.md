<p align="center">
  <img src="docs/studiocam-banner.svg" alt="StudioCam — Pro Multi-Camera Production inside OBS Studio" width="100%" />
</p>

<h1 align="center">StudioCam</h1>
<p align="center">
  <strong>Turn phones into broadcast studio cameras — controlled 100% natively inside OBS Studio.</strong><br/>
  No external desktop companion app required. Everything — tally, isolated walkie-talkie mic intercom, scene switching, GPU LUTs, and virtual PTZ — runs directly inside OBS Studio.
</p>

<p align="center">
  <a href=".github/workflows/ci.yml"><img alt="CI" src="https://img.shields.io/badge/CI-OBS%20%2B%20Android-1D4ED8?style=for-the-badge" /></a>
  <a href=".github/workflows/ios-build.yml"><img alt="iOS Build" src="https://img.shields.io/badge/iOS-XcodeGen%20CI-0EA5E9?style=for-the-badge&logo=apple" /></a>
  <img alt="OBS Studio 33+" src="https://img.shields.io/badge/OBS%20Studio-33.0%2B-1E293B?style=for-the-badge&logo=obsstudio" />
  <a href="LICENSE"><img alt="License: GPL-2.0" src="https://img.shields.io/badge/License-GPL--2.0-10B981?style=for-the-badge" /></a>
</p>

---

## Why StudioCam?

StudioCam evolves the open-source `droidcam-obs-plugin` architecture into a complete multi-camera production console built **inside OBS Studio itself**:

| Capability | Details |
| :--- | :--- |
| **100% Native OBS Dock** | Single **StudioCam Pro Console** dock inside OBS Studio — shows LAN IP, live tally banner (`ON AIR` / `REC` / `STANDBY`), Studio Mode `CUT / TRANS`, connected phone telemetry, camera controls, and scene shortcuts. |
| **Isolated Director Mic (IFB)** | Select any **Custom Microphone & Headset** right inside OBS Dock with **Gain**, **Noise Gate**, live **Peak/VU Meter**, **Hold-to-Talk**, **Latch**, **Per-Camera Talk**, and global OBS **Push-to-Talk Hotkey** (`Settings → Hotkeys`). Routed separately over Opus (`UDP 47472` + USB TCP relay) with `(srcCamId, seq)` deduplication so it **never** plays twice or leaks into your broadcast stream audio. |
| **Broadcast Tally & Visual Cues** | Recursive Program / Preview / Standby tally resolver supporting OBS Groups, Nested Scenes, live `transition_start` / `transition_stop` tracking, and Studio Mode transitions, plus heartbeat liveness (`OBS CONNECTION LOST` alert on drops). Sends silent visual cues (`ZOOM IN`, `WIDER`, `PAN L/R`, `FOCUS`, `GOING LIVE`, or custom typed cues) with phone vibration and 1-tap `👍 COPY` acknowledgments. |
| **Pairing PIN & Safe Scene Control** | Every Wi-Fi / USB client must pair using the random 6-digit PIN shown in OBS Dock (`Set PIN` / `Copy` / `↻ New PIN`). Mobile Scene Switching is **disabled by default** (`Off by Default`) until enabled in the Dock. |
| **Selectable Scene Changer** | Check any subset of OBS scenes directly inside the OBS Dock, assign custom button labels, and switch live/preview scenes right from the Android or iPhone viewfinder. |
| **Pause & Deactivate in OBS** | Tapping **PAUSE** on the phone keeps the viewfinder & intercom alive while automatically hiding/deactivating the source in OBS (or switching to a configured fallback scene). Tapping **▶ PLAY** restores visibility and forces an instant IDR keyframe. |
| **GPU Color & Auto-Framing** | Built-in `studiocam_fx` OBS effect filter with 3D `.cube` LUT grading, exposure/contrast/saturation/warmth/tint sliders, and spring-damped **Virtual PTZ Face Auto-Framing**. |
| **Pro Mobile Camera Apps** | **Android** (`1080p`/`720p`, `30`/`60 FPS`, `H.264`/`HEVC`, pinch-to-zoom, tap-to-autofocus, 48 kHz phone mic + live HUD VU meter, zero-config LAN auto-discovery, USB ADB, Torch, OLED Dim) & **iOS** (SwiftUI + AVFoundation + VideoToolbox + Vision). |

---

## Architecture

```mermaid
flowchart LR
    subgraph Mobile["📱 Android / iPhone StudioCam"]
        CAM["Camera + Hardware Encoder (H.264 / HEVC)"]
        VU["48 kHz Mic + Headset-Safe IFB"]
        HUD["Tally Frame + Selectable Scene Changer"]
    end

    subgraph OBS["🎬 OBS Studio (studiocam-obs Plugin)"]
        SRC["Video/Audio Decoder (FFmpeg) + USB (usbmuxd / ADB)"]
        FX["GPU Filter: .cube LUT + Face PTZ (studiocam_fx)"]
        HUB["CameraHub (:47471 WS/TCP) + Beacon (:47473 UDP)"]
        TLY["Recursive Tally Engine (PGM / PVW)"]
        IFB["Isolated Opus Intercom Engine (:47472 UDP)"]
        DOCK["StudioCam Pro Console Dock (Qt6)"]
    end

    CAM -- "TCP :47470 (Frames + Face Meta + Cam Audio)" --> SRC
    SRC --> FX
    TLY --> HUB
    HUB <-- "TCP/WS :47471 (Tally, Roster, Cues, Scene Switch, Pause)" --> HUD
    HUB -. "UDP :47473 Auto-Discovery" .-> HUD
    DOCK --> IFB
    IFB <-- "UDP :47472 / USB Relay (48kHz Opus)" --> VU
```

---

## Repository Layout

```text
studiocam/
├── obs-plugin/          # Native C++/Qt6/FFmpeg OBS Studio plugin + StudioCam Pro Console Dock + GPU FX
├── android-app/         # Kotlin Camera2 + MediaCodec H.264/HEVC + Intercom Android app (Gradle)
├── ios-app/             # SwiftUI + AVFoundation + VideoToolbox iPhone app (XcodeGen + CI)
├── shared-protocol/     # Unified binary/JSON framing headers, schema, C++ tests & mock simulator
├── docs/                # Brand SVG logo & banner assets
└── .github/workflows/   # Automated CI for OBS/Android tests and unsigned iPhone .ipa builds
```

---

## Quick Start

> **On CachyOS / Arch Linux or setting up an AI coding agent?** See [docs/CACHYOS_AGENT_GUIDE.md](docs/CACHYOS_AGENT_GUIDE.md) for CachyOS `pacman` packages, build flags, verification, and `git push` instructions.

### 1. Build & Install the OBS Studio Plugin (Linux)

> Tested against **OBS Studio 32+/33+**, **Qt6** (`qt6-base`, `qt6-multimedia`), **SIMDe** (`libsimde-dev` / `simde`), **FFmpeg**, **libopus**, **libusbmuxd**, and **libimobiledevice**.

- **Ubuntu / Debian dependencies:**
  ```bash
  sudo apt-get install -y build-essential cmake obs-studio libobs-dev libsimde-dev \
    qt6-base-dev qt6-multimedia-dev libavcodec-dev libavutil-dev libswscale-dev \
    libopus-dev libusbmuxd-dev libimobiledevice-dev
  ```
- **CachyOS / Arch dependencies:**
  ```bash
  sudo pacman -S --needed git base-devel cmake obs-studio qt6-base qt6-multimedia \
    simde ffmpeg opus libusbmuxd libimobiledevice android-tools jdk17-openjdk
  ```

```bash
./obs-plugin/install.sh   # builds and installs
```

To update later: `git pull && ./obs-plugin/install.sh`, then restart OBS. Your settings and PIN are kept.

Launch OBS Studio, open **Docks → StudioCam Pro Console**, copy the 6-digit **Pairing PIN**, pick your custom Director mic & headset in the Dock, and bind a push-to-talk key in **Settings → Hotkeys → StudioCam Push-to-Talk**.

### 2. Build & Install the Android App

```bash
cd android-app
./gradlew testDebugUnitTest assembleRelease
adb install -r app/build/outputs/apk/release/app-release.apk
```

Open **StudioCam** on Android — it listens automatically on UDP `:47473` to discover your OBS PC on Wi-Fi, or tap `HUB:` / `PRO → Auto-Discover OBS PC` (or connect via USB ADB).

### 3. Build the iPhone (iOS) App

- **Via GitHub Actions (no Mac required):** Push changes or trigger **Build iOS App** (`macos-latest`) in Actions to download `StudioCam.app` and sideload-ready `StudioCam.ipa` (installable with AltStore / Sideloadly / Apple Configurator).
- **Locally on macOS:**
  ```bash
  brew install xcodegen
  cd ios-app && xcodegen generate && open StudioCam.xcodeproj
  ```

### 4. Use Any Browser (Chrome / Safari) Without Installing an App (`feat/browser-cam`)
Launch OBS Studio and look at **Browser URL** in **StudioCam Pro Console**:
- **On the same OBS PC**: open `http://localhost:47474` in Chrome or Firefox (`Open` button in Dock).
- **On iPhone Safari / Android Chrome / another PC**: scan the dock's **QR** code (or open `http://<OBS_LAN_IP>:47474` and enter the **Pairing PIN**), then click **`➕ Scene`** in OBS Dock.

Browsers only allow the camera on HTTPS, so each new device needs a one-time setup. The page shows the steps:
- **Android / computers**: accept the warning (`Advanced → Proceed`), or install the certificate to never see it again.
- **iPhone**: install the certificate and switch it on under `Settings → General → About → Certificate Trust Settings`.

The certificate is made on your PC and stays valid when its IP address changes.

---

## Network Ports & USB Transport

| Port / Transport | Protocol | Purpose |
| :--- | :--- | :--- |
| **TCP `47470`** | Binary (`'S','C'`) | H.264 / HEVC / MJPEG video NALs, 48 kHz cam PCM audio, `MetaFace` bounding boxes, USB intercom relay |
| **TCP / WS `47471`** | JSON / RFC-6455 | `hello`, `tally_state`, `roster_sync` (scenes + cameras), `cam_set`, `director_cue`, `cue_ack`, `obs_cmd` |
| **UDP `47472`** | Binary (`'S','I'`) | Isolated 48 kHz mono Opus walkie-talkie intercom audio |
| **UDP `47473`** | JSON Broadcast | Zero-config OBS LAN auto-discovery beacon (`STUDIOCAM_DISCOVER` / `hub_beacon`) |
| **TCP `47474` / `47475`** | HTTP/WS & HTTPS/WSS | Built-in Browser Camera web UI (`localhost:47474`, `https://<LAN_IP>:47475`) for Chrome & Safari |
| **USB** | `usbmuxd` / `adb` | Low-latency wired Android (`adb forward`) and iPhone (`libusbmuxd-2.0`) transport |

---

## Contributing & License

Contributions are welcome! See [CONTRIBUTING.md](CONTRIBUTING.md) for guidelines.
Licensed under the **GNU General Public License v2.0** — see [LICENSE](LICENSE) for details.

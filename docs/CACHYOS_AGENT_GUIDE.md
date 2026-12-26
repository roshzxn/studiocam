# StudioCam — CachyOS Linux Agent Setup, Build & Push Guide

This guide gives an AI coding agent (or developer) on **CachyOS Linux** exact instructions to clone **StudioCam**, install system dependencies, build and test the OBS Studio plugin and Android/protocol targets, deploy to devices, and push changes back to GitHub.

---

## 1. Install CachyOS (Arch) System Dependencies

```bash
sudo pacman -S --needed \
  git base-devel cmake ninja pkgconf \
  obs-studio qt6-base qt6-multimedia \
  ffmpeg opus libusbmuxd libimobiledevice \
  android-tools jdk17-openjdk python github-cli
```

Enable USB multiplexing if testing **iPhone USB** (`usbmuxd`):

```bash
sudo systemctl enable --now usbmuxd
```

*(Optional — only needed if building the Android APK locally instead of downloading it from GitHub Releases):*
Install Android SDK (`ANDROID_HOME`) via AUR (e.g., `paru -S android-sdk-cmdline-tools-latest android-platform android-sdk-build-tools`) or Android Studio, and export `ANDROID_HOME`.

---

## 2. Clone the Repository

```bash
mkdir -p ~/Projects && cd ~/Projects
git clone https://github.com/roshzxn/studiocam.git
cd studiocam
```

Check repo state before making edits:

```bash
git status -sb
git log -n 5 --oneline
```

---

## 3. Build, Test & Install the OBS Studio Plugin (`obs-plugin/`)

`obs-plugin/CMakeLists.txt` lists `Widgets` and `Network` in `find_package(Qt6 ...)` and falls back to `.deps/root` Debian paths for `QtMultimedia`. On **CachyOS / Arch Linux**, pass `/usr/include/qt6/QtMultimedia` via `CMAKE_CXX_FLAGS`:

```bash
cd ~/Projects/studiocam/obs-plugin
cmake -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_FLAGS="-I/usr/include/qt6 -I/usr/include/qt6/QtMultimedia"
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

Verify zero unresolved dynamic symbols in `build/studiocam-obs.so`:

```bash
ldd -r build/studiocam-obs.so | grep -E "not found|undefined symbol" || echo "OK: ZERO_MISSING_SYMBOLS"
```

Install the plugin to OBS Studio (`~/.config/obs-studio/plugins/studiocam-obs`):

```bash
./install.sh
```

Launch OBS Studio and open **Docks → StudioCam Pro Console**.

### OBS Architecture Rules (Do Not Break)
- **Video-Only OBS Source**: Keep `studiocam_obs` free of `OBS_SOURCE_AUDIO` (`obs-plugin/src/source/studiocam_source.cpp`, `obs-plugin/src/plugin_studiocam.cpp`) so phone/director audio never clutters OBS Studio's Audio Mixer.
- **Isolated Walkie-Talkie / IFB**: Director ↔ camera audio uses `UDP 47472` (and `PacketType::IntercomOpus` = `3` over TCP `47470` for USB `usbmuxd`), decoded/encoded in `obs-plugin/src/intercom/intercom_engine.cpp` using `QAudioSource` / `QAudioSink`.

---

## 4. Shared Protocol & Simulator Verification

Run C++ protocol tests and check Python simulator syntax cleanly from repo root:

```bash
cd ~/Projects/studiocam
g++ -std=c++17 -O2 -Wall -Wextra \
  -Ishared-protocol/include \
  shared-protocol/tests/test_proto.cpp \
  -o /tmp/test_proto
/tmp/test_proto
python3 -m py_compile shared-protocol/sim/mock_camera.py
```

---

## 5. Android App (`android-app/`) Build or Deploy

- **Build locally (requires `ANDROID_HOME`):**
  ```bash
  cd ~/Projects/studiocam/android-app
  chmod +x gradlew
  ./gradlew testDebugUnitTest assembleDebug assembleRelease
  ```
- **Install release APK to Android phone (USB or Wireless Debugging):**
  ```bash
  adb devices
  adb install -r ~/Projects/studiocam/android-app/app/build/outputs/apk/release/app-release.apk
  ```
- **Download prebuilt APK without Android SDK:**
  ```bash
  curl -L -o /tmp/StudioCam-android.apk \
    https://github.com/roshzxn/studiocam/releases/download/v1.0.0/StudioCam-android.apk
  adb install -r /tmp/StudioCam-android.apk
  ```

---

## 6. iOS App (`ios-app/`) Verification Policy on Linux

- `ios-app/` cannot be compiled locally on CachyOS Linux (requires Xcode on macOS).
- Any push touching `ios-app/**` or `.github/workflows/ios-build.yml` triggers **Build iOS App** (`macos-latest`, `xcodegen generate`, `xcodebuild ... build-for-testing`, `test-without-building`, and unsigned `.ipa` artifact upload).
- Do **not** claim iOS builds/tests passed unless GitHub Actions **Build iOS App** actually completed with `success`.

---

## 7. Git Identity, Authentication & Pushing Changes (`main`)

Configure Git identity on the CachyOS machine:

```bash
cd ~/Projects/studiocam
git config user.name "<Your Name>"
git config user.email "<your-email@example.com>"
```

Authenticate using GitHub CLI (never hardcode or commit PAT tokens into tracked files):

```bash
gh auth login
gh auth setup-git
```

Verify, stage, commit, and push cleanly:

```bash
cd ~/Projects/studiocam
git status -sb
git diff --stat
git add <changed-files>
git commit -m "<type>(<scope>): <concise summary>"
git pull --rebase origin main
git push origin main
```

After pushing, check CI workflow results:

```bash
gh run list --limit 5
```

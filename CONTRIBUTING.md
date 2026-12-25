# Contributing to StudioCam

Thanks for helping improve **StudioCam**!

## Development Checks

Run local verification before opening a Pull Request:

1. **OBS Plugin & Protocol Tests (`obs-plugin/`):**
   ```bash
   cd obs-plugin
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build -j
   ctest --test-dir build --output-on-failure
   ```
2. **Android App (`android-app/`):**
   ```bash
   cd android-app
   ./gradlew testDebugUnitTest assembleDebug
   ```
3. **Protocol Simulator Syntax (`shared-protocol/`):**
   ```bash
   python3 -m py_compile shared-protocol/sim/mock_camera.py
   ```
4. **iOS App (`ios-app/`):**
   Any PR touching `ios-app/` automatically triggers the `.github/workflows/ios-build.yml` macOS build check.

## Coding Guidelines
- Keep **Intercom audio** (`47472` UDP / USB relay) strictly isolated from `obs_source_output_audio` so Director instructions never enter broadcast mixes.
- Keep **UI changes inside OBS Dock** self-contained in Qt6 without requiring external companion servers or runtimes.

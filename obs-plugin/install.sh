#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REAL_HOME="$(getent passwd "${USER:-$(id -un)}" | cut -d: -f6 || echo "${HOME}")"
OBS_CFG_DIR="${OBS_CONFIG_DIR:-${REAL_HOME}/.config/obs-studio}"
PLUGIN_DIR="${OBS_CFG_DIR}/plugins/studiocam-obs"

if ! command -v cmake >/dev/null; then
    echo "cmake is not installed. See the one-time setup in README.md." >&2
    exit 1
fi

# Always build first, so 'git pull && ./install.sh' never installs an old plugin
cmake -S "${SCRIPT_DIR}" -B "${SCRIPT_DIR}/build" -DCMAKE_BUILD_TYPE=Release
cmake --build "${SCRIPT_DIR}/build" --target studiocam-obs -j"$(nproc)"

mkdir -p "${PLUGIN_DIR}/bin/64bit" "${PLUGIN_DIR}/data/effects"
# Swap the file in one step: overwriting it in place would crash an OBS that is running
cp "${SCRIPT_DIR}/build/studiocam-obs.so" "${PLUGIN_DIR}/bin/64bit/studiocam-obs.so.new"
mv -f "${PLUGIN_DIR}/bin/64bit/studiocam-obs.so.new" "${PLUGIN_DIR}/bin/64bit/studiocam-obs.so"
cp -r "${SCRIPT_DIR}/data/"* "${PLUGIN_DIR}/data/"

echo "Installed studiocam-obs to ${PLUGIN_DIR}. Restart OBS to use it."

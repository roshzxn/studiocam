#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REAL_HOME="$(getent passwd "${USER:-$(id -un)}" | cut -d: -f6 || echo "${HOME}")"
OBS_CFG_DIR="${OBS_CONFIG_DIR:-${REAL_HOME}/.config/obs-studio}"
PLUGIN_DIR="${OBS_CFG_DIR}/plugins/studiocam-obs"

mkdir -p "${PLUGIN_DIR}/bin/64bit" "${PLUGIN_DIR}/data/effects"
cp "${SCRIPT_DIR}/build/studiocam-obs.so" "${PLUGIN_DIR}/bin/64bit/studiocam-obs.so"
cp -r "${SCRIPT_DIR}/data/"* "${PLUGIN_DIR}/data/"

echo "Installed studiocam-obs to ${PLUGIN_DIR}"

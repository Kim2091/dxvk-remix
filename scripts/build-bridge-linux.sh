#!/usr/bin/env bash
# Cross-builds the bridge on Linux with clang-cl and lld-link: the x86 client (d3d9.dll, NvRemixLauncher32.exe) and
# the x64 server (NvRemixBridge.exe). The Linux counterpart of bridge/build_bridge.ps1; see also scripts/build-linux.sh
# for the runtime.
#
# Usage: scripts/build-bridge-linux.sh [-f release|debug|debugoptimized] [-j jobs] [-c] [-o out-dir]
#   -f  flavor, default release
#   -j  ninja job count, default the number of CPUs
#   -c  wipe the build dirs first
#   -o  where to collect the binaries, default bridge/_output/linux-<flavor>: d3d9.dll and NvRemixLauncher32.exe at
#       the top, NvRemixBridge.exe and bridge.conf under .trex/, as a game install lays them out
#
# Environment:
#   DXVK_XWIN_ROOT    an xwin splat with the x64 CRT and Windows SDK (the runtime's, see scripts/build-linux.sh)
#   DXVK_XWIN32_ROOT  an xwin splat made with --arch x86, for the client, default
#                     ${XDG_CACHE_HOME:-~/.cache}/xwin/dxvk-remix-x86:
#                       xwin --accept-license --arch x86 splat --output "$DXVK_XWIN32_ROOT"

set -euo pipefail

repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
bridge="${repo}/bridge"

flavor=release
jobs=$(nproc)
clean=false
out=
while getopts "f:j:co:" opt; do
  case "${opt}" in
    f) flavor=${OPTARG} ;;
    j) jobs=${OPTARG} ;;
    c) clean=true ;;
    o) out=${OPTARG} ;;
    *) sed -n '6,12p' "${BASH_SOURCE[0]}"; exit 2 ;;
  esac
done
out=${out:-${bridge}/_output/linux-${flavor}}

export DXVK_XWIN_ROOT="${DXVK_XWIN_ROOT:-${XDG_CACHE_HOME:-${HOME}/.cache}/xwin/dxvk-remix}"
export DXVK_XWIN32_ROOT="${DXVK_XWIN32_ROOT:-${XDG_CACHE_HOME:-${HOME}/.cache}/xwin/dxvk-remix-x86}"
for root in "${DXVK_XWIN_ROOT}:x86_64" "${DXVK_XWIN32_ROOT}:x86"; do
  dir=${root%:*}; arch=${root##*:}
  if [[ ! -d "${dir}/crt/lib/${arch}" || ! -d "${dir}/sdk/lib/um/${arch}" ]]; then
    echo "No ${arch} xwin CRT and Windows SDK files in ${dir}." >&2
    echo "Run 'xwin --accept-license --arch ${arch} splat --output ${dir}' once, which accepts Microsoft's license terms." >&2
    exit 1
  fi
done
for tool in clang-cl lld-link llvm-lib llvm-rc meson ninja python3; do
  command -v "${tool}" >/dev/null 2>&1 || { echo "'${tool}' is not on PATH." >&2; exit 1; }
done

cd "${bridge}"
for cfg in "_Comp32Clang${flavor}:build-win32-clang.txt" "_Comp64Clang${flavor}:build-win64-clang.txt"; do
  dir=${cfg%%:*}; cross=${cfg##*:}
  ${clean} && rm -rf "${dir}"
  if [[ ! -f "${dir}/build.ninja" ]]; then
    meson setup "${dir}" --cross-file "${cross}" --buildtype "${flavor}" --backend ninja
  fi
  ninja -C "${dir}" -j "${jobs}"
done

mkdir -p "${out}/.trex"
cp -f "_Comp32Clang${flavor}/src/client/d3d9.dll" "_Comp32Clang${flavor}/src/launcher/NvRemixLauncher32.exe" "${out}/"
cp -f "_Comp64Clang${flavor}/src/server/NvRemixBridge.exe" "${out}/.trex/"
# The client reads its settings from .trex\bridge.conf.
cp -f bridge.conf "${out}/.trex/" 2>/dev/null || true
echo "=== Bridge build OK: ${out} ==="
ls -l "${out}" "${out}/.trex"

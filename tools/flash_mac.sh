#!/bin/bash
# Finder entry point. Use only macOS tools until our private Python is ready.
set -euo pipefail
umask 077
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
cd "$(dirname "$0")"
if [[ "$(basename "$0")" == flash_mac.sh ]]; then cd ..; fi
case "${1:-}" in
  ''|--build-only) ;;
  *) echo 'Usage: AudOBD-Flasher.command [--build-only]' >&2; exit 2 ;;
esac
[[ $# -le 1 && -f tools/flasher.py && -f firmware/audobd/audobd.ino ]] || {
  echo 'Extract the entire AudOBD Touch ZIP, then open the flasher in that folder.' >&2
  exit 2
}
echo 'AudOBD Touch  •  DIY Flasher for Mac'
echo 'Leave the display unplugged. Preparing the build tools for this account…'
case "$(uname -m)" in
  arm64) arch=aarch64; sha=608715a9847420a9928bdf8d2fb8138b85fdd688880a5f957c25513160597255 ;;
  x86_64) arch=x86_64; sha=c6383b7e07bfda82bde259e716b1a66b57e794601bc883c4a60a14d5685fa995 ;;
  *) echo 'Use an Intel or Apple silicon Mac.' >&2; exit 2 ;;
esac
base="$HOME/Library/Caches/AudOBDFlasher"
runtime="$base/python-$sha"
mkdir -p "$base"
if [[ ! -x "$runtime/bin/python3" ]]; then
  echo 'Downloading Python 3.12…'
  stage=$(mktemp -d "$base/.runtime.XXXXXXXX")
  trap 'rm -rf -- "$stage"' EXIT
  url="https://github.com/astral-sh/python-build-standalone/releases/download/20261215/cpython-3.12.16%2B20261215-$arch-apple-darwin-install_only_stripped.tar.gz"
  curl -q --proto '=https' --proto-redir '=https' -fL --retry 3 --connect-timeout 20 --max-time 600 -# "$url" -o "$stage/runtime.tar.gz" || {
    echo 'Check your internet connection and open the flasher again.' >&2; exit 1
  }
  (cd "$stage" && echo "$sha  runtime.tar.gz" | shasum -a 256 -c -) || {
    echo 'Python download failed verification. Nothing was installed. Try again.' >&2; exit 1
  }
  tar -xf "$stage/runtime.tar.gz" -C "$stage"
  "$stage/python/bin/python3" -I -c 'import tomllib'
  # Another double-click may have finished downloading Python too.
  if [[ ! -x "$runtime/bin/python3" ]]; then
    [[ ! -d "$runtime" ]] || mv "$runtime" "$stage/incomplete"
    mv "$stage/python" "$runtime"
  fi
  rm -rf -- "$stage"
  trap - EXIT
fi
export PATH="$runtime/bin:$PATH"
exec "$runtime/bin/python3" -IB tools/flasher.py "$@"

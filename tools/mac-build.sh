#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
case "${1:-}" in
 18|27) ios=$1; shift ;;
 *) echo "usage: tools/mac-build.sh 18|27 [--model name] [--wifi-only|--bluetooth-only|--audio-only] [--module-only] [--service]" >&2; exit 2;;
esac
export PATH="/opt/homebrew/bin:$PATH"
export WIRELESS_TRIPLE="arm64e-apple-ios$ios.0"
mkdir -p out
wifi=yes bt=yes service=no
for arg in "$@"; do
  case $arg in
    --audio-only) bt=no; wifi=no ;;
    --wifi-only) bt=no ;;
    --bluetooth-only) wifi=no ;;
    --service) service=yes ;;
  esac
done
if [[ $bt == yes ]]; then
    python3 drivers/QcaBluetooth/tools/prepare-linux.py
fi
if [[ $wifi == yes ]]; then
    # The combined 22G100 image has a fixed executable segment budget.
    station_args=(drivers/Ath12kWifi "out/ath$ios")
    if [[ $ios == 18 && $bt == yes ]]; then
        station_args+=(--compact)
    fi
    python3 tools/build-ath12k-wifi.py "${station_args[@]}" >"out/ath$ios.log"
fi
python3 tools/build.py --ios "$ios" "$@"
if [[ $service == yes ]]; then
  if [[ $ios == 18 ]]; then
    python3 adapters/xnu-11417/build-supplicant.py --target ios
    python3 adapters/xnu-11417/service.py
  else
    python3 drivers/Ath12kWifi/tools/build-supplicant.py --target ios
  fi
fi

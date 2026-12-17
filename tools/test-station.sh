#!/usr/bin/env bash
# Run after drivers/Ath12kWifi's pinned dependencies have been fetched.
set -euo pipefail
cd "$(dirname "$0")/.."
station=drivers/Ath12kWifi
mkdir -p out
python3 "$station/tools/fetch-sources.py" --check
python3 tests/test_peer_lookup.py "$station/deps/linux/drivers/net/wireless/ath/ath12k/dp_peer.c"
for t in control-client control-endpoint locks buffers eapol wireless-events rx-rate; do
    python3 "$station/tools/test-$t.py"
done
python3 "$station/tools/build-supplicant.py" --target host
dir=$(mktemp -d out/station.XXXXXX)
python3 tests/test-v7-reconnect.py --driver "$station" --out "$dir/reconnect"

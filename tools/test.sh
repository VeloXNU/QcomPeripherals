#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p out drivers/Ath12kWifi/out
dir=$(mktemp -d out/tests.XXXXXX)
flags=(-Wall -Wextra -Werror -fsanitize=address,undefined -Iinclude)
for f in wireless/*/tests/*.c iokit/apple80211/tests/*.c tests/stress/test_service_probe.c; do
  clang -std=c11 "${flags[@]}" "$f" -o "$dir/test"
  "$dir/test"
done
clang -std=c11 "${flags[@]}" core/mhi/MhiBoot.c core/mhi/tests/mhi_boot_host.c -o "$dir/mhi"
"$dir/mhi"
for f in core/tests/*.cpp platform/qcom/test-rails.cpp; do
  clang++ -std=c++17 "${flags[@]}" "$f" -o "$dir/test"
  "$dir/test"
done
python3 drivers/Ath12kWifi/tools/test-control.py
python3 drivers/QcaBluetooth/tools/test-geni.py
python3 drivers/QcaBluetooth/tools/test-runtime.py
for le in "" "-DQW_PRODUCT_LE=1"; do
  clang++ -std=c++17 "${flags[@]}" $le tests/test_bt_product.cpp -o "$dir/product"
  "$dir/product"
done
python3 tests/test_channel_snapshot.py
python3 tests/test_station_stage.py
python3 tests/test_models.py
python3 tests/test_discovery.py
python3 tests/test_fps.py
python3 tests/test_bootargs_codec.py
python3 tests/test_peripheral_checkers.py
clang -std=c11 "${flags[@]}" thermal/tests/test_tsens.c -o "$dir/tsens"
"$dir/tsens"
clang -std=c11 "${flags[@]}" platform/qcom/power/QcomBattmgr.c power/tests/test_battmgr.c -o "$dir/battmgr"
"$dir/battmgr"
clang -std=c11 "${flags[@]}" -Iplatform/qcom/adsp -Iplatform/qcom/sensors platform/qcom/adsp/QcomQrtr.c platform/qcom/sensors/QcomSscClient.c sensors/tests/test_qrtr_ssc.c -o "$dir/qrtr_ssc"
"$dir/qrtr_ssc"
clang -std=c11 "${flags[@]}" haptics/tests/test_haptics.c -o "$dir/haptics"
"$dir/haptics"
clang++ -std=c++17 "${flags[@]}" -DQP_HAPTICS_NONE=1 -DQP_PERIPHERAL_SOC_SM8650=1 platform/qcom/PeripheralRegistryRuntime.cpp -x c++ - << 'EOF' -o "$dir/reg_rt"
#include "platform/qcom/PeripheralRegistryRuntime.h"
int main() {
    qp_registry_init_once();
    qp_registry_set(QP_KIND_THERMAL, QP_STATE_READY, 0, 42000);
    qp_registry_set(QP_KIND_BATTERY, QP_STATE_READY, 0, 80);
    qp_registry_log("host-test");
    return 0;
}
EOF
"$dir/reg_rt" | grep -q "QP_REGISTRY reason=host-test"
if grep -rn -i "sheng" include core audio power sensors thermal haptics display wireless biometrics iokit platform models 2>/dev/null; then
  echo "ERROR: unexpected legacy board identifier in self-developed code" >&2
  exit 1
fi
mkdir -p out
cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -Ibiometrics -Ithermal \
  biometrics/FingerprintCore.c biometrics/qcom/QcomUltrasonicFp.c thermal/QcomActiveFan.c tests/test_fingerprint.c \
  -o out/test_fingerprint
./out/test_fingerprint
tools/test-audio.sh

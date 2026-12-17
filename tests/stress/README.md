# Windows ↔ iOS 18 radio load

Use a private, trusted test LAN. Windows needs BLE peripheral support and Python
3.12 with winrt-Windows.Devices.Bluetooth.GenericAttributeProfile and
winrt-Windows.Storage.Streams plus their dependencies. Generate a fresh random
UUID per run with python -c "import uuid; print(uuid.uuid4())". It selects the
advertised test service and the HTTP path. It is visible over the air and
provides no authentication. Use synthetic data only.

1. On the Mac with a built out/service18-hci, run
   `python3 tests/stress/stage.py <windows-lan-ip> <uuid>`.
   Sync out/service18-load to the build tree. Normal images omit both jobs.
2. In a fresh lane with its kernel and metadata, run
   `python3 tools/package-service18.py --standard-hci --load-test` then
   `python3 tools/pack18.py <lane> --bluetooth --standard-hci --load-test`.
3. In Windows PowerShell run
   `python -u windows.py <windows-lan-ip> <uuid> --seconds 390 *> host.log`.
   Confirm STARTED. HTTP listens on the selected address at TCP 48761 for
   clients in the same /24. No disk files are served. GATT exposes one
   connectable read/write test characteristic. The host expires automatically.
4. Submit the temporary image through the regular shared bench with the five
   gesture script. Check recovery and compare artifacts with tools/fps.py.
   Run `python report.py host.log` after both clients finish. Keep logs private.

Two mobile processes report over HTTP about every three seconds. First 24 s
download 8 MiB blocks and verify each byte. Next 24 s use CoreBluetooth to
read 128 bytes and write 20 bytes with acknowledgement in a loop. Last 52 s
request both. Status traffic continues throughout. Rates exclude protocol
overhead. A successful third phase requires progress on both ends in each
of four 11 s windows. This measures sustained activity at sample resolution.
It cannot measure instantaneous RF airtime or prove long-term stability.

Stage 1 entered manager construction, 2 returned, 3 nil. Before a delegate
callback, 100 + 10 × authorization + state reports a snapshot refreshed every three seconds while the delegate is silent (up to 90 s). 10–15 are
manager state callbacks, 20 discovery, 21 connection, 22 service, 23 first
read, 24 acknowledged write. 31–36 mark errors or disconnect. An enabled
controller or a running advertiser alone cannot establish transfer.

In the single-run background client, an independent serial queue takes
these snapshots. Phase 13 appends six counters in order. They count probes
started, authorization calls returned, state reads returned, delegate queue
ticks, main queue ticks and state callback entries. Each probe schedules
one tick per queue before reading authorization. Sampling stops after a
callback or 31 attempts. A tick may arrive after a sample. Compare progress
across samples. A returned authorization query does not mean access was
granted. Legacy logs and foreground clients omit the six counters.
The reconnect report accepts either layout and keeps the transfer verdict
independent of these diagnostics.

### Round-trip verification

In either mode, Windows exits unsuccessfully for zero verified echoes or
any invalid exchange. Host success establishes receipt only. Run the
matching report for client acknowledgments and simultaneous progress.
A phase counts 148 bytes per sequence fully covered by all three counters
within the phase. Boundary reads or writes alone cannot satisfy a window.

Run windows.py with gatt_round.py beside it. Use a client built from the
same revision. A read returns the 4-byte little-endian sequence number,
108 ascending bytes and a random 16-byte token. The value remains stable
across ATT fragments. The client checks the number and payload then echoes
the number and token. Windows rejects skipped offsets, incomplete reads,
duplicate writes and stale tokens. The token is a test value, not a login
credential. Both Windows and the client must restart for a new session.

Run `python3 test_gatt_round.py`, `python3 test_report.py` and
`python3 test_echo.py` from this directory for offline checks. The last
one uses clang on Linux or macOS to exercise the production iOS encoder
against the Windows packet code. It does not exercise CoreBluetooth or RF.

### Foreground alternative

Open RadioLoad.xcodeproj on the development Mac. Select a development
team and a paired physical iPad. Install through Xcode, keep the app
visible, and let iOS handle consent. QW_HOST and QW_SESSION are optional
initial text fields. No rebuild is needed to change sessions. Restart
the Windows process with a fresh session for each run. Keep windows.py,
session_id.py and gatt_round.py together.

* For Bluetooth alone, run `python -u windows.py ble 00214908 --seconds 210`
  with a fresh eight-digit test label in place of the example. Enter
  exactly those digits (including initial zeros) on the tablet, then choose
  蓝牙读写. No HTTP listener, network address or Wi-Fi connection is needed.
  The number identifies a public service and is not a pairing secret.
  After up to 90 s waiting for access the app attempts 90 s of reads and
  acknowledged writes. Compare the final iOS count with Windows verified
  writes, reads, errors and disconnects. A last in-flight write can remain
  unacknowledged at cancellation. Zero writes is a failed transfer.
* For combined testing use the Windows LAN command above, enter its full
  UUID and IPv4 address, then choose Wi-Fi 与蓝牙联合测试. Run without the
  background clients. Bluetooth and local network waits are bounded to
  90 s each, followed by the 100 s run. Inspect report.py output.
  This foreground test cannot measure SpringBoard gestures.

For an unsigned compile check without a connected device run

```sh
xcodebuild -project RadioLoad.xcodeproj -scheme RadioLoad \
  -destination generic/platform=iOS CODE_SIGNING_ALLOWED=NO build
```

### Three power cycles with live Windows traffic

Use the same signed station and Bluetooth programs as the reconnect
baseline. On the Mac add `--reconnect --source <base> --output <new-tree>`
to stage.py. Use distinct directories. Copy the staged tree to the build
host, pass it via `--service-dir` to both packaging commands, and keep
`--standard-hci --load-test`. Generate the touch script on the build host
with `python3 tests/device/combined.py --reconnect-load`. Use the standard
bench and start windows.py before submitting. Allow time for startup in
addition to the 137-second load.

The Wi-Fi client checks en0 every 250 ms and starts a new interval when
a non-link-local IPv4 address reappears. It counts only fully validated
8 MiB blocks within an interval. A transfer interrupted by a deliberate
toggle can fail without corrupt data. The separate BLE client attempts
the same Windows service during the load. Each job uses its own clock.
The tablet sends cumulative counts to Windows, never the Wi-Fi key.

Run `python3 tests/stress/reconnect_report.py <windows-log>` for observed
progress in each interval. Interval rates exclude the unsampled edges.
The total includes all confirmed blocks and outage time. BLE telemetry
is reported separately and an unverified transfer exits nonzero.
For each link, two Windows timestamps at most five seconds apart must
show increased verified download counts. Inside that interval, two BLE
samples must show progress in reads, write acknowledgments and Windows
receipts. A final phase 14 sample is also required. This is a short
overlap check. Use the phased test for sustained simultaneous traffic.
Run `python3 tests/stress/check_cycles.py <artifact-folder>` for the
ordered power events, automatic re-associations and DHCP responses.
Use tools/fps.py against the same five-gesture baseline for frame timing.

For a regression involving a firmware station ID of zero, run
`python3 tests/stress/check_cycles.py <artifact-directory> --require-zero`.
It requires a unique explicit zero assignment between power-on and join
in at least one successful cycle and rejects lost peer-zero completions.
It does not infer an assignment from a completion warning. A passing
Windows report must independently confirm transfer on every link and BLE
round trips. To exercise lookup without hardware, run
`python3 tests/test_peer_lookup.py drivers/Ath12kWifi/deps/linux/drivers/net/wireless/ath/ath12k/dp_peer.c`
from the repository root after fetching pinned station sources.

### Isolate over-air visibility of the Windows test service

For a temporary iOS 18 full kernel build only, add
`--test-ble-service <uuid>` to the service build and reuse the same fresh
UUID in stage.py and windows.py. The default build excludes the parser.
The test counts complete legacy and extended LE Advertising Reports
that list this 128-bit UUID in AD type 0x06 or 0x07. An aggregate line
appears at the first complete report, first match and every 32 reports.
It stores no peripheral address or payload. Fragmented records are
counted separately and never reassembled. A match in a scan response
can lack the connectable bit.

A positive match proves the controller received a report containing the
label. It cannot establish a CoreBluetooth callback, successful connection,
pairing or application data exchange. No match can mean that the OS did
not request scan responses, advertising was not received, or the UUID
was absent from the visible records. Use the transfer counters separately.

Validate the archive with
`python3 tools/check-bluetooth.py <artifact> --require-le-property --require-test-service`
from the repository root. Counters are cumulative. The last printed
match count is a lower bound, not a sum of the ring and console copies.

### Discovery lifecycle test

On the build Mac, from tests/stress, run

```sh
xcrun --sdk macosx clang -Wall -Werror -Wno-unused-function -fobjc-arc \
  -framework Foundation -framework CoreBluetooth test_discovery.m -o ./test_discovery
./test_discovery
```

This test drives the real RadioLoad callbacks with a fake central and peer.
It opens no Bluetooth session. The delegate queue owns scan requests. Both
the foreground phase transition and the powered-on event ask the same
queue to start discovery. Losing power clears the old peer and allows a
new scan after power returns. A retired session ignores late state events.

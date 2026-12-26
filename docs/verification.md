# TN-Watch-1 Verification Record

**Verification date:** 2026-12-26
**Scope:** development baseline only — **not flight ready; no flight package exists**.
**Controlling rule:** host simulation and QEMU emulator results close only the
development requirements listed in [`../requirements/Trace.csv`](../requirements/Trace.csv).
They are never target-hardware, timing, security or flight evidence.

## 1. Result summary

| Area | Result | Highest evidence level |
|---|---|---|
| Host CTest, Debug build | **7/7 tests pass**, 883 check invocations, 0 failures | HOST |
| Host CTest, Release build | **7/7 tests pass** | HOST |
| Host CTest, Sanitized build (ASan + UBSan) | **7/7 tests pass** | HOST |
| Clang Static Analyzer, unique translation units | **29/29 clean**, 0 diagnostics | HOST |
| Controlled R-FOS manifest | **144/144 entries OK**; tree identical to controlled snapshot; `R-FOS/` unmodified | HOST |
| QEMU `emcraft-sf2` development boot self-test | **10/10 phases PASS**, 516 checks, 0 failures, 0 faults, 0 unexpected IRQs | EMU-DEV |
| Target build reproducibility | Two clean builds **byte-identical** (ELF and BIN) | EMU-DEV |
| Emulator boot reproducibility | **11/11 boots** (1 canonical + 10 fresh repeats) produced the identical 1,155-byte transcript | EMU-DEV |
| Overall requirements trace | 40 requirements: 19 HOST+EMU-DEV, 2 HOST, 2 EMU-DEV, **17 OPEN**; **40/40 flight closures OPEN** | — |

`EMU-DEV` means QEMU `emcraft-sf2` emulator development boot evidence only. It
is not KRYTEN-M3+ hardware evidence, not Dragonfly hardware evidence, not
calibrated timing evidence and not flight evidence.

## 2. Environment and tools

Executed on macOS arm64 (Apple Silicon), date 2026-12-26:

| Tool | Version |
|---|---|
| Apple Clang (host + static analyzer) | Apple clang version 21.0.0 (clang-2100.4.1.1) |
| arm-none-eabi-gcc (target/emulator image) | arm-none-eabi-gcc (GCC) 16.2.0 |
| GNU binutils (`objcopy`, `nm`, `size`, `readelf`) | 2.47.20260726 |
| QEMU (`qemu-system-arm`) | 11.2.0 |
| CMake | 4.5.2 |
| Ninja | 1.13.2 |
| Python | 3.9.6 |

The compiler toolchain is the locally available open-source toolchain; it is
not an approved or qualified flight toolchain.

## 3. Host verification (HOST)

### 3.1 Builds and tests

All three configurations compile the TN-Watch-1 mission modules and the
controlled R-FOS 0.2.0 core sources **in place** under
`-Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow -Wstrict-prototypes`
with C11 and no compiler extensions:

- host simulation port: `../R-FOS/ports/host/posix.c`;
- integration test `test_kernel_integration`: runs a 6-step mission scenario as
  a task on the unchanged R-FOS kernel with timer, wait/notify, heartbeat and
  metrics.

| CTest target | Debug | Release | Sanitized | Checks (Debug) |
|---|---|---|---|---|
| `test_fence` | PASS | PASS | PASS | 119 |
| `test_eps` | PASS | PASS | PASS | 107 |
| `test_sensors` | PASS | PASS | PASS | 59 |
| `test_payload` | PASS | PASS | PASS | 106 |
| `test_comm` | PASS | PASS | PASS | 219 |
| `test_supervisor` | PASS | PASS | PASS | 239 |
| `test_kernel_integration` | PASS | PASS | PASS | 34 |
| **Total** | **7/7** | **7/7** | **7/7** | **883** |

The sanitized configuration is compiled with
`-fsanitize=address,undefined -fno-omit-frame-pointer`; CTest was run with
`UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`.

### 3.2 Static analysis

`clang --analyze` with the project warning flags and `-DRF_INJECTION` was run
over 29 unique translation units:

- 7 mission-layer sources (`src/tnw_*.c`);
- 7 test programs plus `tests/test_util.c`;
- 5 C files of the `ports/sf2/` development port (`console.c`, `runtime.c`,
  `port.c`, `bsp.c`, `selftest.c`);
- 8 controlled R-FOS core C files plus `../R-FOS/ports/host/posix.c`.

Result: **29/29 clean, zero diagnostics** (analyzer output verified empty for
every unit). This is static analysis of development C code only.

### 3.3 Reproduction

```sh
cmake -S . -B build/host -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/host && ctest --test-dir build/host --output-on-failure

cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release && ctest --test-dir build/release --output-on-failure

cmake -S . -B build/sanitize -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build/sanitize
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
  ctest --test-dir build/sanitize --output-on-failure
```

## 4. QEMU SmartFusion2 development boot verification (EMU-DEV)

### 4.1 Image compiled and linked

`ports/sf2/build.sh` compiled **22 objects** (8 R-FOS core C files, 7 TN-Watch-1
mission C files, 5 SF2 port C files, 2 assembly files) with
`-mcpu=cortex-m3 -mthumb -O2` and strict warning-as-error flags, then linked
with `-nostdlib -T ports/sf2/sf2.ld` plus the toolchain `libgcc`. No R-FOS
source was modified. All symbols resolved (`nm -u` empty).

| Link result | Value |
|---|---|
| `text` | 43,900 bytes |
| `data` | 4 bytes |
| `bss` | 28,448 bytes |
| `dec` | 72,352 bytes |
| eNVM load image (`tnw-sf2.bin`) | 43,908 bytes (of 262,144 eNVM) |
| ELF file | 255,756 bytes |
| `.bss` end (`_ebss`) | `0x20006f28` |
| Initial MSP (`_estack`) | `0x20010000` |
| Headroom above `.bss` | 37,080 bytes (linker asserts ≥ 4,096) |

The memory map is the QEMU `emcraft-sf2` model only (256 KiB eNVM at `0x0`,
64 KiB eSRAM at `0x20000000`). Task stacks (4 × 2 KiB) and R-FOS pool are
static in `.bss`. Stack high-water usage was **not measured**. Debug paths in
the ELF are mapped relative to the source root (no host absolute path is
embedded).

### 4.2 Emulator facts and limits

QEMU 11.2.0 `-M emcraft-sf2` machine model (M2S010, ARM Cortex-M3), observed
through a monitor probe and recorded in the evidence bundle:

- 256 KiB eNVM at `0x00000000`; 64 KiB eSRAM at `0x20000000`;
- 16550-style `serial-mm` UART at `0x40000000` (LSR `+0x14`, THRE `0x20`,
  register shift 2);
- `armv7m_systick` modelled at 142 MHz; `mss-timer` at `0x40004000`;
- NVIC 97 external IRQ lines;
- **unimplemented-device stubs** for I²C, watchdog, CAN, GPIO, DMA, RTC and
  USB.

Consequences: no target clock tree, watchdog, CAN/I²C/SPI/RS-422 bus, GPIO,
DMA, storage, radio or sensor/payload/EPS hardware can be exercised or
validated on this machine model. SysTick is counted only; kernel time advances
cooperatively by one tick per observed SysTick IRQ. The tick reload
(`142 MHz / 1000 − 1`) is an uncalibrated emulator convenience, not a measured
timing value. There is no pre-emption, no PSP/MSP split, no MPU and no
stack-overflow trap.

### 4.3 Boot self-test result

Ten deterministic phases executed via `ports/sf2/selftest.c` over the polled
emulated UART. The canonical transcript (1,155 bytes) is:

| Phase | Coverage | Result |
|---|---|---|
| 1 | `.data` copy, `.bss` zeroing, memory helpers, CRC-32 check value | PASS |
| 2 | SysTick interrupt delivery, unexpected-IRQ counter | PASS |
| 3 | R-FOS two-task round-robin dispatch, yield, context switch `AaBbCc`, metrics, shutdown | PASS |
| 4 | Fence/arbiter faults, checkpoint encode/decode, 64-byte corruption sweep, peer replay/freshness/digest/health validation | PASS |
| 5 | EPS policy validation, nominal/stale/low/emergency, LCL latch and guarded reset | PASS |
| 6 | 22-channel sensor catalog, update/stale/fault/recovery, all-of/any-of gate | PASS |
| 7 | Payload permit gate, credits/limits, quarantine, expiry, purge, downlink release | PASS |
| 8 | Frame codec, every single-byte corruption, truncation/overflow, fail-closed command policy, replay and dev opt-in | PASS |
| 9 | Supervisor boot/safe/nominal/low-power/emergency/recovery, sensor/EPS/fence/peer failures, payload permit/inhibit | PASS |
| 10 | R-FOS task integration: six mission steps with timer, wait/notify, heartbeat, cooperative tick advance, fence/EPS/sensor/payload/comm path | PASS |

Summary line:

```
summary: phases=10 checks=516 failures=0 faults=0 unexpected_irqs=0 systick_irq=yes
BOOT SELFTEST PASS (TN-Watch-1 SF2/QEMU development scope only)
```

The runner (`ports/sf2/run-qemu.py`) requires the complete PASS marker line,
the summary tokens `failures=0`, `faults=0`, `unexpected_irqs=0`, and rejects
any failure marker (`BOOT SELFTEST FAIL`, `CHECK FAIL`, `[FAULT]`, `[FATAL]`,
a `phase … FAIL` line). It terminates QEMU after the marker is received.

### 4.4 Evidence artifacts and hashes

| Artifact | Bytes | SHA-256 |
|---|---|---|
| `tnw-sf2.elf` | 255,756 | `687cc106ab7746a984f241cafe158993b19bf57c5b5c5aae9dcc593788a5157a` |
| `tnw-sf2.bin` | 43,908 | `82aa1991f0d211c049e72bb1d9767e189e59dc71affa4d5930fe73a55295c2f4` |
| Canonical transcript `boot-serial.txt` | 1,155 | `1e55714693442481fae3da736982ba078695563864eb26ccca2050682065f740` |
| Development boot package zip (`2026-12-26`) | — | `389dbdf2a7f77b840aabbcb01e56e7022c2aa68ac19a71669b9d8676a84d9dd7` |
| R-FOS `releases/SHA256SUMS` manifest | — | `70ddb37c7ffb37c3eeb8f3d6e9dbaaab23f415b75956f5aa122a6e831267f6c7` |

Reproducibility checks executed by `ports/sf2/capture_evidence.py`:

- clean rebuilds into `build/sf2` and `build/sf2-repro` produced byte-identical
  ELF and BIN files;
- one canonical boot plus 10 fresh repeat boots (11 boots total) each produced
  the exact 1,155-byte transcript with SHA-256
  `1e55714693442481fae3da736982ba078695563864eb26ccca2050682065f740`;
- all 144 controlled R-FOS manifest entries verified OK (`shasum -a 256 -c`
  exit 0) and `R-FOS/` tree comparison against the controlled snapshot showed
  no differences before and after capture;
- `releases/SHA256SUMS` lists every file in the development release bundle and
  verifies with `shasum -a 256 -c releases/SHA256SUMS` from `TN-Watch-1/`.

Package: `releases/TN-Watch-1-sf2-qemu-dev-boot-2026-12-26.zip` (10 files,
314,700 uncompressed bytes) contains `SCOPE.txt`, `tnw-sf2.elf`, `tnw-sf2.bin`,
`boot-serial.txt`, `SHA256SUMS` and `evidence/` with `evidence.json`,
`build-info.txt`, `elf-info.txt`, `qemu-info.txt` and `repeat-runs.txt`.
`SCOPE.txt` explicitly states the image is a QEMU emulator-development boot
image, **not** a KRYTEN-M3+ or Dragonfly hardware BSP, **not** pre-emptive,
**not** calibrated timing evidence, **not** flight-ready and **not** a flight
deliverable, and closes no target or flight requirement.

Evidence directories:

- `releases/boot/sf2-qemu/`: canonical ELF, BIN, serial transcript, SHA256SUMS;
- `releases/evidence/2026-12-26-sf2-qemu/`: JSON summary, build/tool record,
  ELF section/symbol dump, QEMU model facts, repeat-run transcript hashes and
  the 10 individual run transcripts.

### 4.5 Reproduction

```sh
ports/sf2/build.sh build/sf2
python3 -B ports/sf2/run-qemu.py \
  --elf build/sf2/tnw-sf2.elf --log build/sf2/boot-serial.txt
python3 -B ports/sf2/capture_evidence.py --runs 10
shasum -a 256 -c releases/SHA256SUMS
(cd ../R-FOS && shasum -a 256 -c releases/SHA256SUMS)
```

`capture_evidence.py` uses fixed zip metadata and the build uses a debug-prefix
map, so rebuilding the same sources with the same toolchain reproduces the same
artifact digests.

## 5. Controlled R-FOS preservation check

Before and after all TN-Watch-1 work:

- `R-FOS/` was compared with the controlled R-FOS repository snapshot
  (`diff -rq`): **no differences**;
- all **144** entries in `R-FOS/releases/SHA256SUMS` verified `OK`;
- manifest SHA-256 remained
  `70ddb37c7ffb37c3eeb8f3d6e9dbaaab23f415b75956f5aa122a6e831267f6c7`;
- the prior R-FOS host and `dev-leon3-qemu` packages remain unchanged in that
  tree; they are not re-used as TN-Watch-1 target evidence.

## 6. What this verification does NOT establish

The following are **OPEN** and have no verification credit from the checks
above (see [`../requirements/Trace.csv`](../requirements/Trace.csv) and
[`scope-and-flight-blockers.md`](scope-and-flight-blockers.md)):

- execution on KRYTEN-M3+ or Dragonfly hardware, or any real board BSP, memory
  map, clock/reset tree, boot ROM or secure boot;
- timing budgets, interrupt latency, scheduler response, timer drift, WCET,
  stack high-water usage or pre-emptive scheduling behaviour;
- MPU isolation, privilege separation, stack-overflow detection, interrupt-safe
  kernel object proof or priority inheritance;
- CAN/UART/SPI/I²C/RS-422 peripheral drivers, bus ownership and sensor/data
  acquisition (QEMU I²C is unimplemented; no other target peripherals exist in
  the model);
- watchdog, inhibit, safe-state or EPS/PCDU/BMS/LCL hardware behaviour,
  including power-fail-safe persistent storage;
- dual-OBC arbitration, failover, split-brain prevention, peer link and
  persistent epochs on hardware;
- command authentication, key management, secure update, anti-rollback,
  session policy or any cryptographic assurance (no authenticator exists);
- mission CONOPS, thresholds, calibration, ICDs, payload storage/downlink,
  communications link budgets and operational procedures;
- radiation, thermal, EMC, vibration, component qualification, independent
  V&V, licence clearance, configuration approval and flight-readiness review.

Accordingly, **no flight package or flight-readiness claim is made**, and all
40 requirement rows carry `flight_closure = OPEN`.

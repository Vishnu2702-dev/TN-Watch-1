# TN-Watch-1 RTOS — Development Baseline

**Status: development baseline only — NOT flight ready; no flight package exists.**

This repository holds the TN-Watch-1 RTOS development work built around the
controlled R-FOS `0.2.0-host` kernel baseline. It provides hardware-independent
mission-layer policy/FDIR models, host tests, and a cooperative Cortex-M3
development boot for the **QEMU `emcraft-sf2` emulator model only**. It does not
claim target hardware execution, timing, redundancy, security, FDIR or flight
readiness. Hardware verification and flight closure require the authoritative
inputs listed in [docs/scope-and-flight-blockers.md](docs/scope-and-flight-blockers.md).

## Verified development results (2026-12-26)

| Check | Result | Evidence level |
|---|---|---|
| Host CTest — Debug, Release, Sanitized (ASan+UBSan) | **7/7 tests pass** in all three configurations; 883 check invocations in Debug | HOST |
| Clang Static Analyzer, 29 unique C translation units | **29/29 clean**, 0 diagnostics | HOST |
| Controlled R-FOS baseline | **144/144** `releases/SHA256SUMS` entries OK; tree identical to controlled snapshot; manifest SHA-256 `70ddb37c7ffb37c3eeb8f3d6e9dbaaab23f415b75956f5aa122a6e831267f6c7f` | HOST |
| QEMU `emcraft-sf2` development boot self-test | **10/10 phases PASS**, 516 checks, 0 failures, 0 faults, 0 unexpected IRQs, SysTick observed | EMU-DEV |
| Target build reproducibility | Two clean builds byte-identical (ELF and BIN) | EMU-DEV |
| Emulator boot reproducibility | **11/11 boots** (canonical + 10 fresh repeats) identical 1,155-byte transcript | EMU-DEV |
| Requirements trace | 40 requirements: 19 `HOST+EMU-DEV`, 2 `HOST`, 2 `EMU-DEV`, **17 `OPEN`**; **40/40 flight closures OPEN** | — |

`HOST` = host simulation using the controlled R-FOS POSIX port and C modules.
`EMU-DEV` = QEMU `emcraft-sf2` emulator development self-test only. **Neither
is target-hardware, timing, security or flight evidence.**

### Development boot artifact hashes

| Artifact | Bytes | SHA-256 |
|---|---|---|
| QEMU ELF `releases/boot/sf2-qemu/tnw-sf2.elf` | 255,756 | `687cc106ab7746a984f241cafe158993b19bf57c5b5c5aae9dcc593788a5157a` |
| QEMU BIN `releases/boot/sf2-qemu/tnw-sf2.bin` | 43,908 | `82aa1991f0d211c049e72bb1d9767e189e59dc71affa4d5930fe73a55295c2f4` |
| Boot transcript `releases/boot/sf2-qemu/boot-serial.txt` | 1,155 | `1e55714693442481fae3da736982ba078695563864eb26ccca2050682065f740` |
| Development package `releases/TN-Watch-1-sf2-qemu-dev-boot-2026-12-26.zip` | — | `389dbdf2a7f77b840aabbcb01e56e7022c2aa68ac19a71669b9d8676a84d9dd7` |

The zip contains `SCOPE.txt`, the ELF/BIN, canonical transcript, `SHA256SUMS`,
and `evidence/` records. `SCOPE.txt` states explicitly that it is a QEMU
emulator development boot package, not a KRYTEN-M3+ or Dragonfly hardware BSP,
not pre-emptive, not calibrated timing evidence, not flight-ready and not a
flight deliverable.

## What is in this repository

```
TN-Watch-1/
├── include/tnw/            Mission-layer public headers (7 modules + common types)
├── src/                    Mission-layer C11 modules (hardware-independent policy models)
├── tests/                  Host unit tests and R-FOS+mission integration test
├── ports/sf2/              QEMU emcraft-sf2 Cortex-M3 cooperative development port
├── requirements/
│   ├── SRS.md              Software requirements and verification status
│   └── Trace.csv           Machine trace: 40 requirements, all flight closures OPEN
├── docs/
│   ├── architecture.md     Architecture, boundaries and emulator-port details
│   ├── verification.md     Executed verification record and reproduction steps
│   └── scope-and-flight-blockers.md  Authoritative inputs still required
├── releases/               Development-scope boot artifacts, evidence, checksums
└── CMakeLists.txt          Host build (compiles ../R-FOS in place, unmodified)
```

The controlled R-FOS baseline lives outside this directory at `../R-FOS` and is
**never edited or copied-and-patched**. Prior R-FOS `0.2.0-host` and
`dev-leon3-qemu` deliverables remain untouched in that tree and are not reused
as TN-Watch-1 target evidence.

### Clone layout

Host and QEMU builds compile the controlled R-FOS baseline in place from a
sibling `../R-FOS` directory. In a fresh parent directory:

```sh
git clone https://github.com/Vishnu2702-dev/R-FOS-private.git R-FOS
git clone https://github.com/Vishnu2702-dev/TN-Watch-1.git TN-Watch-1
(cd R-FOS && shasum -a 256 -c releases/SHA256SUMS)
```

For reproducible releases, clone R-FOS at the commit whose
`releases/SHA256SUMS` manifest has SHA-256
`70ddb37c7ffb37c3eeb8f3d6e9dbaaab23f415b75956f5aa122a6e831267f6c7`.

## Mission-layer modules (development models)

All modules are caller-configured and contain no hardware access, bus drivers,
actuator writes or dynamic allocation. Test thresholds and catalogs are
synthetic development values, **not mission or hardware limits**.

| Module | Responsibility | Key limits / non-claims |
|---|---|---|
| `tnw_crc32` | CRC-32/ISO-HDLC for checkpoints and frames | Error detection only, **not authentication** |
| `tnw_fence` | Samples external arbiter model; authority/faults; 64-byte peer checkpoint codec, freshness/digest/health/sequence/high-water validation | Never self-grants; no arbiter wiring, peer link or persistence |
| `tnw_eps` | Validates caller policy and evaluates battery/MPPT/load/LCL sample into SAFE/LOW_POWER/NOMINAL/EMERGENCY candidates and LCL latch | Policy model only; no battery/PCDU/BMS/MPPT/LCL hardware |
| `tnw_sensors` | 22 logical channels; catalog validation, update/staleness/fault state, all-of/any-of health gate | No buses, calibration, fusion or voting |
| `tnw_payload` | Metadata-only descriptor credits/outstanding limits, acquisition/completion/CRC policy, quarantine, expiry, purge, downlink credit release | No image data, DMA, storage or PDHU interface |
| `tnw_comm` | Bounded canonical frame codec (max 84 bytes), fail-closed command acceptance default, sequence replay rejection | No cryptographic authentication, keys, session protocol or persistent anti-replay |
| `tnw_supervisor` | Integrates fence/EPS/sensors/peer checkpoint into fail-safe mode machine, payload permit and hazardous inhibit intents | Intents only; no hardware inhibit/safe-state path; never auto-upgrades to NOMINAL |

See [docs/architecture.md](docs/architecture.md) for data flow and details.

## Host build and tests (HOST evidence only)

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

Tests: `test_fence`, `test_eps`, `test_sensors`, `test_payload`, `test_comm`,
`test_supervisor`, and `test_kernel_integration` (6-step mission task on the
unchanged R-FOS core with the host POSIX simulation port).

## QEMU SmartFusion2 development boot (EMU-DEV evidence only)

Requires `arm-none-eabi-gcc`/binutils (tested 16.2.0 / binutils 2.47), QEMU
(test 11.2.0) and Python 3.

```sh
ports/sf2/build.sh build/sf2
python3 -B ports/sf2/run-qemu.py \
  --elf build/sf2/tnw-sf2.elf --log build/sf2/boot-serial.txt

# Rebuild twice, boot canonically + 10 repeats, regenerate evidence and zip:
python3 -B ports/sf2/capture_evidence.py --runs 10
shasum -a 256 -c releases/SHA256SUMS
(cd ../R-FOS && shasum -a 256 -c releases/SHA256SUMS)
```

The port is **cooperative only**: at most 4 tasks with static 2 KiB stacks, all
contexts on MSP, no PSP/MSP split, no pre-emption, no MPU, no stack-overflow
detection. SysTick only increments a counter; kernel time advances one tick per
observed IRQ in the boot/integration loop using an uncalibrated emulator reload
(142 MHz model clock). The QEMU `emcraft-sf2` machine model has unimplemented
stubs for I²C, watchdog, CAN, GPIO, DMA, RTC and USB, so none of those
peripherals or drivers can be validated here. Full details and non-claims:
[ports/sf2/README.md](ports/sf2/README.md).

## Requirements and flight closure

- Requirements: [requirements/SRS.md](requirements/SRS.md)
- Machine trace: [requirements/Trace.csv](requirements/Trace.csv)

Status counts (40 rows): `HOST+EMU-DEV` = 19, `HOST` = 2, `EMU-DEV` = 2,
`OPEN` = 17; **flight closure = OPEN for all 40 rows**. In particular the
following have no implementation or evidence: KRYTEN-M3+/Dragonfly BSPs,
pre-emption/MPU/timing, real buses and drivers, external fencing arbiter and
persistence, independent watchdogs/inhibits/safe states, EPS/PCDU/BMS/LCL
hardware, payload/PDHU, comms link/security (no authenticator exists),
dual-OBC failover, mission CONOPS/ICDs/limits, hardware qualification,
HIL/independent V&V and licence clearance.

## Scope warning and blockers

Read [docs/scope-and-flight-blockers.md](docs/scope-and-flight-blockers.md)
before making any use of this tree. The controlling rule is: **host simulation
and QEMU emulator results close only development requirements, never target,
timing, security or flight requirements.** No flight package is produced, and
none should be produced until authoritative board, toolchain, ICD, mission,
security, hardware, HIL and approval inputs are available and verified.

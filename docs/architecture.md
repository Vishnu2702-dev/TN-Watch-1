# TN-Watch-1 Architecture and Verification Boundary

**Status: development baseline only — not flight ready, not a flight deliverable.**

This document describes the software architecture that exists in this repository
and, just as importantly, what it is *not*. The controlling rule is that host
simulation and QEMU emulator results close only development requirements, never
target-hardware, timing, security or flight requirements. See
[`verification.md`](verification.md) for executed evidence,
[`scope-and-flight-blockers.md`](scope-and-flight-blockers.md) for the closure
blockers, and [`../requirements/SRS.md`](../requirements/SRS.md) with
[`../requirements/Trace.csv`](../requirements/Trace.csv) for the requirement
register.

## 1. Programme context and controlled baseline

TN-Watch-1 reuses the controlled **R-FOS `0.2.0-host`** kernel baseline
([`Vishnu2702-dev/R-FOS-private`](https://github.com/Vishnu2702-dev/R-FOS-private),
local sibling `../R-FOS`; including its `dev-leon3-qemu` development
increment, which is not used here). R-FOS files are compiled **in place**:

- nothing under `R-FOS/` is edited, copied-and-patched or regenerated;
- `R-FOS/releases/SHA256SUMS` (144 entries) is the integrity record and is
  verified before and after builds; its manifest digest is
  `70ddb37c7ffb37c3eeb8f3d6e9dbaaab23f415b75956f5aa122a6e831267f6c7f`;
- the earlier R-FOS host and LEON3/QEMU deliverables remain part of the
  controlled R-FOS tree and are not re-labelled as TN-Watch-1 target evidence.

R-FOS supplies the task/scheduler core (`kernel/`), fault record monitor
(`fdir/monitor.c`), bounded memory pool (`memory/pool.c`) and host HAL
(`hal/host.c`). Its public contract is `R-FOS/include/rfos.h`; TN-Watch-1 does
not change that API. For historical R-FOS scope and honesty rules see
`R-FOS/README.md`, `R-FOS/docs/Flight-Readiness-Assessment.md` and
`R-FOS/requirements/Trace.csv`.

## 2. Supplied hardware context (unverified planning data)

The hardware list supplied for TN-Watch-1 is **unverified planning data**, not
an approved hardware baseline. No board documents, ICDs, schematics, errata or
hardware access were available. The software models in this repository only
represent logical roles from that list:

| Element | Planning description | Status in this repository |
|---|---|---|
| Primary OBC | KRYTEN-M3+ SmartFusion2, ARM Cortex-M3, 4 GB Flash, radiation-tolerant memory, CAN/UART/SPI/I²C/RS-422, ~400 mW | No KRYTEN-M3+ BSP, memory map, clock/reset, board files or hardware |
| Backup OBC | Dragonfly Aerospace dual-core ARM Cortex-A9 with independent Cortex-M3 controller | No Dragonfly BSP, boot flow, shared-resource rules or cross-OBC link |
| Sensor suite | CubeStar star tracker, CubeSense fine-sun and Earth-horizon sensors, radiation-tolerant gyro/accelerometer, primary and backup magnetometers, GNSS, LWIR/VNIR/GNSS-R payload sensors and housekeeping channels (22 logical channels in the model) | Logical validation/staleness/health-gate model only; no buses, drivers, calibration or sampling |
| Payload instruments | LWIR 8–12 µm microbolometer, GNSS-R L1/L5 reflectometry receiver, compact VNIR hyperspectral spectrometer | Metadata-only descriptor/credit/quarantine policy model; no image path, DMA, storage or PDHU interface |
| EPS/power | MPPT, PCDU, BMS, latching current limiters (LCLs), switched loads, battery | Caller-configured policy evaluation model only; no telemetry acquisition, switching, LCL reset or independent protection |

Nothing in `include/tnw/*.h`, `src/tnw_*.c` or the development self-test is a
board memory map, a wiring definition, an actuator command interface, a mission
CONOPS or an approved limit. Every numerical threshold used in tests or the QEMU
self-test is a synthetic development value.

## 3. Software layers

```
┌──────────────────────────────────────────────────────────────────────────┐
│ Application / mission layer (development policy models)                  │
│  tnw_fence  tnw_eps  tnw_sensors  tnw_payload  tnw_comm  tnw_supervisor │
│  tnw_crc32                                                               │
└───────────────────────────────┬──────────────────────────────────────────┘
                                │ called only by test/integration/port glue
┌───────────────────────────────▼──────────────────────────────────────────┐
│ Controlled R-FOS 0.2.0 core (compiled in place, unmodified)              │
│  tasks, cooperative dispatch, timers, wait/notify, heartbeat monitors,   │
│  fault record store, bounded pool; port API port_*                        │
└───────────────┬──────────────────────────────────┬───────────────────────┘
                │                                  │
   Host POSIX simulation port             SF2/QEMU development port
   (R-FOS ports/host/posix.c,             (TN-Watch-1 ports/sf2/: MSP
    host verification only)                cooperative switch, SysTick count,
                                           polled UART, static linker map)
```

Design rules actually enforced by the code and builds:

- **Mission modules are hardware-independent** (`tnw_*` C11, standard integer
  types, no R-FOS headers, no CMSIS, no register access). They accept caller
  configuration and data structures and return status/output values.
- **No mission module drives hardware.** There are no actuator, switch, heater,
  bus, radio or watchdog write paths. `tnw_supervisor` outputs are intents
  (`load_mask`, `payload_permit`, `hazardous_inhibit`) for a future, approved
  hardware interface.
- **R-FOS is used as-is.** Host builds compile `../R-FOS` sources directly. The
  QEMU target build compiles the eight portable R-FOS core C files and omits the
  host POSIX port. R-FOS's `RF_INJECTION` build option is enabled in both
  development builds so fault-injection/observability test hooks are compiled;
  this is not a flight configuration.
- **Ports implement only the R-FOS port contract** (`port_begin`, `port_end`,
  `port_create`, `port_delete`, `port_enter`, `port_leave`) and are separate
  from mission logic.

## 4. Mission-layer responsibilities and fail-safe behaviour

All modules use the common status enum in `include/tnw/tnw_types.h`
(`TNW_OK`, `TNW_ERR_INVALID`, `TNW_ERR_STATE`, `TNW_ERR_STALE`, `TNW_ERR_RANGE`,
`TNW_ERR_BUSY`, `TNW_ERR_FULL`, `TNW_ERR_DENIED`, `TNW_ERR_CORRUPT`,
`TNW_ERR_UNSUPPORTED`). Invalid arguments and uninitialised contexts are
rejected; no module allocates memory dynamically.

### 4.1 CRC-32 (`tnw_crc32`)

Bitwise CRC-32/ISO-HDLC with check value `0xCBF43926` for `"123456789"`. Used
for checkpoint and frame integrity. It is **error detection only and is not
authentication**; no cryptographic primitives exist in this baseline.

### 4.2 Dual-OBC fencing and peer checkpoints (`tnw_fence`)

- Authority is external to the OBC: a future hardware arbiter owns mutually
  exclusive enable lines and a persistent monotonic epoch. The model only
  samples `tnw_arbiter_sample`.
- `tnw_fence_authority()` is true only for a sole local grant with valid
  readback and no latched fault. Ambiguous grants, missing readback, arbiter
  fault or epoch regression latch faults and deny authority. There is no
  self-grant path.
- Checkpoints are a fixed 64-byte canonical little-endian encoding (version,
  reserved zero fields, epoch, mode, command high-water mark, checkpoint
  sequence, capture time, 16-byte configuration digest, health flags, CRC-32).
  Decode validates magic/version/ranges/CRC and rejects corruption.
- Peer acceptance enforces expected epoch, configuration digest, caller
  `max_age` freshness, required health mask, strictly increasing checkpoint
  sequence and non-decreasing command high-water mark. Replay is rejected and
  removes peer-valid status; the last accepted baseline is retained for replay
  detection. Nothing in this module persists checkpoints; storage is volatile
  RAM only.

### 4.3 EPS policy model (`tnw_eps`)

`tnw_eps_policy` (caller-supplied thresholds, ages and candidate load masks)
is validated for zero ages, threshold ordering, positive current limits, valid
load bits and monotonic masks. `tnw_eps_evaluate()` consumes one caller-provided
sample and returns candidate masks and fault bits:

- invalid, stale/future-dated or out-of-range telemetry ⇒ `TNW_EPS_SAFE` with
  **all candidate load masks zero**;
- low battery/SOC/temperature ⇒ `TNW_EPS_LOW_POWER`;
- critical battery/SOC/temperature, over-voltage, charge/discharge
  over-current, EPS fault ⇒ `TNW_EPS_EMERGENCY`;
- MPPT loss is flagged without by itself overriding a healthy battery state;
  solar power saturates rather than wrapping;
- LCL trip bits are latched and remove affected loads from all masks. Clearing
  requires an explicit reset call **and** a fresh valid non-tripped sample;
  physical reset of any LCL is outside the model.

Output masks are cautious software candidates only. Independent EPS cutouts,
latching current limiters and battery protection hardware remain authoritative
and are absent.

### 4.4 Sensor-suite model (`tnw_sensors`)

`tnw_sensor_id` enumerates 22 logical channels from the supplied list (star
tracker, fine sun, Earth horizon, RT gyro/accel, primary/backup magnetometers,
GNSS, LWIR, GNSS-R, VNIR, UV dosimeter, solar irradiance, atmosphere, MEMS
gyro/accel, TID, thermal, battery, power telemetry, vibration, payload
feedback). A caller-owned `tnw_sensor_desc` catalog supplies axes (1–3), value
bounds and `max_age` per channel; zero `max_age`, inverted bounds or invalid
axis counts are rejected. Updates require monotonically increasing timestamps
per channel, validate active-axis values and mark invalid samples as `FAULT`.
`tnw_sensors_status()` reports UNKNOWN/OK/STALE/FAULT with exact `now >
sample_time + max_age` staleness and future timestamps correctly handled; a
fresh valid sample recovers a faulted channel. `tnw_sensors_check()` evaluates
an all-of mask plus up to eight any-of groups. No calibration, sensor fusion,
cross-axis plausibility, bus drivers or voting exist.

### 4.5 Payload descriptor manager (`tnw_payload`)

Metadata-only model for 16 descriptor slots, three instrument classes (LWIR,
GNSS-R, VNIR) and caller policy limits (`max_credits`, `max_outstanding`,
per-instrument `max_product_bytes`, `acquisition_timeout`). `submit` requires an
explicit supervisor `permitted` flag, rejects invalid instruments/requests,
returns the existing descriptor with `TNW_ERR_BUSY` for a duplicate active
request without consuming credit, and enforces credit/outstanding bounds.
`complete` accepts bounded completion metadata only (sequence, byte count, CRC
status, capture time), enforces strictly increasing per-instrument sequence and
bounded byte count, and quarantines inconsistent products while retaining their
credit. `expire` quarantines acquisitions older than the timeout, `purge`
releases quarantined credits, and `downlink_done` releases ready credits. There
is deliberately no image-byte pointer or copy API, no DMA, no storage and no
PDHU driver.

### 4.6 Communications codec and command accept policy (`tnw_comm`)

Bounded canonical frame: 16-byte header (magic `TNWF`, version, type, flags,
sequence, payload length ≤ 64, reserved), payload and CRC-32 trailer; 84 bytes
maximum encoded. Encode/decode reject invalid metadata, truncation, trailing
bytes, bad magic/version/reserved fields and corruption. `tnw_comm_accept_cmd`
is **fail-closed by default** (`allow_unauth_dev = false`); only an explicit
development opt-in accepts the caller-provided `authenticated` boolean. It
rejects non-command types, oversized/invalid frames and non-increasing
sequence numbers within a receive epoch (`tnw_rx_reset` clears epoch state in
RAM). No cryptographic authentication, key storage, session protocol or
persistent anti-replay exists — see OPEN requirement `TNW-COM-003`.

### 4.7 Supervisor / FDIR mode model (`tnw_supervisor`)

Integrates fence authority/faults, EPS outputs, sensor gate and optional peer
checkpoint validity into a mode machine:

- after init/self-test the mode auto-settles to `SAFE`; `NOMINAL` is **never
  auto-entered** and requires either the initial boot hand-off after self-test
  (from `SAFE`) or an explicit caller-authorised command (`authorized = true`,
  which the caller must have obtained from a real command path);
- `payload_permit` is true only in healthy `NOMINAL` mode with no active EPS
  fault, payload power allowed by the EPS mask and no latched payload LCL;
  `hazardous_inhibit` is asserted outside `NOMINAL`;
- critical conditions (latched fence fault, EPS emergency, self-test failure)
  enter latched `EMERGENCY`; recovery requires an authorised `RECOVERY` command
  plus fresh passing self-test and healthy inputs, then lands in `SAFE`;
- non-critical degradation (sensor gate failure, EPS low power, EPS stale, peer
  checkpoint loss when required, fence authority loss) downgrades to
  `SAFE`/`LOW_POWER`; upgrades always require an authorised command with fresh
  health.

The supervisor performs no command authentication itself and contains no
hardware safe-state or watchdog interface. Its mode outputs and masks are
software intents for future hardware integration.

## 5. R-FOS integration on the host (simulation only)

`tests/test_kernel_integration.c` runs a six-step mission scenario as an R-FOS
task using the unchanged controlled core compiled with the host POSIX simulation
port (`R-FOS/ports/host/posix.c`). It exercises task creation, priority
round-robin dispatch, task timer, wait/notify, heartbeat monitor and metrics
while driving fence grant, peer checkpoint, EPS evaluation, payload lifecycle,
supervisor mode transitions and telemetry frame round-trip. The companion
modules are unit-tested through `test_fence`, `test_eps`, `test_sensors`,
`test_payload`, `test_comm` and `test_supervisor`.

This is **host simulation only**: it does not measure target execution, does
not use hardware clocks or buses, and does not validate R-FOS timing, stacks or
interrupt behaviour on any flight processor.

## 6. QEMU SmartFusion2 development port (`ports/sf2/`)

The target-side development image is built for the QEMU `emcraft-sf2` machine
model (SmartFusion2 SOM, M2S010: Cortex-M3 with 256 KiB eNVM and 64 KiB eSRAM).
It exists to prove that the unchanged R-FOS core and mission-layer modules can
be compiled strictly, linked into a bare-metal Cortex-M3 image and executed
deterministically on an emulator. It is **not** a KRYTEN-M3+ BSP. Full detail
and non-claims are in [`../ports/sf2/README.md`](../ports/sf2/README.md).

Key design points:

- **Memory map (emulator model only):** eNVM at `0x00000000` (256 KiB; vector
  table, `.text`, `.data` load image), eSRAM at `0x20000000` (64 KiB; `.data`,
  `.bss`, task stacks, MSP). `startup.S` sets VTOR, copies `.data` from eNVM,
  zeroes `.bss` and calls `sf2_boot_main`. The linker asserts the eNVM image
  fits and that at least 4 KiB remains above `.bss` for the scheduler stack.
  Actual link result: `text` 43,900 B, `data` 4 B, `bss` 28,448 B, dec 72,352 B,
  BIN 43,908 B; `.bss` ends at `0x20006f28`, leaving 37,080 B to the initial
  MSP (`_estack = 0x20010000`). Stack high-water usage is **not measured**.
- **Console:** polled memory-mapped 16550-style UART at `0x40000000`
  (LSR `+0x14`, THRE bit `0x20`, register shift 2), as modelled by QEMU.
  `console.c` formats text; `runtime.c` supplies freestanding
  `memcpy/memset/memmove/memcmp` compiled with
  `-fno-tree-loop-distribute-patterns`.
- **Cooperative scheduler port (`port.c`, `context.S`):** `context.S` saves and
  restores `r4–r11, r12, lr/pc` on switches;
  - all contexts run in Thread mode on **MSP** — there is no PSP/MSP split;
  - at most **4 tasks**, each with a static **2 KiB** stack; R-FOS's bounded
    pool is static (`memory/pool.c`);
  - switching occurs only at explicit `port_enter`/`port_leave` boundaries
    driven by R-FOS's cooperative dispatcher; there is **no pre-emption**;
  - there is **no MPU isolation, no stack-overflow detection and no priority
    inheritance verification**; `TNW-PORT-002` and `TNW-TIME-001` remain OPEN.
- **SysTick:** `SysTick_Handler` only increments a volatile counter; it never
  advances kernel time or pre-empts a task. The boot/bring-up and integration
  code calls `rf_advance(1)` once per observed SysTick interrupt. The reload is
  derived from the QEMU model's reported 142 MHz clock for a nominal ~1 ms tick
  and is **uncalibrated**; no interrupt-latency, drift or WCET claim is made.
- **Fault reporting:** architectural fault handlers print fault registers over
  the emulated UART and spin; unexpected IRQs increment a counter. This is
  development diagnostics only, not FDIR or a safe-state mechanism.
- **Determinism:** the self-test prints fixed phase/check counts and summary
  tokens (no variable tick values), producing a canonical 1,155-byte transcript
  across repeated boots.

### Emulator-model facts observed

A QEMU 11.2.0 `emcraft-sf2` monitor probe (reference only) showed 256 KiB eNVM
at `0x0`, 64 KiB eSRAM at `0x20000000` (aliases noted in evidence), a 16550-style
`serial-mm` UART at `0x40000000`, `armv7m_systick` at 142 MHz, `mss-timer` at
`0x40004000`, and **unimplemented-device stubs** for I²C, watchdog, CAN, GPIO,
DMA, RTC and USB. Consequently none of those peripherals, watchdogs or buses
can be validated under this QEMU machine.

## 7. Self-test architecture on the development image

`ports/sf2/selftest.c` runs ten deterministic phases after `sf2_boot_main`
starts SysTick and prints a banner declaring its scope. Its static fixtures are
synthetic development data; checks execute the same mission modules used on the
host:

| Phase | Coverage |
|---|---|
| 1 | `.data` copy, `.bss` zeroing, freestanding memory helpers, CRC-32 check value |
| 2 | SysTick interrupt delivery and unexpected-IRQ counter |
| 3 | R-FOS init, two-task round-robin dispatch, `rf_yield`, context switch order `AaBbCc`, metrics, shutdown |
| 4 | Fence authority/readback/ambiguous/arbiter/epoch faults, checkpoint encode/decode, full 64-byte corruption sweep, peer freshness/digest/health/replay monotonicity |
| 5 | EPS policy validation and nominal/stale/low/critical/LCL latch/reset cases |
| 6 | 22-channel sensor catalog, update/stale/fault/recovery, all-of/any-of gate |
| 7 | Payload policy validation, permit gate, duplicate request, credit/outstanding limits, quarantine/expiry/purge/downlink |
| 8 | Frame encode/decode, all single-byte corruption positions, truncation/overflow, fail-closed command acceptance, replay/epoch and dev opt-in cases |
| 9 | Supervisor boot/safe/nominal/low-power/emergency/recovery transitions, sensor/EPS/fence/peer failures, payload permit/inhibit |
| 10 | R-FOS task integration: six-step mission run with task timer, wait/notify, heartbeat, cooperative tick advance, fence grant, peer checkpoint, EPS low-power/recovery, payload lifecycle, telemetry codec and metrics |

Result on this build: 10 phases, 516 checks, 0 failures, 0 faults, 0 unexpected
IRQs, SysTick observed. The transcript ends with
`BOOT SELFTEST PASS (TN-Watch-1 SF2/QEMU development scope only)`. Evidence and
repeatability details are in [`verification.md`](verification.md).

## 8. Security and fault-containment posture

Implemented development behaviours:

- fail-closed default command acceptance (`allow_unauth_dev = false`);
- fencing denies authority on ambiguity/readback/fault/epoch regression and
  never self-grants;
- supervisor never auto-upgrades to `NOMINAL` and latches `EMERGENCY` on
  critical faults;
- bounded frame/payload/checkpoint lengths and explicit status returns.

Not implemented / not verified (all OPEN in the trace):

- secure boot, firmware authentication/update, key storage/rotation, command
  authentication, session protocol, persistent anti-replay, least-privilege
  separation and anti-rollback;
- MPU memory protection, privilege separation, stack-overflow detection,
  watchdog servicing/interrupt architecture and pre-emptive isolation;
- independent hardware watchdogs, inhibits, safe-state outputs and EPS
  protection that act without OBC software;
- persistent power-fail-safe checkpoint/epoch/command-high-water storage;
- dual-OBC redundancy protocol, real peer link, authority handover and
  split-brain prevention on hardware;
- timing budgets, WCET, radiation/thermal/EMC/qualification and independent
  V&V or flight approval.

## 9. Target integration architecture still required

The following architecture elements cannot be invented from the supplied
hardware list and require authoritative inputs before implementation:
KRYTEN-M3+ and Dragonfly board memory/clock/reset/interrupt/boot/security maps;
bus ownership and arbitration; external fencing arbiter wiring, readback and
isolation; watchdog/inhibit/safe-state circuits; EPS/PCDU/BMS/MPPT and LCL
interfaces; sensor bus topologies and calibration; payload/PDHU/DMA/storage and
downlink ICDs; comms link budgets and cryptographic architecture; persistent
storage; mission CONOPS, modes, thresholds and safe limits; and approved
toolchain/qualification/HIL plans. These are enumerated in
[`scope-and-flight-blockers.md`](scope-and-flight-blockers.md).

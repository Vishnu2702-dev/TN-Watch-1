# Scope and Flight-Readiness Blockers

**Status: development baseline only — no flight-ready RTOS, no flight package.**

TN-Watch-1 software in this repository is a development baseline that proves
specific **host-simulation** and **QEMU emulator** behaviours. It deliberately
withholds any claim of target-hardware execution, timing, redundancy, security,
FDIR or flight readiness. Every requirement row in
[`../requirements/Trace.csv`](../requirements/Trace.csv) has
`flight_closure = OPEN`, including the development-verified rows.

## 1. What is delivered

| Deliverable | Scope | Evidence level |
|---|---|---|
| Mission-layer policy/model modules (`src/tnw_*.c`, `include/tnw/*.h`) | Caller-configured, hardware-independent policy/algorithm models; no hardware access or actuator driving | HOST tests + QEMU self-test |
| Host verification harness (`CMakeLists.txt`, `tests/`) | 7 CTest programs including R-FOS task integration on host POSIX simulation port | HOST |
| QEMU `emcraft-sf2` cooperative development boot (`ports/sf2/`) | Bare-metal Cortex-M3 image booting unchanged R-FOS core plus mission modules on the QEMU emulator model; 10-phase self-test | EMU-DEV |
| Dated development evidence package | `releases/TN-Watch-1-sf2-qemu-dev-boot-2026-12-26.zip` with scope statement, ELF/BIN, transcript, evidence JSON and checksums | EMU-DEV (development package, **not** flight) |
| Controlled R-FOS baseline | `../R-FOS` left untouched; 144/144 manifest entries verified | Controlled baseline preservation |

## 2. No flight deliverable exists

The only packaged artifact is explicitly marked as a **QEMU emulator
development boot** package. It is not a flight image, has no flight
configuration, and does not close any target or flight requirement. A flight
package must not be produced or represented as such until the blockers below
are resolved with authoritative inputs, target hardware verification and
approval.

## 3. Authoritative inputs and verification still required

| # | Blocker | Affected requirement IDs | Required authoritative input / closure evidence |
|---|---|---|---|
| 1 | **KRYTEN-M3+ board definition absent** | TNW-HW-001 | Exact board revision/BOM, schematics, SmartFusion2 TRM/errata, memory map, eNVM/eSRAM/Flash layout, clock/reset/power tree, boot ROM/security architecture, pin mux, timer/IRQ/WD timer maps, bus ownership, approved toolchain; then board bring-up and driver verification on hardware |
| 2 | **Dragonfly backup OBC definition absent** | TNW-HW-002, TNW-RED-002 | Exact board revision/BOM, schematics, dual ARM Cortex-A9 and independent Cortex-M3 architecture, shared memory/bus/peripheral rules, boot and clock/reset maps, inter-OBC link ICD, isolation boundary; hardware bring-up of both OBCs and cross-link |
| 3 | **External fencing and persistent state absent** | TNW-HW-003, TNW-FDIR-002 | Arbiter part/design or ICD, mutually exclusive enable wiring, readback path, isolation mechanism, persistent monotonic epoch store, command high-water and checkpoint storage on both OBCs; power-fail/rollback/corruption fault injection on hardware |
| 4 | **Independent watchdogs, inhibits and safe-state hardware absent** | TNW-FDIR-001 | Board watchdog architecture, reset/safe-state wiring, inhibits and load cutoffs that act without OBC software; hardware verification that watchdog, clock/power/software fault leads to a defined safe state; QEMU watchdog is an unimplemented-device stub |
| 5 | **EPS/PCDU/BMS/MPPT/LCL integration absent** | TNW-HW-004 | Approved EPS/PCDU/BMS/MPPT and LCL ICD, telemetry map/scaling/age, load switch topology, LCL trip/reset interface and feedback, independent battery protection specifications, safe limits, hardware fault injection; currently only caller-configured policy modelling |
| 6 | **Sensor suite buses and calibration absent** | TNW-HW-005 | Sensor models/ICDs, bus ownership and arbitration (CAN/UART/SPI/I²C/RS-422 as applicable), sampling schedule, calibration coefficients, range/plausibility limits, driver implementation and hardware data acquisition for all 22 logical channels |
| 7 | **Payload/PDHU interface absent** | TNW-HW-006 | Payload/PDHU interface ICD, image-buffer ownership and DMA rules, storage geometry, descriptor encoding, product-size limits per instrument, quarantine/purge implementation, instrument mode control and downlink policy; current model is metadata-only |
| 8 | **Communications link and security architecture absent** | TNW-HW-007, TNW-COM-003, TNW-SEC-001 | Approved RF/link ICD and budgets, framing/link-layer protocol, threat model, secure boot, secure update, key management and rotation, command authentication algorithm, session policy, least-privilege configuration, persistent anti-replay, anti-rollback; no authenticator or cryptographic code exists in this baseline |
| 9 | **Kernel hardening and timing absent** | TNW-PORT-002, TNW-TIME-001 | Approved pre-emption/interrupt architecture, MPU/privilege separation, stack-overflow protection, interrupt-safe kernel object proof, priority inheritance verification, stack high-water analysis, interrupt latency/scheduler response/timer drift/WCET measurements against approved timing budgets on target hardware. Current port is cooperative-only on MSP with no MPU and uncalibrated SysTick count-only time |
| 10 | **Mission CONOPS, ICDs and safe limits absent** | TNW-MIS-001 | Baselined mission CONOPS, modes, mode-transition authority, thresholds (battery/SOC/temperature/current/age), load priorities and masks, sensor catalogs/ranges, payload products/timeouts, command set and telemetry definitions; all test values are synthetic development data |
| 11 | **Dual-OBC redundancy and failover not verified** | TNW-RED-002 | Defined redundancy protocol, authority handover, split-brain prevention, peer checkpoint exchange persistence and recovery, tested end-to-end with both flight computers and the arbiter; only single-OBC abstract peer validation exists |
| 12 | **Hardware-in-the-loop, qualification and independent approval absent** | TNW-ENV-001, TNW-VV-001 | Hardware/HIL test benches, fault injection campaigns, independent V&V, radiation/thermal/EMC/vibration and component qualification, configuration control, licence clearance for tools/components, flight-readiness review and formal approval |

## 4. Current verification limits (specific non-claims)

- **Host tests** (7/7 CTest, Debug/Release/Sanitized) run on macOS with the
  controlled R-FOS host POSIX simulation port. They establish module logic,
  error paths and host integration behaviour only.
- **Static analysis** (29/29 TUs with Clang Static Analyzer) finds no
  diagnostics but is not a proof, coding-standard qualification or target
  compiler qualification.
- **QEMU `emcraft-sf2` self-test** (10/10 phases, 516 checks) executes on an
  emulator model with unimplemented stubs for I²C, watchdog, CAN, GPIO, DMA,
  RTC and USB. It uses a cooperative MSP context switch with at most 4 tasks
  and 2 KiB static task stacks, no pre-emption, no PSP/MSP split, no MPU and no
  stack-usage measurement. SysTick only increments a counter; kernel time is
  advanced by the boot loop once per observed IRQ. The tick reload is derived
  from the emulator's reported 142 MHz clock and is uncalibrated.
- **R-FOS baseline preservation** proves the controlled files are unchanged,
  not that the baseline is flight-qualified.
- **Synthetic values**: every voltage, temperature, SOC, current, age, timeout,
  product size, sensor range, gate mask and load mask used in tests or the
  emulator self-test is a synthetic development value, not a TN-Watch-1
  mission or hardware limit.
- **No flight credit**: no result in this repository closes a target-hardware,
  timing, security, redundancy, qualification or flight requirement.

## 5. Entry criteria before any flight claim

Before TN-Watch-1 can be assessed for flight use, at minimum the following must
be obtained and independently reviewed: the two OBC board packages and
approved toolchain; mission CONOPS and all subsystem ICDs; external arbiter,
watchdog/inhibit and EPS protection hardware definitions; sensor/payload/comms
interfaces; security architecture with authenticated command and secure boot
requirements; target BSP, hardened kernel/port, drivers and persistent stores;
hardware-in-the-loop test evidence including fault injection; timing, stack and
resource budgets verified on target; qualification and licence clearance; and
independent V&V and flight-readiness approval. Until then the honest status is
**development baseline, not flight ready, no flight package**.

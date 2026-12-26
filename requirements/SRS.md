# TN-Watch-1 Software Requirements and Verification Status

Status scope: **development baseline only — no flight readiness claim**.

This document records the software requirements for the TN-Watch-1 RTOS
activity and the verification status of each requirement. Status values are:

- `HOST` — verified by host-built unit/integration tests using the controlled
  R-FOS 0.2.0 POSIX simulation port and the TN-Watch-1 mission-layer C modules.
- `EMU-DEV` — verified only as a cooperative development boot self-test on the
  QEMU `emcraft-sf2` Cortex-M3 emulator model. This is emulator development
  evidence, not KRYTEN-M3+ hardware evidence, not calibrated timing evidence
  and not flight evidence.
- `HOST+EMU-DEV` — verified in both of the above development environments.
- `OPEN` — not verified; requires authoritative inputs, target hardware,
  qualified toolchain, integration or flight approval.

**No requirement in this document is closed for flight.** Every row has
`FlightClosure = OPEN` in `requirements/Trace.csv`. Development verification
of a policy model does not establish that the modelled thresholds, interfaces,
wiring, timing or mission behaviour match TN-Watch-1 hardware or CONOPS.

## 1. Baseline and preservation

| ID | Requirement | Verification | Status |
|---|---|---|---|
| TNW-BASE-001 | The controlled R-FOS 0.2.0 baseline under `R-FOS/` shall remain unmodified; its `releases/SHA256SUMS` manifest shall verify before and after TN-Watch-1 builds. | Manifest checksum verification (`shasum -a 256 -c`), tree comparison with the controlled repository snapshot. | HOST |

## 2. Mission-layer development model

These modules are hardware-independent, caller-configured policy/algorithm
models. Thresholds, limits, sensor catalogs, product sizes and policy masks
used in tests are synthetic development values and are **not** mission or
hardware limits.

| ID | Requirement | Verification | Status |
|---|---|---|---|
| TNW-CRC-001 | Provide CRC-32/ISO-HDLC for checkpoint and frame integrity checks; CRC shall be treated as error detection only, not authentication. | `test_fence` CRC-32 check value `0xCBF43926`; frame/checkpoint corruption tests; QEMU phase 1 and phase 4/8 corruption sweeps. | HOST+EMU-DEV |
| TNW-FENCE-001 | Fencing shall never self-grant authority; it shall sample the external arbiter, report authority only for a sole local grant with valid readback, and latch faults on ambiguous grant, readback failure, arbiter fault or epoch regression. | `test_fence`; QEMU phase 4. | HOST+EMU-DEV |
| TNW-FENCE-002 | Checkpoints shall use a bounded canonical 64-byte encoding with version, reserved-field, magic, range and CRC-32 validation; decode shall reject any single-byte corruption. | `test_fence` full byte-corruption sweep; QEMU phase 4 full 64-byte sweep. | HOST+EMU-DEV |
| TNW-FENCE-003 | Peer checkpoint acceptance shall enforce expected epoch, configuration digest, freshness within caller `max_age`, required health mask, monotonic checkpoint sequence and non-decreasing command high-water mark; replay shall fail and clear peer-valid. | `test_fence`; QEMU phase 4. | HOST+EMU-DEV |
| TNW-EPS-001 | EPS policy validation shall reject zero ages, inconsistent voltage/temperature/SOC thresholds, non-positive current limits, invalid load bits and non-monotonic load masks. | `test_eps`; QEMU phase 5. | HOST+EMU-DEV |
| TNW-EPS-002 | EPS evaluation shall report invalid, stale, future-dated or out-of-range telemetry as `SAFE` with zero candidate load masks; stale thresholds shall be checked exactly. | `test_eps`; QEMU phase 5 (nominal, stale boundary, range). | HOST+EMU-DEV |
| TNW-EPS-003 | EPS evaluation shall map low battery/SOC/temperature to `LOW_POWER`, critical battery/SOC/temperature, over-voltage, over-current, EPS fault to `EMERGENCY`; MPPT loss shall be flagged without overriding healthy battery state; solar power shall saturate. | `test_eps`; QEMU phase 5 (subset) and phase 9/10 via supervisor. | HOST+EMU-DEV |
| TNW-EPS-004 | LCL trip bits shall latch, remove affected loads from all candidate masks, persist across fresh good telemetry and clear only after an explicit reset request with a fresh valid non-tripped sample. | `test_eps`; QEMU phase 5. | HOST+EMU-DEV |
| TNW-SENS-001 | Sensor catalog shall cover the 22 logical channels in the supplied hardware list and validate axis counts (1–3), value bounds and non-zero max age at initialisation. | `test_sensors`; QEMU phase 6. | HOST+EMU-DEV |
| TNW-SENS-002 | Sensor updates shall reject non-increasing timestamps, flag out-of-range active-axis values and invalid samples as `FAULT`, and report `STALE` beyond the caller max age with exact boundary behaviour. | `test_sensors`; QEMU phase 6. | HOST+EMU-DEV |
| TNW-SENS-003 | Sensor health shall expose an OK-channel mask and gate checks combining an all-of mask with up to eight any-of groups; a fresh valid sample shall recover a faulted channel. | `test_sensors`; QEMU phase 6. | HOST+EMU-DEV |
| TNW-PAY-001 | Payload submission shall require an explicit supervisor permission flag, reject invalid instrument/request ids, return the existing descriptor for a duplicate active request without consuming credit, and enforce credit and outstanding limits. | `test_payload`; QEMU phase 7. | HOST+EMU-DEV |
| TNW-PAY-002 | Payload completion shall accept only bounded metadata (no image bytes), enforce monotonic per-instrument sequence, non-zero bounded byte count, CRC status and consistent capture time; invalid products shall be quarantined with credit retained. | `test_payload`; QEMU phase 7. | HOST+EMU-DEV |
| TNW-PAY-003 | Payload descriptors shall support timeout quarantine of expired acquisitions, explicit purge of quarantined descriptors, and credit release on downlink completion or purge. | `test_payload`; QEMU phase 7. | HOST+EMU-DEV |
| TNW-COM-001 | Command/telemetry/event frames shall use the bounded canonical layout (magic, version, type, flags, sequence, payload length ≤ 64, reserved zero, payload, CRC-32); encode/decode shall reject invalid metadata, truncation, trailing bytes and corruption. | `test_comm`; QEMU phase 8. | HOST+EMU-DEV |
| TNW-COM-002 | Command acceptance shall default to fail-closed for unauthenticated commands (`allow_unauth_dev = false`), allow explicit development opt-in, reject wrong type/version/oversized payloads and reject sequence replay within a receive epoch. | `test_comm`; QEMU phase 8. | HOST+EMU-DEV |
| TNW-COM-003 | Commands shall be cryptographically authenticated with managed keys, anti-replay persistence and authenticated session policy. | No authenticator exists in this development baseline. | OPEN |
| TNW-SUP-001 | Supervisor shall start in `BOOT`/`SAFE`, never auto-upgrade to `NOMINAL`, require explicit authorised commands for `SAFE`/`NOMINAL` transitions, and require recovery self-test gating from latched `EMERGENCY`. | `test_supervisor`; QEMU phase 9. | HOST+EMU-DEV |
| TNW-SUP-002 | Supervisor shall integrate fence authority/faults, EPS state, sensor gate and optional peer-checkpoint freshness; any critical condition shall enter latched `EMERGENCY`, non-critical degradation shall downgrade to `SAFE`/`LOW_POWER`, and outputs shall reflect candidate load masks and fault flags. | `test_supervisor`; QEMU phase 9. | HOST+EMU-DEV |
| TNW-SUP-003 | Supervisor shall issue `payload_permit` only in healthy authorised `NOMINAL` mode with no active EPS fault, payload power allowed by EPS and no latched payload LCL; `hazardous_inhibit` shall be asserted outside `NOMINAL`. | `test_supervisor`; QEMU phase 9/10. | HOST+EMU-DEV |

## 3. Kernel and port integration (development)

| ID | Requirement | Verification | Status |
|---|---|---|---|
| TNW-KERN-001 | Mission modules shall integrate with the unchanged R-FOS kernel primitives (tasks, round-robin priority dispatch, timers, wait/notify, heartbeat monitoring) in host simulation. | `test_kernel_integration` (6-step mission scenario on POSIX port). | HOST |
| TNW-KERN-002 | The unchanged R-FOS core and TN mission modules shall execute together as a cooperative task on the QEMU Cortex-M3 emulator model with SysTick-coupled time advance and no kernel FDIR trip. | QEMU phase 10; kernel dispatch in phase 3. | EMU-DEV |
| TNW-PORT-001 | A bare-metal Cortex-M3 development boot shall initialise `.data`/`.bss`, install a vector table, deliver SysTick interrupts, support cooperative context switching between static task stacks and report a deterministic 10-phase self-test over the emulated UART. | QEMU phases 1–10; reproducible ELF/transcript evidence. | EMU-DEV |
| TNW-PORT-002 | The kernel shall provide pre-emptive scheduling, MPU task isolation, stack-overflow detection, interrupt-safe kernel objects, priority inheritance verification on target and bounded WCET. | Not implemented: cooperative MSP context switch only; no MPU or pre-emption. | OPEN |

## 4. Target hardware, mission and flight closure (all OPEN)

| ID | Requirement | Verification | Status |
|---|---|---|---|
| TNW-HW-001 | Board support for the primary KRYTEN-M3+ SmartFusion2 OBC shall be implemented and verified against authoritative board revision, schematics, TRM/errata, memory/clock/reset/interrupt maps and approved toolchain. | No KRYTEN-M3+ board files, documents or hardware are available in this programme. | OPEN |
| TNW-HW-002 | Backup OBC support shall cover the Dragonfly dual-core ARM-A9 with independent Cortex-M3 controller, including secure bring-up, shared/independent resources and cross-OBC link. | No Dragonfly documentation, BSP or hardware access available. | OPEN |
| TNW-HW-003 | External fencing arbiter, mutual-exclusion wiring, readback path, isolation and persistent epoch storage shall be integrated and fault-injected on hardware. | Only abstract sampled-interface model exists; no arbiter hardware or ICD. | OPEN |
| TNW-HW-004 | EPS interface shall acquire real battery, MPPT, switched-load and LCL telemetry, command permitted loads and verify independent battery protection, PCDU/BMS cutouts and hardware current limiters. | No EPS/PCDU/BMS ICD, telemetry map, thresholds or hardware. | OPEN |
| TNW-HW-005 | Sensor-suite acquisition shall implement real buses and drivers for the 22 logical channels (CAN, UART, SPI, I²C, RS-422, analog as applicable) with approved timing and calibration. | No sensor ICDs, bus ownership map, drivers or hardware. | OPEN |
| TNW-HW-006 | Payload/PDHU interface shall implement descriptor exchange, image-buffer quarantine, downlink scheduling and instrument mode control against approved ICDs. | Only metadata-only descriptor model exists; no PDHU interface or image path. | OPEN |
| TNW-HW-007 | Communications interface and protocol shall be implemented within approved uplink/downlink budget, framing, link security and ground ICD. | CRC framing only; no link layer, budgets or authentication. | OPEN |
| TNW-FDIR-001 | Independent hardware watchdogs, inhibits, safe-state outputs and recovery paths shall be designed and verified to force safe states without OBC software cooperation. | No watchdog/inhibit hardware or board support; QEMU watchdog is an unimplemented stub. | OPEN |
| TNW-FDIR-002 | Persistent checkpoint, command high-water mark, epoch and configuration-digest storage shall be power-fail safe and protected against rollback/corruption on both OBCs. | Checkpoints exist only in volatile RAM; no persistent store or power-fail testing. | OPEN |
| TNW-TIME-001 | Timing budget, interrupt latency, scheduling response, timer drift and WCET shall be measured and bounded on target hardware. | SysTick is only counted and kernel time is advanced cooperatively; no timing evidence. | OPEN |
| TNW-SEC-001 | Secure boot, authenticated firmware update, key storage/rotation, command authentication, least-privilege configuration and anti-rollback shall be implemented and assessed. | Not implemented; no security architecture, keys or threat model approval. | OPEN |
| TNW-RED-002 | Dual-OBC redundancy protocol, authority handover, split-brain prevention and failover recovery shall be defined and tested end-to-end with both flight computers and the arbiter. | Only single-OBC development model and abstract peer checkpoint validation exist. | OPEN |
| TNW-ENV-001 | Radiation, thermal, EMC, vibration and component qualification shall be established for the selected hardware and software configuration. | Outside software development baseline; no hardware qualification evidence. | OPEN |
| TNW-MIS-001 | Mission CONOPS, modes, thresholds, load priorities, sensor catalogs, payload products, command set and ICDs shall be baselined and approved. | No mission ICDs or approved limits supplied; all development values are synthetic examples. | OPEN |
| TNW-VV-001 | Independent verification and validation, hardware-in-the-loop testing, configuration control, licence clearance and flight-readiness review shall approve any flight package. | No hardware/HIL access, independent V&V or flight approval exists. | OPEN |

## 5. Trace summary

See `requirements/Trace.csv` for the machine-readable trace. Counts are
summarised in `README.md` and `docs/verification.md`. The development status
of a row never changes its flight closure column: **all flight closures are
OPEN**.

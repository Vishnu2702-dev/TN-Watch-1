# TN-Watch-1 SmartFusion2 / QEMU Development Port

**Scope: QEMU `emcraft-sf2` emulator development boot only — not a KRYTEN-M3+
or Dragonfly BSP, not pre-emptive, not calibrated timing evidence, not
flight-ready, not a flight deliverable.**

This port exists to prove that the unchanged controlled R-FOS 0.2.0 core and
the TN-Watch-1 mission-layer policy models can be compiled with strict
warnings-as-errors for a bare-metal ARM Cortex-M3, linked into an image with a
static memory map, booted on the QEMU `emcraft-sf2` machine model, and driven
through a deterministic 10-phase self-test whose serial transcript is
reproducible across builds and boots. It intentionally does **not** claim any
KRYTEN-M3+ board mapping, clock tree, bus driver, watchdog, security or timing
behaviour.

## Machine model used

QEMU 11.2.0 `-M emcraft-sf2` (SmartFusion2 SOM kit, M2S010, Cortex-M3).
Facts observed from a QEMU monitor probe (reference only; also recorded in
`releases/evidence/2026-12-26-sf2-qemu/qemu-info.txt`):

| Resource | QEMU `emcraft-sf2` model |
|---|---|
| eNVM | 256 KiB at `0x00000000` (vector table, `.text`, `.data` load image) |
| eSRAM | 64 KiB at `0x20000000` (`.data`, `.bss`, task stacks, MSP) |
| Console UART | `serial-mm` 16550-style at `0x40000000`; LSR at `+0x14`, THRE bit `0x20`, register shift 2 |
| SysTick | ARMv7-M architectural timer (`0xE000E010..18`), QEMU reports 142 MHz clock |
| Other timers | `mss-timer` at `0x40004000` (not used by this port) |
| NVIC | 97 external IRQ lines |
| I²C, watchdog, CAN, GPIO, DMA, RTC, USB | QEMU unimplemented-device stubs — cannot be exercised |

These addresses are **not** a KRYTEN-M3+ flight memory map and must never be
reused as such.

## Files

| File | Purpose |
|---|---|
| `sf2.h` | QEMU register map, UART/SysTick/SCB definitions, shared prototypes |
| `sf2.ld` | Linker script for QEMU eNVM/eSRAM; copies `.data` from eNVM, checks eNVM fit and ≥4 KiB stack headroom |
| `startup.S` | Vector table (15 system + 97 external IRQs), VTOR setup, `.data` copy, `.bss` zero, call `sf2_boot_main`; fault/IRQ trampolines |
| `context.S` | `sf2_context_switch`: saves r4–r11, r12, lr on MSP, switches SP, restores and returns via pc |
| `port.c` | R-FOS cooperative port contract: ≤4 task slots, static 2 KiB stacks, initial Thumb frame, trampoline |
| `bsp.c` | QEMU board bring-up: starts SysTick, prints scope banner, runs self-test; SysTick handler only increments a counter; fault/fatal reporting |
| `console.c`, `runtime.c` | Polled UART output/formatting; freestanding memory helpers (no libc) |
| `selftest.c` | Deterministic 10-phase development self-test (516 checks) |
| `build.sh` | Reproducible freestanding build: compile 22 objects, link with `-nostdlib -T ports/sf2/sf2.ld -lgcc`, emit ELF/BIN, print hashes |
| `run-qemu.py` | Launch QEMU, capture serial output, enforce PASS marker/summary tokens and absence of failure markers, save optional log |
| `capture_evidence.py` | Clean double build, byte-identical check, R-FOS manifest check, canonical + 10 repeat boots, evidence JSON/text files, deterministic dated zip, release checksums |

Related files: `../../docs/architecture.md`, `../../docs/verification.md`,
`../../requirements/SRS.md`, `../../requirements/Trace.csv`.

## Build

Required tools: `arm-none-eabi-gcc` (tested 16.2.0) and binutils (`objcopy`,
`size`, `nm`, `readelf`), plus QEMU 11.2.0 and Python 3 for running/capturing.
`ARM_BIN` may point to a specific toolchain bin directory.

```sh
ports/sf2/build.sh build/sf2
```

The build uses:

- C flags: `-std=c11 -mcpu=cortex-m3 -mthumb -O2 -g -ffreestanding -fno-builtin
  -fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables
  -fno-tree-loop-distribute-patterns -Wall -Wextra -Wpedantic -Werror
  -Wconversion -Wshadow -Wstrict-prototypes -fdebug-prefix-map="<root>"=.
  -DRF_INJECTION -Iinclude -Iports/sf2 -I../R-FOS/include -I../R-FOS/kernel`;
- assembly flags: `-mcpu=cortex-m3 -mthumb -g -fdebug-prefix-map="<root>"=.`;
- link flags: `-mcpu=cortex-m3 -mthumb -nostdlib -T ports/sf2/sf2.ld
  -Wl,--build-id=none -Wl,--gc-sections`, plus the compiler's `libgcc`.

Compiled sources are the 8 R-FOS core C files (from `../R-FOS`, unmodified; the
host POSIX port is omitted), 7 `src/tnw_*.c` mission modules, 5 port C files
and 2 assembly files. `RF_INJECTION` enables R-FOS test/observability hooks and
is a development configuration only. The build fails if any symbol is
unresolved.

Current link result: `text` 43,900 B, `data` 4 B, `bss` 28,448 B, `dec` 72,352 B;
BIN 43,908 B (of 256 KiB eNVM); ELF 255,756 B; `_ebss = 0x20006f28`,
`_estack = 0x20010000`, leaving 37,080 B to MSP (linker requires ≥4,096 B).
Task stacks (4 × 2 KiB) and the R-FOS static pool are inside `.bss`. Stack
high-water usage is **not measured**. The ELF contains no host absolute path
in debug strings.

Reproducibility: two clean builds into different directories are byte-identical
(ELF SHA-256 `687cc106ab7746a984f241cafe158993b19bf57c5b5c5aae9dcc593788a5157a`,
BIN SHA-256 `82aa1991f0d211c049e72bb1d9767e189e59dc71affa4d5930fe73a55295c2f4`).

## Run

```sh
python3 -B ports/sf2/run-qemu.py \
  --elf build/sf2/tnw-sf2.elf --log build/sf2/boot-serial.txt
```

Or directly:

```sh
qemu-system-arm -M emcraft-sf2 -nographic -monitor none -serial stdio \
  -kernel build/sf2/tnw-sf2.elf
```

The image prints the self-test banner and ten phase results, then halts in a
loop; the runner terminates QEMU after observing the final PASS marker line and
verifying that the summary tokens `failures=0`, `faults=0`,
`unexpected_irqs=0` are present and no failure marker appears. Canonical
transcript: 1,155 bytes, SHA-256
`1e55714693442481fae3da736982ba078695563864eb26ccca2050682065f740`.

## Port contracts and limitations

- **Scheduling is cooperative.** The C `port.c` implements only the R-FOS port
  API (`port_begin`, `port_end`, `port_create`, `port_delete`, `port_enter`,
  `port_leave`). Context switches happen only when the R-FOS dispatcher calls
  `port_enter`/`port_leave`. There is no timer pre-emption.
- **Single MSP.** All boot, kernel, task and handler execution uses MSP;
  `context.S` manually saves/restores r4–r11, r12, lr/pc and switches MSP.
  There is no PSP/MSP separation and no hardware exception-return context
  switching.
- **Static limits.** At most 4 tasks, each with a static 2 KiB stack, plus the
  static R-FOS object pool. No dynamic allocation.
- **No memory protection.** No MPU, no privilege separation, no stack-overflow
  trap. The linker only guarantees a fixed minimum headroom above `.bss`; actual
  worst-case stack use is unverified.
- **SysTick does not schedule or advance kernel time.** `SysTick_Handler` only
  increments `sf2_systick_irqs`. The boot self-test advances R-FOS kernel time
  explicitly (`rf_advance(1)`) once per observed SysTick IRQ. The reload value
  (`SF2_EMULATED_CPU_HZ / 1000 - 1 = 141999`, based on QEMU's reported 142 MHz)
  gives a nominal ~1 ms emulator tick — it is uncalibrated and not a timing
  measurement.
- **Fault handling is diagnostic only.** `HardFault_Handler` etc. print fault
  registers over the emulated UART and spin; unexpected external IRQs increment
  a counter. This is not an FDIR or safe-state mechanism.
- **No target peripherals.** UART is polled QEMU `serial-mm` only. Watchdog,
  I²C, CAN, GPIO, DMA, RTC and USB are unavailable stubs in this machine model;
  no sensor/EPS/payload/comms hardware is accessed.
- **Self-test values are synthetic.** All policy thresholds, ranges, masks,
  sizes, times and catalogs in `selftest.c` are development examples, not
  mission or hardware limits.
- **R-FOS is unmodified.** `../R-FOS` is compiled in place; builds only write
  under `build/` or the specified output directory.

## Self-test phases (deterministic, 10 phases / 516 checks)

1. `.data`/`.bss` copy-zero probes, freestanding memory helpers, CRC-32 check
   value `0xCBF43926`.
2. SysTick interrupt delivery and unexpected-IRQ counter.
3. R-FOS init, two-task round-robin dispatch, `rf_yield`, context-switch order
   `AaBbCc`, metrics, shutdown.
4. Fencing authority/faults, peer checkpoint encode/decode, all 64 single-byte
   corruption positions, freshness/digest/health/replay monotonicity.
5. EPS policy validation, nominal/stale/low/emergency, LCL latch and guarded
   reset.
6. 22-channel sensor catalog, update/stale/fault/recovery, all-of/any-of gate.
7. Payload permit gate, credits/outstanding limits, duplicate request,
   quarantine/expiry/purge/downlink.
8. Frame codec, every single-byte corruption, truncation/overflow, fail-closed
   command policy, replay and explicit development opt-in.
9. Supervisor boot/safe/nominal/low-power/emergency/recovery, sensor/EPS/
   fence/peer degradation, payload permit and hazardous inhibit.
10. R-FOS task integration: six mission steps with task timer, wait/notify,
    heartbeat, cooperative time advance, fence/EPS/sensor/payload/comm path,
    metrics and shutdown.

Expected tail:

```
summary: phases=10 checks=516 failures=0 faults=0 unexpected_irqs=0 systick_irq=yes
BOOT SELFTEST PASS (TN-Watch-1 SF2/QEMU development scope only)
```

## Evidence capture

```sh
python3 -B ports/sf2/capture_evidence.py --runs 10
shasum -a 256 -c releases/SHA256SUMS
```

This performs two clean builds and requires identical ELF/BIN bytes, verifies
all 144 controlled R-FOS manifest entries, copies the canonical ELF/BIN and
transcript to `releases/boot/sf2-qemu/`, runs one canonical boot plus 10 fresh
repeat boots requiring identical transcripts (11 boots total), writes
`releases/evidence/2026-12-26-sf2-qemu/` (`evidence.json`, `build-info.txt`,
`elf-info.txt`, `qemu-info.txt`, `repeat-runs.txt`, `runs/run-01..10.txt`),
creates `releases/TN-Watch-1-sf2-qemu-dev-boot-2026-12-26.zip` with fixed zip
metadata and `SCOPE.txt`, and updates `releases/SHA256SUMS`.

Current development package zip SHA-256:
`389dbdf2a7f77b840aabbcb01e56e7022c2aa68ac19a71669b9d8676a84d9dd7` (10 files,
314,700 uncompressed bytes).

## What is still required for a target port

Authoritative KRYTEN-M3+ board revision/schematics/TRM/errata, memory/clock/
reset/IRQ maps, boot and secure-boot architecture, approved toolchain,
pre-emptive scheduling and MPU/stack-protection design, real peripheral drivers
(CAN/UART/SPI/I²C/RS-422), external watchdog/inhibit/safe-state integration,
independent EPS protection verification, dual-OBC arbiter and peer link,
persistent storage, timing/stack/WCET measurement on hardware, and independent
V&V/qualification/approval. See
[`../../docs/scope-and-flight-blockers.md`](../../docs/scope-and-flight-blockers.md).
No flight release exists.

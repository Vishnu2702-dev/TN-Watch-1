#!/usr/bin/env bash
# Reproducible build of the TN-Watch-1 SmartFusion2/QEMU Cortex-M3 development image.
#
# Scope: QEMU `emcraft-sf2` emulator model only.  Not a KRYTEN-M3+ hardware
# BSP, not a Dragonfly BSP, not pre-emptive, not calibrated and not a flight
# image.  The R-FOS 0.2.0 controlled baseline is compiled in place and is never
# modified by this script.
#
# Usage: ports/sf2/build.sh [output-dir]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"
RFOS_ROOT="${RFOS_ROOT:-$ROOT/../R-FOS}"
OUT="${1:-$ROOT/build/sf2}"

if [ -z "${ARM_BIN:-}" ]; then
  if command -v arm-none-eabi-gcc >/dev/null 2>&1; then
    ARM_BIN="$(dirname "$(command -v arm-none-eabi-gcc)")"
  else
    echo "error: arm-none-eabi-gcc not found; set ARM_BIN to the toolchain bin directory" >&2
    exit 1
  fi
fi

CC="$ARM_BIN/arm-none-eabi-gcc"
OBJCOPY="$ARM_BIN/arm-none-eabi-objcopy"
SIZE="$ARM_BIN/arm-none-eabi-size"
NM="$ARM_BIN/arm-none-eabi-nm"
READELF="$ARM_BIN/arm-none-eabi-readelf"
for tool in "$CC" "$OBJCOPY" "$SIZE" "$NM" "$READELF"; do
  if [ ! -x "$tool" ]; then
    echo "error: required tool not executable: $tool" >&2
    exit 1
  fi
done
for required in "$RFOS_ROOT/include/rfos.h" "$RFOS_ROOT/kernel/core.c" "$RFOS_ROOT/ports/host/posix.c"; do
  if [ ! -f "$required" ]; then
    echo "error: controlled R-FOS baseline missing: $required" >&2
    exit 1
  fi
done

# Unmodified controlled R-FOS core sources reused by path (host POSIX port is
# intentionally NOT compiled for the bare-metal target).
RFOS_CORE_SOURCES=(
  "$RFOS_ROOT/kernel/core.c"
  "$RFOS_ROOT/kernel/time.c"
  "$RFOS_ROOT/fdir/monitor.c"
  "$RFOS_ROOT/kernel/signal.c"
  "$RFOS_ROOT/kernel/sync.c"
  "$RFOS_ROOT/kernel/queue.c"
  "$RFOS_ROOT/memory/pool.c"
  "$RFOS_ROOT/hal/host.c"
)
TNW_SOURCES=(
  src/tnw_crc32.c
  src/tnw_fence.c
  src/tnw_eps.c
  src/tnw_sensors.c
  src/tnw_payload.c
  src/tnw_comm.c
  src/tnw_supervisor.c
)
PORT_C_SOURCES=(
  ports/sf2/console.c
  ports/sf2/runtime.c
  ports/sf2/port.c
  ports/sf2/bsp.c
  ports/sf2/selftest.c
)
PORT_S_SOURCES=(
  ports/sf2/startup.S
  ports/sf2/context.S
)

CFLAGS=(
  -std=c11 -mcpu=cortex-m3 -mthumb -O2 -g
  -ffreestanding -fno-builtin -fno-stack-protector
  -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-tree-loop-distribute-patterns
  -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow -Wstrict-prototypes
  -fdebug-prefix-map="$ROOT"=.
  -DRF_INJECTION
  -Iinclude -Iports/sf2 -I"$RFOS_ROOT/include" -I"$RFOS_ROOT/kernel"
)
ASFLAGS=(-mcpu=cortex-m3 -mthumb -g -fdebug-prefix-map="$ROOT"=.)
LDFLAGS=(
  -mcpu=cortex-m3 -mthumb -nostdlib
  -T ports/sf2/sf2.ld
  -Wl,--build-id=none
  -Wl,--gc-sections
  -Wl,-Map="$OUT/tnw-sf2.map"
)

rm -rf "$OUT"
mkdir -p "$OUT/obj"

echo "== TN-Watch-1 SmartFusion2/QEMU development build =="
echo "root:      $ROOT"
echo "r-fos:     $RFOS_ROOT (unmodified controlled baseline)"
echo "out:       $OUT"
"$CC" --version | head -n 1
"$OBJCOPY" --version | head -n 1

OBJECTS=()
index=0
for src in "${RFOS_CORE_SOURCES[@]}" "${TNW_SOURCES[@]}" "${PORT_C_SOURCES[@]}"; do
  index=$((index + 1))
  name="$(printf '%02d-%s' "$index" "$(basename "${src%.c}")")"
  obj="$OUT/obj/$name.o"
  echo "CC ${src#"$ROOT"/} -> obj/$name.o"
  "$CC" "${CFLAGS[@]}" -c "$src" -o "$obj"
  OBJECTS+=("$obj")
done
for src in "${PORT_S_SOURCES[@]}"; do
  index=$((index + 1))
  name="$(printf '%02d-%s' "$index" "$(basename "${src%.S}")")"
  obj="$OUT/obj/$name.o"
  echo "AS $src -> obj/$name.o"
  "$CC" "${ASFLAGS[@]}" -c "$src" -o "$obj"
  OBJECTS+=("$obj")
done

# libgcc provides compiler helpers (for example 64-bit division on Cortex-M3).
LIBGCC="$("$CC" -mcpu=cortex-m3 -mthumb -print-libgcc-file-name)"
echo "LD tnw-sf2.elf"
"$CC" "${LDFLAGS[@]}" "${OBJECTS[@]}" "$LIBGCC" -o "$OUT/tnw-sf2.elf"
"$OBJCOPY" -O binary "$OUT/tnw-sf2.elf" "$OUT/tnw-sf2.bin"

if [ -n "$("$NM" -u "$OUT/tnw-sf2.elf")" ]; then
  echo "error: unresolved symbols in tnw-sf2.elf:" >&2
  "$NM" -u "$OUT/tnw-sf2.elf" >&2
  exit 1
fi

"$SIZE" "$OUT/tnw-sf2.elf"
echo "ELF sha256: $(shasum -a 256 "$OUT/tnw-sf2.elf" | awk '{print $1}')"
echo "BIN sha256: $(shasum -a 256 "$OUT/tnw-sf2.bin" | awk '{print $1}')"

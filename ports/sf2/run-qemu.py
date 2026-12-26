#!/usr/bin/env python3
"""Boot the TN-Watch-1 SmartFusion2/QEMU development ELF and validate output.

Scope: QEMU emcraft-sf2 emulator model only.  This is not KRYTEN-M3+ hardware
verification and not flight evidence.  The image halts after its self-test;
the runner terminates QEMU once the final PASS marker line is complete.
"""
import argparse
import os
import pathlib
import selectors
import shutil
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
PASS_LINE = b"BOOT SELFTEST PASS (TN-Watch-1 SF2/QEMU development scope only)\n"
SUMMARY_TOKENS = (b"failures=0", b"faults=0", b"unexpected_irqs=0")
FAIL_TOKENS = (b"BOOT SELFTEST FAIL", b"CHECK FAIL", b"[FAULT]", b"[FATAL]")


def default_qemu():
    env = os.environ.get("QEMU")
    if env:
        return env
    for candidate in (shutil.which("qemu-system-arm"),
                      "/opt/homebrew/bin/qemu-system-arm",
                      "/usr/local/bin/qemu-system-arm"):
        if candidate and pathlib.Path(candidate).is_file():
            return candidate
    return "qemu-system-arm"


def has_failure_marker(output):
    if any(token in output for token in FAIL_TOKENS):
        return True
    for line in output.splitlines():
        if line.startswith(b"phase ") and line.endswith(b"FAIL"):
            return True
    return False


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--elf", default=str(ROOT / "build/sf2/tnw-sf2.elf"))
    parser.add_argument("--qemu", default=default_qemu())
    parser.add_argument("--timeout", type=float, default=10.0)
    parser.add_argument("--log", help="optional raw serial transcript output path")
    parser.add_argument("--quiet", action="store_true", help="do not echo serial output")
    args = parser.parse_args()

    elf = pathlib.Path(args.elf)
    if not elf.is_file():
        sys.exit("ELF not found: %s (run ports/sf2/build.sh first)" % elf)
    command = [
        args.qemu, "-M", "emcraft-sf2", "-nographic", "-monitor", "none",
        "-serial", "stdio", "-kernel", str(elf),
    ]
    started = time.monotonic()
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                               bufsize=0)
    selector = selectors.DefaultSelector()
    selector.register(process.stdout, selectors.EVENT_READ)
    selector.register(process.stderr, selectors.EVENT_READ)
    output = bytearray()
    errors = bytearray()
    deadline = started + args.timeout
    while True:
        if PASS_LINE in output or has_failure_marker(bytes(output)):
            break
        if process.poll() is not None:
            break
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            break
        events = selector.select(timeout=min(remaining, 0.2))
        for key, _ in events:
            chunk = os.read(key.fileobj.fileno(), 4096)
            if not chunk:
                try:
                    selector.unregister(key.fileobj)
                except Exception:
                    pass
                continue
            if key.fileobj is process.stdout:
                output.extend(chunk)
                if not args.quiet:
                    sys.stdout.buffer.write(chunk)
                    sys.stdout.buffer.flush()
            else:
                errors.extend(chunk)

    elapsed = time.monotonic() - started
    selector.close()
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=1.0)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=1.0)
    try:
        tail_out, tail_err = process.communicate(timeout=0.5)
        if tail_out:
            output.extend(tail_out)
        if tail_err:
            errors.extend(tail_err)
    except Exception:
        pass
    # Drop a trailing QEMU diagnostic if one was interleaved on stdout.
    text = bytes(output)
    marker = PASS_LINE
    if marker in text:
        text = text[:text.index(marker) + len(marker)]

    if args.log:
        log_path = pathlib.Path(args.log)
        log_path.parent.mkdir(parents=True, exist_ok=True)
        log_path.write_bytes(text)

    print("\n[runner] %.3fs %d serial bytes, qemu stderr %d bytes" %
          (elapsed, len(text), len(errors)))
    if marker not in text:
        print("[runner] FAIL: complete boot self-test PASS marker line not observed",
              file=sys.stderr)
        if errors:
            sys.stderr.buffer.write(bytes(errors))
        return 2
    if has_failure_marker(text):
        print("[runner] FAIL: failure marker present in transcript", file=sys.stderr)
        return 3
    for token in SUMMARY_TOKENS:
        if token not in text:
            print("[runner] FAIL: missing summary token %r" % token.decode(), file=sys.stderr)
            return 4
    print("[runner] PASS: 10-phase self-test observed (SF2/QEMU development scope only)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

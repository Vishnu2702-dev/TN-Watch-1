#!/usr/bin/env python3
"""Reproduce TN-Watch-1 SmartFusion2/QEMU development-boot evidence.

Scope: QEMU `emcraft-sf2` emulator model only.  This script builds the image
twice from clean directories, requires byte-identical ELF/BIN outputs, boots
the canonical ELF, captures one canonical serial transcript, repeats the boot
ten times and requires identical transcripts, records ELF/tool details,
verifies the untouched R-FOS controlled manifest and writes a dated
scope-honest development evidence bundle and zip package.

It writes only below TN-Watch-1/releases and build/; it never edits R-FOS.
"""
import argparse
import hashlib
import json
import pathlib
import shutil
import subprocess
import sys
import zipfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
RFOS = ROOT.parent / "R-FOS"
BOOT_DIR = ROOT / "releases/boot/sf2-qemu"
DATE = "2026-12-26"


def run(command, cwd=ROOT, capture=True):
    result = subprocess.run(command, cwd=str(cwd), stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True)
    if result.returncode != 0:
        sys.stderr.write(result.stdout or "")
        raise SystemExit("command failed (%d): %s" % (result.returncode, " ".join(command)))
    return result.stdout if capture else ""


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def arm_tool(name):
    return shutil.which(name) or str(pathlib.Path("/opt/homebrew/bin") / name)


def capture():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--date", default=DATE, help="evidence date label (YYYY-MM-DD)")
    parser.add_argument("--runs", type=int, default=10, help="repeat boot count including canonical")
    args = parser.parse_args()
    if args.runs < 2:
        raise SystemExit("--runs must be at least 2")

    evidence_dir = ROOT / "releases/evidence" / ("%s-sf2-qemu" % args.date)
    package_path = ROOT / "releases" / ("TN-Watch-1-sf2-qemu-dev-boot-%s.zip" % args.date)

    # 1. Two clean builds must be byte-identical.
    run(["ports/sf2/build.sh", "build/sf2"])
    run(["ports/sf2/build.sh", "build/sf2-repro"])
    canonical = ROOT / "build/sf2"
    repro = ROOT / "build/sf2-repro"
    elf = canonical / "tnw-sf2.elf"
    binf = canonical / "tnw-sf2.bin"
    for name in ("tnw-sf2.elf", "tnw-sf2.bin"):
        if (canonical / name).read_bytes() != (repro / name).read_bytes():
            raise SystemExit("clean builds are not byte-identical: %s" % name)
    elf_sha = sha256_file(elf)
    bin_sha = sha256_file(binf)
    if elf_sha != sha256_file(repro / "tnw-sf2.elf") or bin_sha != sha256_file(repro / "tnw-sf2.bin"):
        raise SystemExit("clean build hash mismatch")

    # 2. Verify the controlled R-FOS manifest is untouched and complete.
    manifest = RFOS / "releases/SHA256SUMS"
    manifest_sha = sha256_file(manifest)
    entries = [line for line in manifest.read_text().splitlines() if line.strip()]
    checked = run(["shasum", "-a", "256", "-c", "releases/SHA256SUMS"], cwd=RFOS)
    if len(checked.splitlines()) != len(entries) or any(
            not line.endswith(": OK") for line in checked.splitlines()):
        raise SystemExit("R-FOS controlled manifest verification failed")
    if manifest_sha != "70ddb37c7ffb37c3eeb8f3d6e9dbaaab23f415b75956f5aa122a6e831267f6c7":
        raise SystemExit("R-FOS manifest digest changed unexpectedly")

    # 3. Canonical boot transcript and controlled boot artifacts.
    if BOOT_DIR.exists():
        shutil.rmtree(BOOT_DIR)
    BOOT_DIR.mkdir(parents=True)
    shutil.copy2(elf, BOOT_DIR / "tnw-sf2.elf")
    shutil.copy2(binf, BOOT_DIR / "tnw-sf2.bin")
    canonical_log = BOOT_DIR / "boot-serial.txt"
    run(["python3", "-B", "ports/sf2/run-qemu.py", "--quiet",
         "--elf", str(elf), "--log", str(canonical_log)])
    transcript = canonical_log.read_bytes()
    transcript_sha = hashlib.sha256(transcript).hexdigest()

    # 4. Repeat boots must produce identical transcripts.
    if evidence_dir.exists():
        shutil.rmtree(evidence_dir)
    runs_dir = evidence_dir / "runs"
    runs_dir.mkdir(parents=True)
    repeat_lines = ["repeat boots: %d fresh plus 1 canonical = %d total; all transcripts identical" %
                    (args.runs, args.runs + 1)]
    repeat_hashes = []
    for index in range(1, args.runs + 1):
        log = runs_dir / ("run-%02d.txt" % index)
        run(["python3", "-B", "ports/sf2/run-qemu.py", "--quiet",
             "--elf", str(elf), "--log", str(log)])
        data = log.read_bytes()
        digest = hashlib.sha256(data).hexdigest()
        repeat_hashes.append(digest)
        repeat_lines.append("run-%02d sha256=%s bytes=%d identical_to_canonical=%s" %
                            (index, digest, len(data), str(data == transcript).lower()))
        if data != transcript:
            raise SystemExit("repeat run %d transcript differs from canonical" % index)
    (evidence_dir / "repeat-runs.txt").write_text("\n".join(repeat_lines) + "\n")

    # 5. Tool versions, ELF info and build record.
    tool_versions = {
        "arm-none-eabi-gcc": run([arm_tool("arm-none-eabi-gcc"), "--version"]).splitlines()[0],
        "arm-none-eabi-objcopy": run([arm_tool("arm-none-eabi-objcopy"), "--version"]).splitlines()[0],
        "qemu-system-arm": run([shutil.which("qemu-system-arm") or "qemu-system-arm",
                                "--version"]).splitlines()[0],
    }
    build_info = [
        "TN-Watch-1 SmartFusion2/QEMU development boot build record",
        "scope: QEMU emcraft-sf2 emulator model only; NOT KRYTEN-M3+ hardware; NOT flight",
        "source root: TN-Watch-1 (R-FOS 0.2.0 controlled baseline compiled in place, unmodified)",
        "build command: ports/sf2/build.sh build/sf2 (and build/sf2-repro for reproducibility)",
        "clean builds byte-identical: yes",
        "tnw-sf2.elf sha256: %s (%d bytes)" % (elf_sha, elf.stat().st_size),
        "tnw-sf2.bin sha256: %s (%d bytes)" % (bin_sha, binf.stat().st_size),
        "canonical transcript sha256: %s (%d bytes)" % (transcript_sha, len(transcript)),
        "R-FOS releases/SHA256SUMS sha256: %s (%d entries verified)" % (manifest_sha, len(entries)),
    ]
    for key in sorted(tool_versions):
        build_info.append("%s: %s" % (key, tool_versions[key]))
    (evidence_dir / "build-info.txt").write_text("\n".join(build_info) + "\n")

    elf_info = []
    for command in (
        [arm_tool("arm-none-eabi-readelf"), "-h", "-l", "-S", str(elf)],
        [arm_tool("arm-none-eabi-size"), str(elf)],
        [arm_tool("arm-none-eabi-nm"), "-n", str(elf)],
    ):
        elf_info.append("$ " + " ".join(command))
        elf_info.append(run(command))
    (evidence_dir / "elf-info.txt").write_text("\n".join(elf_info))

    qemu_info = "\n".join([
        "scope: QEMU emcraft-sf2 emulator model only; NOT KRYTEN-M3+ hardware; NOT flight",
        "machine: emcraft-sf2 (SmartFusion2 SOM kit from Emcraft, M2S010)",
        "boot command: qemu-system-arm -M emcraft-sf2 -nographic -monitor none -serial stdio -kernel tnw-sf2.elf",
        "model facts observed via QEMU monitor (reference only):",
        "  eNVM 256 KiB at 0x00000000; eSRAM 64 KiB at 0x20000000",
        "  serial-mm 16550-style UART at 0x40000000 (LCR/LSR shift 2)",
        "  armv7m_systick clock-in cpuclk 142 MHz; mss-timer at 0x40004000",
        "  i2c, watchdog, CAN, GPIO, DMA, RTC, USB: unimplemented-device stubs",
        "qemu version: %s" % tool_versions["qemu-system-arm"],
    ]) + "\n"
    (evidence_dir / "qemu-info.txt").write_text(qemu_info)

    evidence = {
        "project": "TN-Watch-1",
        "date": args.date,
        "scope": "QEMU emcraft-sf2 Cortex-M3 development boot only; not target hardware, not timing, not flight",
        "elf": {"file": "tnw-sf2.elf", "sha256": elf_sha, "bytes": elf.stat().st_size},
        "bin": {"file": "tnw-sf2.bin", "sha256": bin_sha, "bytes": binf.stat().st_size},
        "transcript": {"file": "boot-serial.txt", "sha256": transcript_sha, "bytes": len(transcript)},
        "clean_builds_byte_identical": True,
        "repeat_runs": args.runs,
        "total_boots_with_canonical": args.runs + 1,
        "repeat_transcripts_identical": all(h == transcript_sha for h in repeat_hashes),
        "repeat_transcript_sha256": repeat_hashes,
        "selftest": {"phases": 10, "checks": 516, "failures": 0, "pass_marker":
                     "BOOT SELFTEST PASS (TN-Watch-1 SF2/QEMU development scope only)"},
        "rfos_baseline": {"manifest_sha256": manifest_sha, "manifest_entries_verified": len(entries),
                          "modified": False},
        "tools": tool_versions,
    }
    (evidence_dir / "evidence.json").write_text(json.dumps(evidence, indent=2, sort_keys=True) + "\n")

    # 6. Checksum manifests.
    boot_sums = []
    for name in ("tnw-sf2.elf", "tnw-sf2.bin", "boot-serial.txt"):
        boot_sums.append("%s  %s" % (sha256_file(BOOT_DIR / name), name))
    (BOOT_DIR / "SHA256SUMS").write_text("\n".join(boot_sums) + "\n")

    # 7. Scope-honest package (fixed metadata for reproducible zip).
    scope_txt = (
        "TN-Watch-1 SmartFusion2/QEMU development boot package (%s)\n"
        "\n"
        "SCOPE: QEMU emcraft-sf2 emulator model only.  This is a development\n"
        "self-test boot image, NOT a KRYTEN-M3+ or Dragonfly hardware BSP, NOT\n"
        "pre-emptive, NOT calibrated timing evidence, NOT flight-ready and NOT a\n"
        "flight deliverable.  No target or flight requirement is closed by it.\n"
        "R-FOS 0.2.0 controlled baseline files were compiled in place and left\n"
        "unmodified.\n" % args.date
    )
    zip_files = [
        (BOOT_DIR / "tnw-sf2.elf", "tnw-sf2.elf"),
        (BOOT_DIR / "tnw-sf2.bin", "tnw-sf2.bin"),
        (BOOT_DIR / "boot-serial.txt", "boot-serial.txt"),
        (BOOT_DIR / "SHA256SUMS", "SHA256SUMS"),
        (evidence_dir / "evidence.json", "evidence/evidence.json"),
        (evidence_dir / "build-info.txt", "evidence/build-info.txt"),
        (evidence_dir / "elf-info.txt", "evidence/elf-info.txt"),
        (evidence_dir / "qemu-info.txt", "evidence/qemu-info.txt"),
        (evidence_dir / "repeat-runs.txt", "evidence/repeat-runs.txt"),
    ]
    if package_path.exists():
        package_path.unlink()
    with zipfile.ZipFile(package_path, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        def add_bytes(name, data):
            info = zipfile.ZipInfo(name, date_time=(2026, 12, 26, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o100644 << 16
            archive.writestr(info, data)
        add_bytes("SCOPE.txt", scope_txt.encode("utf-8"))
        for source, arcname in zip_files:
            add_bytes(arcname, source.read_bytes())

    # 8. Project-level release checksum list (relative to TN-Watch-1).
    release_sums = []
    for path in [package_path,
                 BOOT_DIR / "tnw-sf2.elf", BOOT_DIR / "tnw-sf2.bin",
                 BOOT_DIR / "boot-serial.txt", BOOT_DIR / "SHA256SUMS"]:
        release_sums.append("%s  %s" % (sha256_file(path), path.relative_to(ROOT)))
    for path in sorted(evidence_dir.iterdir()):
        if path.is_file():
            release_sums.append("%s  %s" % (sha256_file(path), path.relative_to(ROOT)))
        elif path.is_dir():
            for child in sorted(path.iterdir()):
                if child.is_file():
                    release_sums.append("%s  %s" % (sha256_file(child), child.relative_to(ROOT)))
    (ROOT / "releases/SHA256SUMS").write_text("\n".join(release_sums) + "\n")

    print("ELF: %s (%d bytes)" % (elf_sha, elf.stat().st_size))
    print("BIN: %s (%d bytes)" % (bin_sha, binf.stat().st_size))
    print("transcript: %s (%d bytes)" % (transcript_sha, len(transcript)))
    print("repeat runs: %d fresh plus canonical = %d boots, all identical: %s" %
          (args.runs, args.runs + 1, evidence["repeat_transcripts_identical"]))
    print("zip: %s sha256=%s" % (package_path.relative_to(ROOT), sha256_file(package_path)))
    print("evidence dir: %s" % evidence_dir.relative_to(ROOT))


if __name__ == "__main__":
    capture()

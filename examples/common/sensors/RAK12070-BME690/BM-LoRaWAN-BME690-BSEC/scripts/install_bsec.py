#!/usr/bin/env python3
"""
Install the proprietary Bosch BSEC3 SDK pieces needed by this project.

    python scripts/install_bsec.py /path/to/bsec_v3-3-0-1.zip            # all three MCUs
    python scripts/install_bsec.py /path/to/bsec_v3-3-0-1.zip --mcu rp2040
    python scripts/install_bsec.py /path/to/bsec_v3-3-0-1.zip --list     # every libalgobsec.a in the SDK
    python scripts/install_bsec.py <sdk> --mcu rp2040 --lib-entry release_bin/IAQ/bin/gcc/Cortex_M0+/libalgobsec.a

The headers and the 8 BME690 IAQ configuration blobs are the same for every MCU. Only the static
library depends on the CPU:

    --mcu       boards                       archive inside the SDK
    nrf52840    RAK4630, RAK3400             release_bin/IAQ/bin/gcc/Cortex_M4F/libalgobsec.a   (hard-float)
    esp32s3     RAK3112                      release_bin/IAQ/bin/esp/esp32_s3/libalgobsec.a
    rp2040      RAK11300                     release_bin/IAQ/bin/gcc/Cortex_M0+/libalgobsec.a   (soft-float)

Result (nothing here is committed to git, see .gitignore):
  bsec/lib/<mcu>/libalgobsec.a
  bsec/inc/bsec_*.h
  bsec/config/bme690/*.h
"""
import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
PROFILES = [f"bme690_iaq_{v}v_{p}s_{h}d" for v in (18, 33) for p in (3, 300) for h in (4, 28)]

# folder name == PlatformIO board "build.mcu" (scripts/bsec_link.py relies on that)
TARGETS = {
    "nrf52840": "release_bin/IAQ/bin/gcc/Cortex_M4F/libalgobsec.a",
    "esp32s3": "release_bin/IAQ/bin/esp/esp32_s3/libalgobsec.a",
    "rp2040": "release_bin/IAQ/bin/gcc/Cortex_M0+/libalgobsec.a",
}


class Source:
    """A zip file or an already extracted directory."""

    def __init__(self, path: Path):
        if path.is_dir():
            self._zip = None
            self._root = path
            self.names = sorted(p.relative_to(path).as_posix() for p in path.rglob("*") if p.is_file())
        else:
            self._zip = ZipFile(path)
            self.names = [n.replace("\\", "/") for n in self._zip.namelist()]
            self._raw = dict(zip(self.names, self._zip.namelist()))

    def read(self, name: str) -> bytes:
        if self._zip:
            return self._zip.read(self._raw[name])
        return (self._root / name).read_bytes()


def find_prefix(names):
    """Path prefix in front of 'release_bin/' (handles a zip with a top-level folder)."""
    for n in names:
        i = n.find("release_bin/IAQ/inc/bsec_interface.h")
        if i >= 0:
            return n[:i]
    sys.exit("This does not look like a BSEC3 SDK (release_bin/IAQ/inc/bsec_interface.h not found).")


def check_arm_abi(mcu: str, lib_bytes: bytes, tmp: Path):
    """Optional sanity check, needs arm-none-eabi-readelf on PATH."""
    if mcu == "esp32s3":
        return
    tool = shutil.which("arm-none-eabi-readelf")
    if not tool:
        return
    tmp.write_bytes(lib_bytes)
    try:
        out = subprocess.run([tool, "-A", str(tmp)], capture_output=True, text=True).stdout
    finally:
        tmp.unlink(missing_ok=True)
    hard = "Tag_ABI_VFP_args: VFP registers" in out
    if mcu == "nrf52840":
        print("  ABI check: hard-float, matches the nRF52840 build." if hard else
              "  WARNING: library is not hard-float; linking against the nRF52 core will fail.")
    elif mcu == "rp2040":
        print("  ABI check: soft-float (no FPU), matches the RP2040." if not hard else
              "  WARNING: library uses the FPU, the RP2040 has none.")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("sdk", type=Path, help="BSEC3 SDK zip or extracted directory")
    ap.add_argument("--mcu", choices=["all", *TARGETS], default="all", help="MCU library to install (default: all)")
    ap.add_argument("--list", action="store_true", help="list every libalgobsec.a in the SDK and exit")
    ap.add_argument("--lib-entry", help="path of libalgobsec.a inside the SDK (needs a single --mcu)")
    a = ap.parse_args()

    src = Source(a.sdk)
    prefix = find_prefix(src.names)

    if a.list:
        for n in src.names:
            if n.lower().endswith("libalgobsec.a") and "/iaq/" in n.lower():
                print(n[len(prefix):])
        return

    mcus = list(TARGETS) if a.mcu == "all" else [a.mcu]
    if a.lib_entry and len(mcus) != 1:
        sys.exit("--lib-entry needs a single --mcu.")

    # 1) static libraries, one per MCU
    missing = []
    for mcu in mcus:
        entry = prefix + (a.lib_entry or TARGETS[mcu])
        if entry not in src.names:
            print(f"{mcu:9s}: NOT FOUND in the SDK ({entry}). Use --list and --lib-entry.")
            missing.append(mcu)
            continue
        data = src.read(entry)
        if not data.startswith(b"!<arch>\n"):
            sys.exit(f"{entry} is not a static archive.")
        dest = ROOT / "bsec" / "lib" / mcu
        dest.mkdir(parents=True, exist_ok=True)
        (dest / "libalgobsec.a").write_bytes(data)
        print(f"{mcu:9s}: {entry[len(prefix):]}")
        check_arm_abi(mcu, data, dest / "_check.a")
    old = ROOT / "bsec" / "lib" / "libalgobsec.a"   # layout of the first version of this project
    if old.exists():
        old.unlink()
        print("removed old bsec/lib/libalgobsec.a (libraries now live in bsec/lib/<mcu>/)")

    # 2) headers, identical for every MCU
    targets = [ROOT / "bsec" / "inc"]
    wrapper_src = ROOT / "lib" / "Bsec3-ArduinoLibrary-Unofficial" / "src"
    if wrapper_src.is_dir():              # only if the wrapper library is part of this project
        targets.append(wrapper_src / "inc")
    for t in targets:
        t.mkdir(parents=True, exist_ok=True)
    for h in ("bsec_interface.h", "bsec_datatypes.h"):
        data = src.read(f"{prefix}release_bin/IAQ/inc/{h}")
        for t in targets:
            (t / h).write_bytes(data)
    print("headers  : bsec_interface.h, bsec_datatypes.h")

    # 3) configuration blobs, identical for every MCU
    cfg_dir = ROOT / "bsec" / "config" / "bme690"
    cfg_dir.mkdir(parents=True, exist_ok=True)
    for name in PROFILES:
        base = f"{prefix}release_bin/IAQ/config/bme690/{name}/bsec_iaq"
        text = src.read(base + ".c").decode()
        m = re.search(r"bsec_config_iaq\[(\d+)\]\s*=\s*\{([^}]+)\}", text)
        if not m:
            sys.exit(f"Cannot parse profile {name}")
        values = [int(v.strip()) for v in m[2].split(",") if v.strip()]
        csv = [int(v) for v in src.read(base + ".csv").decode().strip().split(",")]
        if len(values) != int(m[1]) or csv != [len(values), *values]:
            sys.exit(f"Profile size/CSV mismatch: {name}")
        (cfg_dir / f"{name}.h").write_text(
            "#pragma once\n// Bosch SDK data: installed locally, not for redistribution.\n"
            "#include <stdint.h>\n"
            "static const uint8_t bsec3_profile_data[] = {" + ",".join(map(str, values)) + "};\n"
        )
    print(f"profiles : {len(PROFILES)} BME690 IAQ blobs in bsec/config/bme690/")
    if missing:
        sys.exit(f"Missing libraries for: {', '.join(missing)}")
    print("Done. Build with:  pio run -e rak4630   (or rak3112, rak11300)")


if __name__ == "__main__":
    main()

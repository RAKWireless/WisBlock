# PlatformIO extra script: link the Bosch BSEC3 static library for the MCU of the selected board.
# Libraries are installed by scripts/install_bsec.py into bsec/lib/<mcu>/ where <mcu> is the board's
# "build.mcu" (nrf52840 = RAK4630/RAK3400, esp32s3 = RAK3112, rp2040 = RAK11300).
Import("env")  # noqa: F821  (provided by PlatformIO/SCons)
import sys
from pathlib import Path
from SCons.Script import COMMAND_LINE_TARGETS  # noqa: F821

project = Path(env.subst("$PROJECT_DIR"))  # noqa: F821
mcu = env.BoardConfig().get("build.mcu", "")  # noqa: F821
libdir = project / "bsec" / "lib" / mcu

if not any(t in COMMAND_LINE_TARGETS for t in ("clean", "cleanall")):
    if not (libdir / "libalgobsec.a").exists():
        sys.stderr.write(
            f"\n*** BSEC3 library for '{mcu}' not found: {libdir / 'libalgobsec.a'}\n"
            f"    Run once:  python scripts/install_bsec.py <path-to>/bsec_v3-3-0-1.zip --mcu {mcu}\n\n"
        )
        env.Exit(1)  # noqa: F821

env.Append(LIBPATH=[str(libdir)], LIBS=["algobsec"])  # noqa: F821

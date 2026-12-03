import shutil
import subprocess
from pathlib import Path

Import("env")


def copy_zephyr_bin(source, target, env):
    build_dir = Path(env.subst("$BUILD_DIR"))
    objcopy = shutil.which(env.subst("$OBJCOPY"))
    if not objcopy:
        objcopy = env.WhereIs(env.subst("$OBJCOPY"))
    if not objcopy:
        raise RuntimeError("ARM objcopy executable was not found")

    elf_file = build_dir / "firmware.elf"
    zephyr_bin = build_dir / "zephyr" / "zephyr.bin"
    zephyr_bin.parent.mkdir(parents=True, exist_ok=True)

    subprocess.run(
        [
            objcopy,
            "--gap-fill",
            "0xFF",
            "--output-target=binary",
            "--remove-section=.comment",
            "--remove-section=COMMON",
            str(elf_file),
            str(zephyr_bin),
        ],
        check=True,
    )

    if not zephyr_bin.is_file():
        raise RuntimeError("Zephyr BIN artifact was not generated: {}".format(zephyr_bin))

    print("Zephyr BIN generated at: {}".format(zephyr_bin))

env.AddPostAction("$BUILD_DIR/${PROGNAME}.hex", copy_zephyr_bin)

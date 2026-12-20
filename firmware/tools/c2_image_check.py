# Fail the ESP32-C2 link if the app image would be rejected by the SDC2
# bootloader. The absolute field check always runs. A 1.0.6 image next to
# the usual flash-binaries worktree is compared too when it is present.
Import("env")

import subprocess
import sys
from pathlib import Path


def _check(source, target, env):
    root = Path(env.subst("$PROJECT_DIR"))
    script = root / "tools" / "check_c2_image.py"
    image = Path(str(target[0]))
    done = subprocess.run([sys.executable, str(script), str(image)])
    if done.returncode != 0:
        env.Exit(1)


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", _check)

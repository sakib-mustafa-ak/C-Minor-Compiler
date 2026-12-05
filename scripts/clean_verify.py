"""Verify an allowlisted fresh compiler copy without network services."""

from pathlib import Path
import os
import subprocess
import tempfile

from stage_release import copy_release

PROBE = """
import errno
import socket
try:
    socket.socket()
except PermissionError as error:
    assert error.errno == errno.EPERM
    print("Network probe: socket() denied with EPERM")
else:
    raise SystemExit("Network filter failed")
"""


def main():
    with tempfile.TemporaryDirectory(prefix="cminor-clean-") as directory:
        root = Path(directory)
        checkout = root / "source"
        paths = copy_release(checkout, source_only=True)
        home = root / "home"
        home.mkdir()
        environment = {
            "PATH": "/usr/bin:/bin", "HOME": str(home), "LC_ALL": "C",
            "PYTHONDONTWRITEBYTECODE": "1",
        }
        print(f"Fresh source-only export: {len(paths)} allowlisted files", flush=True)
        print("Initial tree has no build directory, caches, Git metadata, evidence or SRS files.", flush=True)
        print(f"Effective UID: {os.geteuid()}; HOME is empty; only /usr/bin and /bin on PATH.", flush=True)
        assert not (checkout / "build").exists() and not (checkout / "evidence").exists()
        assert not (checkout / ".git").exists() and not (checkout / "docs" / "SRS.txt").exists()
        wrapper = ["python3", "scripts/without_network.py"]
        subprocess.run([*wrapper, "python3", "-c", PROBE], cwd=checkout, env=environment, check=True)
        subprocess.run(["make", "--version"], cwd=checkout, env=environment, check=True)
        subprocess.run([*wrapper, "make", "verify"], cwd=checkout, env=environment, check=True)
        print("Clean-copy make verify completed with exit 0 under the inherited seccomp network filter.")


if __name__ == "__main__":
    main()

"""Run a native test in a fresh directory, never in the caller's profile."""
from pathlib import Path
import subprocess
import sys
import tempfile

exe = str(Path(sys.argv[1]).resolve())
with tempfile.TemporaryDirectory(prefix="arc-fixture-") as directory:
    if sys.argv[2:] == ["--check-cli"]:
        def run(*args, expected=0):
            proc = subprocess.run([exe, *args], cwd=directory, capture_output=True,
                                  text=True, timeout=15)
            if proc.returncode != expected:
                raise RuntimeError(f"{args} returned {proc.returncode}: {proc.stderr}")
            return proc.stdout
        config = Path(directory) / "configuration with spaces.ini"
        if not run("--help").strip():
            raise AssertionError("help was empty")
        run("--generate-config", "--config", str(config))
        if "enabled=" not in config.read_text():
            raise AssertionError("generate-config didn't create a config")
        run("--not-a-real-argument", expected=2)
        run("--config", expected=2)
        run("--config", "--generate-config", expected=2)
        config.write_text("enabled=false\n")
        # No hooks or tray are started for a disabled configuration.
        run("--config", str(config), "--no-persistence")
    else:
        sys.exit(subprocess.run([exe, *sys.argv[2:]], cwd=directory, timeout=30).returncode)

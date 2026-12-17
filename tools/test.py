"""Run self-contained XF, metering and timing suites with no camera or internet."""
from pathlib import Path
import os
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
af = root / "src" / "iq4-next-af"
env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1", PYTHONPATH=str(af))
(root / "build" / "iq4-next-af").mkdir(parents=True, exist_ok=True)
suites = (
    "tests",
    "calibration",
    "ettr",
    "pipeline",
    "xf_timing",
    "xf_trials",
    "optical_sync",
)
suites = tuple(af / name for name in suites) + (root / "src" / "telemetry",)
for directory in suites:
    print(f"Running {directory.name}", flush=True)
    subprocess.run(
        [sys.executable, "-B", "-m", "unittest", "discover", "-s", str(directory)],
        check=True,
        cwd=root,
        env=env,
    )
print(f"{len(suites)} offline suites passed")

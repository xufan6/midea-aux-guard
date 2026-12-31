"""Run with ESPHome installed. All values here come from the synthetic test fixture."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "tests/guard-core.yaml").read_text().replace("../components", str(root / "components"))
cases = {
    "S3 with two ACs": (source, True),
    "C3 with two ACs": (source.replace("esp32-s3-devkitc-1", "esp32-c3-devkitm-1"), True),
    "duplicate ID": (source.replace('device_id: "2"', 'device_id: "1"'), False),
    "out of range": (source.replace('device_id: "1"', 'device_id: "281474976710656"'), False),
    "bad key": (source.replace('02' * 32, 'ff'), False),
    "bad token": (source.replace('01' * 64, 'xz' * 64), False),
    "missing profiles": (source.split("  devices:")[0] + "  devices: []\n", False),
    "conflicting profiles": (source.replace("  devices:", "  dashboard: true\n  devices:"), False),
}
with tempfile.TemporaryDirectory() as folder:
    fixture = Path(folder) / "guard.yaml"
    for name, (config, valid) in cases.items():
        fixture.write_text(config)
        run = subprocess.run(["esphome", "config", fixture], capture_output=True)
        if (run.returncode == 0) != valid:
            raise SystemExit(f"Unexpected validation result for {name}")
        print(f"PASS {name}")

"""Offline esptool 5.x check. Only synthetic keys, never a serial port."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def exercise(chip, directory):
    args = [sys.executable, "-m", "espefuse", "--chip", chip, "--virt",
            "--path-efuse-file", str(directory / "emulator"), "--do-not-confirm"]

    def summary():
        run = subprocess.run(args + ["summary", "--format", "json"], capture_output=True, check=True)
        data = run.stdout.decode()
        return json.JSONDecoder().raw_decode(data[data.index("{"):])[0]

    def program(slot, purpose):
        key = directory / "synthetic"
        key.write_bytes(os.urandom(32))
        try:
            result = subprocess.run(args + ["burn-key", f"BLOCK_KEY{slot}", str(key), purpose], capture_output=True)
            return result.returncode == 0
        finally:
            key.unlink()

    before = summary()
    assert program(0, "HMAC_DOWN_ALL")
    assert program(1, "HMAC_UP")
    after = summary()
    for slot in (0, 1):
        block = after[f"BLOCK_KEY{slot}"]
        assert not block["readable"] and not block["writeable"]
        assert not after[f"KEY_PURPOSE_{slot}"]["writeable"]
    assert after["KEY_PURPOSE_1"]["value"] == "HMAC_UP"
    assert not program(1, "HMAC_UP")
    assert after == summary()
    changed = {k for k in before if before[k] != after[k]}
    assert changed == {"BLOCK_KEY0", "BLOCK_KEY1", "KEY_PURPOSE_0", "KEY_PURPOSE_1", "WR_DIS", "RD_DIS"}
    print(f"PASS {chip} virtual slot protection and repeated write rejection")


if __name__ == "__main__":
    for target in ("esp32c3", "esp32s3"):
        with tempfile.TemporaryDirectory() as work:
            exercise(target, Path(work))

"""Bundle a clean aux-guard.yaml build for the static firmware/ directory."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re

SOURCE = b"https://xufan6.github.io/midea-aux-guard/firmware/manifest.json"


def package(build: Path, output: Path) -> str:
    defines = (build / "src/esphome/core/defines.h").read_text()
    version = re.search(r'^#define ESPHOME_PROJECT_VERSION "(\d+\.\d+\.\d+)"$', defines, re.M)
    if (not version or '#define ESPHOME_PROJECT_NAME "xufan6.midea_aux_guard"' not in defines
            or "#define USE_AUX_GUARD_DASHBOARD" not in defines
            or re.search(r"^#define USE_(API|OTA_VERSION|WEBSERVER_OTA)\b", defines, re.M)):
        raise ValueError("Expected a universal Aux Guard build")
    version = version[1]
    if os.getenv("GITHUB_REF_TYPE") == "tag" and os.getenv("GITHUB_REF_NAME") != f"v{version}":
        raise ValueError("Release tag must match the firmware version")
    app = (build / "build/firmware.ota.bin").read_bytes()
    factory = (build / "build/firmware.factory.bin").read_bytes()
    if (not 320 <= len(app) <= 0x1E0000 or len(app) % 16 or app[0] != 0xE9
            or app[12:14] != b"\x09\x00" or app[23] != 1 or app[32:36] != b"\x32\x54\xcd\xab"
            or hashlib.sha256(app[:-32]).digest() != app[-32:]
            or app[80:112].rstrip(b"\0") != b"midea-aux-guard"
            or SOURCE not in app or version.encode() + b"\0" not in app
            or factory[0x20000:] != app or factory[0x9000:0x11000] != b"\xff" * 0x8000):
        raise ValueError("Invalid image, unexpected layout or non-production update source")

    prefix = f"aux-guard-s3-v{version}"
    installer, ota = prefix + ".factory.bin", prefix + ".ota.bin"
    manifest = {
        "name": "Midea Aux Guard", "version": version,
        "new_install_improv_wait_time": 0,
        "new_install_prompt_erase": False,
        "builds": [{
            "chipFamily": "ESP32-S3",
            "parts": [{"path": installer, "offset": 0}],
            "ota": {"path": ota, "md5": hashlib.md5(app, usedforsecurity=False).hexdigest()},
        }],
    }
    output.mkdir(parents=True, exist_ok=True)
    (output / installer).write_bytes(factory)
    (output / ota).write_bytes(app)
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    names = (installer, ota, "manifest.json")
    checksums = "".join(f"{hashlib.sha256((output / n).read_bytes()).hexdigest()}  {n}\n" for n in names)
    (output / "SHA256SUMS").write_text(checksums)
    return version


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=Path(".esphome/build/midea-aux-guard"))
    parser.add_argument("--output", type=Path, default=Path("dist/firmware"))
    args = parser.parse_args()
    print(f"Packaged v{package(args.build, args.output)} in {args.output}")

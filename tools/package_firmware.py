"""Package both public ESPHome targets into a single installer and OTA feed."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re

SOURCE = b"https://xufan6.github.io/midea-aux-guard/firmware/manifest.json"
# ESPHome chip family, ESP-IDF image ID and build directory.
TARGETS = {"ESP32-C3": (5, "midea-aux-guard-c3"), "ESP32-S3": (9, "midea-aux-guard")}


def version_of(build: Path, chip: str) -> str:
    defines = (build / "src/esphome/core/defines.h").read_text()
    version = re.search(r'^#define ESPHOME_PROJECT_VERSION "(\d+\.\d+\.\d+)"$', defines, re.M)
    if (not version or '#define ESPHOME_PROJECT_NAME "xufan6.midea_aux_guard"' not in defines
            or f'#define ESPHOME_VARIANT "{chip}"' not in defines
            or "#define USE_AUX_GUARD_DASHBOARD" not in defines
            or re.search(r"^#define USE_(API|OTA_VERSION|WEBSERVER_OTA)\b", defines, re.M)):
        raise ValueError(f"Expected a universal {chip} Aux Guard build")
    return version[1]


def image_names(chip: str, version: str):
    prefix = f"aux-guard-{chip.removeprefix('ESP32-').lower()}-v{version}"
    return prefix + ".factory.bin", prefix + ".ota.bin"


def validate(chip: str, version: str, factory: bytes, app: bytes):
    chip_id = TARGETS[chip][0].to_bytes(2, "little")
    if (not 320 <= len(app) <= 0x1E0000 or len(app) % 16 or app[0] != 0xE9
            or app[12:14] != chip_id or app[23] != 1 or app[32:36] != b"\x32\x54\xcd\xab"
            or hashlib.sha256(app[:-32]).digest() != app[-32:]
            or app[80:112].rstrip(b"\0") != b"midea-aux-guard"
            or SOURCE not in app or version.encode() + b"\0" not in app
            or factory[:1] != b"\xe9" or factory[12:14] != chip_id
            or factory[0x20000:] != app or factory[0x9000:0x11000] != b"\xff" * 0x8000):
        raise ValueError(f"Invalid {chip} image, layout or update source")


def release_files(version: str, images: dict) -> dict:
    """Reconstruct the exact release contents from a fixed list of image names."""
    files, builds = {}, []
    for chip in TARGETS:
        installer, ota = image_names(chip, version)
        factory, app = images[installer], images[ota]
        validate(chip, version, factory, app)
        files[installer], files[ota] = factory, app
        builds.append({
            "chipFamily": chip,
            "parts": [{"path": installer, "offset": 0}],
            "ota": {"path": ota, "md5": hashlib.md5(app, usedforsecurity=False).hexdigest()},
        })
    manifest = {"name": "Midea Aux Guard", "version": version, "new_install_improv_wait_time": 0,
                "new_install_prompt_erase": False, "builds": builds}
    files["manifest.json"] = (json.dumps(manifest, indent=2) + "\n").encode()
    sums = "".join(f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in files.items())
    files["SHA256SUMS"] = sums.encode()
    return files


def package(build: Path, output: Path) -> str:
    versions = {version_of(build / directory, chip) for chip, (_, directory) in TARGETS.items()}
    if len(versions) != 1:
        raise ValueError("Both chips must use the same project version")
    version = versions.pop()
    if os.getenv("GITHUB_REF_TYPE") == "tag" and os.getenv("GITHUB_REF_NAME") != f"v{version}":
        raise ValueError("Release tag must match the firmware version")
    images = {}
    for chip, (_, directory) in TARGETS.items():
        installer, ota = image_names(chip, version)
        root = build / directory / "build"
        images[installer] = (root / "firmware.factory.bin").read_bytes()
        images[ota] = (root / "firmware.ota.bin").read_bytes()
    files = release_files(version, images)
    output.mkdir(parents=True, exist_ok=True)
    for name, data in files.items():
        (output / name).write_bytes(data)
    return version


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=Path(".esphome/build"))
    parser.add_argument("--output", type=Path, default=Path("dist/firmware"))
    args = parser.parse_args()
    print(f"Packaged v{package(args.build, args.output)} in {args.output}")

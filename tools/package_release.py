"""Check the ESP-IDF output and prepare the release and web installer."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--esphome-build", type=Path, metavar="DIR",
                        help="ESPHome native build directory containing firmware.ota.bin")
    args = parser.parse_args()
    build = args.esphome_build or Path("build")
    project = json.loads((build / "project_description.json").read_text())
    flash = json.loads((build / "flasher_args.json").read_text())
    version = project["project_version"]
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
        raise SystemExit("Expected a numeric major.minor.patch firmware version.")
    tag = f"v{version}"
    if os.getenv("GITHUB_REF_TYPE") == "tag" and os.getenv("GITHUB_REF_NAME") != tag:
        raise SystemExit(f"The release tag must match the built version ({tag}).")
    if (project["target"] != "esp32s3" or project["project_name"] != "midea_aux_guard"
            or flash["flash_settings"]["flash_size"] != "4MB"):
        raise SystemExit("Expected Midea Aux Guard for ESP32-S3 with 4 MB flash.")

    factory_name = "firmware.factory.bin" if args.esphome_build else "merged-binary.bin"
    factory = (build / factory_name).read_bytes()
    ota = (build / "midea_aux_guard.bin").read_bytes()
    if args.esphome_build and (build / "firmware.ota.bin").read_bytes() != ota:
        raise SystemExit("ESPHome OTA image differs from the application.")
    if not 0 < len(ota) <= 0x1E0000 or hashlib.sha256(ota[:-32]).digest() != ota[-32:]:
        raise SystemExit("Invalid OTA image size or embedded SHA-256 digest.")
    for part in ("bootloader", "partition-table", "otadata", "app"):
        offset = int(flash[part]["offset"], 0)
        data = (build / flash[part]["file"]).read_bytes()
        if not data or factory[offset:offset + len(data)] != data:
            raise SystemExit(f"Factory image does not contain the expected {part}.")
    if not factory.startswith(ota, 0x20000) or factory[0x9000:0x11000] != b"\xff" * 0x8000:
        raise SystemExit("Unexpected application offset or non-empty settings partition.")

    dist = Path("dist")
    site = Path("_site")
    dist.mkdir(exist_ok=True)
    site.mkdir(exist_ok=True)
    base = f"midea-aux-guard-s3-{tag}"
    checksums = []
    for kind, data in (("factory", factory), ("ota", ota)):
        name = f"{base}-{kind}.bin"
        (dist / name).write_bytes(data)
        checksums.append(f"{hashlib.sha256(data).hexdigest()}  {name}\n")
    (dist / "SHA256SUMS").write_text("".join(checksums))

    image = f"{base}-factory.bin"
    shutil.copyfile(dist / image, site / image)
    shutil.copyfile(dist / f"{base}-ota.bin", site / f"{base}-ota.bin")
    updater = Path("main/update.js").read_text() + "\n" + Path("web/usb.js").read_text()
    updater = updater.replace("@TAG@", tag).replace("@SHA256@", hashlib.sha256(ota).hexdigest())
    (site / f"usb-{tag}.js").write_text(updater)
    manifest = {
        "name": "Midea Aux Guard", "version": version, "new_install_improv_wait_time": 0,
        "builds": [{"chipFamily": "ESP32-S3", "parts": [{"path": image, "offset": 0}]}],
    }
    (site / f"{tag}.json").write_text(json.dumps(manifest, indent=2) + "\n")
    template = Path("web/index.html").read_text()
    if args.esphome_build:
        # The local build does not download ESP Web Tools or assume a public release.
        template = template.replace('  <script type="module" src="./esp-web-tools/install-button.js"></script>', "")
        template = template.replace('    <a href="./esp-web-tools/LICENSE.txt">ESP Web Tools license</a>', "")
        template = template.replace(
            '<a href="https://github.com/xufan6/midea-aux-guard/releases/tag/@TAG@">@TAG@</a>',
            "ESPHome @TAG@ (local)",
        )
        start = template.index("    <esp-web-install-button")
        end = template.index("    <h2>Set up Wi-Fi", start)
        template = (template[:start] + f'    <p>Write the <a href="./{image}">factory image</a> '
                    'to address 0x0 with esptool.</p>\n' + template[end:])
    (site / "index.html").write_text(template.replace("@TAG@", tag))


if __name__ == "__main__":
    main()

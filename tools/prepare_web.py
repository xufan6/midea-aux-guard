#!/usr/bin/env python3
"""Embed the open-source provider's protocol parameters, never user settings."""
import gzip
import json
from pathlib import Path
from importlib.metadata import version

from midealocal.cloud import SUPPORTED_CLOUDS


def write_page(path: Path, html: str) -> None:
    raw = html.encode("utf-8")
    path.write_bytes(raw)
    path.with_name(path.name + ".gz").write_bytes(gzip.compress(raw, compresslevel=9, mtime=0))


def prepare():
    if version("midea-local") != "15.5.0":
        raise SystemExit("Install the pinned requirements before preparing the browser client.")
    root = Path(__file__).resolve().parents[1] / "main"
    meiju = next(item for item in SUPPORTED_CLOUDS.values() if item["class_name"] == "MeijuCloud")
    fields = {k: meiju[k] for k in ("app_id", "app_key", "login_key", "iot_key", "hmac_key")}
    if meiju["api_url"] != "https://mp-prod.smartmidea.net/mas/v5/app/proxy?alias=":
        raise SystemExit("The configured provider host differs from the firmware allowlist.")
    scripts = ["/* CryptoJS 4.2.0\n" + (root / 'vendor/CryptoJS-LICENSE.md').read_text() + "\n*/"]
    scripts += [(root / "vendor" / (m + ".js")).read_text() for m in ("core", "md5", "sha256", "hmac")]
    scripts += ["const provider=" + json.dumps(fields).replace("<", "\\u003c") + ";",
                (root / "meiju.js").read_text()]
    i18n = (root / "i18n.js").read_text()
    page = (root / "enroll.template.html").read_text().replace("/* browser bundle */", "\n".join(scripts))
    page = page.replace("/* setup styles */", (root / "setup.css").read_text())
    page = page.replace("/* setup helpers */", (root / "setup.js").read_text())
    page = page.replace("/* i18n helpers */", i18n)
    write_page(root / "enroll.html", page)
    join = (root / "join.template.html").read_text()
    join = join.replace("/* setup styles */", (root / "setup.css").read_text())
    join = join.replace("/* setup helpers */", (root / "setup.js").read_text())
    write_page(root / "join.html", join.replace("/* i18n helpers */", i18n))
    status = (root / "index.html").read_text().replace("/* i18n helpers */", i18n)
    status = status.replace("/* update controls */", (root / "updates.js").read_text())
    write_page(root / "status.html", status)
    print("Built the offline enrollment page. No device or user profiles were read.")


if __name__ == "__main__":
    prepare()

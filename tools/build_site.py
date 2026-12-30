"""Stage a self-contained USB installer and the fixed OTA feed."""
import argparse
import hashlib
from io import BytesIO
import json
from pathlib import Path
import re
import tarfile
from urllib.request import urlopen

TOOLS = "https://registry.npmjs.org/esp-web-tools/-/esp-web-tools-10.5.2.tgz"
SHA512 = ("8b9aac1efd5b9eb6fff6098a10deea21a0d330e332e8e72dae01555d2b6b536b"
          "3bf5ead8d99ec82b276f78d9347838504daadfc32478797b29394205ea461ac2")


def build_site(archive: bytes, site: Path):
    if hashlib.sha512(archive).hexdigest() != SHA512:
        raise ValueError("ESP Web Tools checksum mismatch")
    firmware = Path("dist/firmware")
    version = json.loads((firmware / "manifest.json").read_text())["version"]
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version):
        raise ValueError("Invalid firmware version")
    base = f"aux-guard-s3-v{version}"
    names = [f"{base}.factory.bin", f"{base}.ota.bin", "manifest.json"]
    files = {name: (firmware / name).read_bytes() for name in names}
    sums = "".join(f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in files.items())
    if sums != (firmware / "SHA256SUMS").read_text():
        raise ValueError("Unexpected release files or checksums")
    tools = site / "esp-web-tools"
    tools.mkdir(parents=True, exist_ok=True)
    with tarfile.open(fileobj=BytesIO(archive), mode="r:gz") as bundle:
        for member in bundle:
            if not member.isfile():
                continue
            if member.name == "package/LICENSE":
                dest = tools / "LICENSE.txt"
            elif re.fullmatch(r"package/dist/web/[\w.-]+\.js", member.name):
                dest = tools / Path(member.name).name
            else:
                continue
            dest.write_bytes(bundle.extractfile(member).read())
    (site / "firmware").mkdir(exist_ok=True)
    for name, data in files.items():
        (site / "firmware" / name).write_bytes(data)
    (site / "firmware/SHA256SUMS").write_text(sums)
    html = Path("web/index.html").read_text().replace("@TAG@", f"v{version}")
    (site / "index.html").write_text(html)
    print(f"Staged the v{version} installer and update feed in {site}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, help="Previously downloaded ESP Web Tools npm archive")
    parser.add_argument("--output", type=Path, default=Path("_site"))
    args = parser.parse_args()
    if args.archive:
        tools_archive = args.archive.read_bytes()
    else:
        with urlopen(TOOLS, timeout=45) as response:
            tools_archive = response.read()
    build_site(tools_archive, args.output)

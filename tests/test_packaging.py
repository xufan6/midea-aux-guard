"""Check the shared feed using synthetic C3 and S3 builds."""
import hashlib
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from tools.package_firmware import SOURCE, package


@patch.dict(os.environ, GITHUB_REF_TYPE="branch")
class PackageTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.dst = self.root / "firmware"
        self.c3 = self.root / "midea-aux-guard-c3"
        self.s3 = self.root / "midea-aux-guard"
        self.make_build(self.c3, "ESP32-C3", 5)
        self.make_build(self.s3, "ESP32-S3", 9)

    def make_build(self, root, chip, chip_id):
        defines = root / "src/esphome/core/defines.h"
        defines.parent.mkdir(parents=True)
        defines.write_text('#define ESPHOME_PROJECT_NAME "xufan6.midea_aux_guard"\n'
                           f'#define ESPHOME_VARIANT "{chip}"\n'
                           '#define ESPHOME_PROJECT_VERSION "0.4.0"\n#define USE_AUX_GUARD_DASHBOARD\n')
        (root / "build").mkdir()
        data = bytearray(288)
        data[0], data[12], data[23] = 0xe9, chip_id, 1
        data[32:36] = bytes.fromhex("3254cdab")
        data[80:95] = b"midea-aux-guard"
        data[112:117] = b"0.4.0"
        data[128:128 + len(SOURCE)] = SOURCE
        image = data + hashlib.sha256(data).digest()
        boot = bytearray(b"\xff" * 0x20000)
        boot[0], boot[12] = 0xe9, chip_id
        boot[13] = 0
        (root / "build/firmware.ota.bin").write_bytes(image)
        (root / "build/firmware.factory.bin").write_bytes(boot + image)

    def reject(self):
        with self.assertRaises(ValueError):
            package(self.root, self.dst)
        self.assertFalse(self.dst.exists())

    def test_release(self):
        with patch.dict(os.environ, GITHUB_REF_TYPE="tag", GITHUB_REF_NAME="v0.4.1"):
            self.reject()
            os.environ["GITHUB_REF_NAME"] = "v0.4.0"
            self.assertEqual(package(self.root, self.dst), "0.4.0")
        sums = (self.dst / "SHA256SUMS").read_text().splitlines()
        self.assertEqual(len(sums), 5)
        for line in sums:
            checksum, name = line.split()
            self.assertEqual(hashlib.sha256((self.dst / name).read_bytes()).hexdigest(), checksum)
        builds = json.loads((self.dst / "manifest.json").read_text())["builds"]
        self.assertEqual([b["chipFamily"] for b in builds], ["ESP32-C3", "ESP32-S3"])
        for build, folder, code in zip(builds, [self.c3, self.s3], ["c3", "s3"]):
            prefix = f"aux-guard-{code}-v0.4.0"
            self.assertEqual(build["parts"], [{"path": prefix + ".factory.bin", "offset": 0}])
            app = (folder / "build/firmware.ota.bin").read_bytes()
            self.assertEqual(build["ota"], {"path": prefix + ".ota.bin",
                                           "md5": hashlib.md5(app, usedforsecurity=False).hexdigest()})
            self.assertEqual((self.dst / build["ota"]["path"]).read_bytes(), app)
            self.assertEqual((self.dst / build["parts"][0]["path"]).read_bytes(),
                             (folder / "build/firmware.factory.bin").read_bytes())

    def test_reject_mixed_or_private_builds(self):
        defines = self.s3 / "src/esphome/core/defines.h"
        public = defines.read_text()
        for field in ["USE_API", "USE_OTA_VERSION 2", "USE_WEBSERVER_OTA"]:
            defines.write_text(public + "#define " + field + "\n")
            self.reject()
        defines.write_text(public.replace("0.4.0", "0.4.1"))
        self.reject()
        defines.write_text(public.replace("ESP32-S3", "ESP32-C3"))
        self.reject()

    def test_reject_wrong_target_and_damaged_images(self):
        f = self.c3 / "build/firmware.factory.bin"
        original = f.read_bytes()
        for index in (12, 0x9000, 0x20000):
            data = bytearray(original)
            data[index] ^= 1
            f.write_bytes(data)
            self.reject()
        data = bytearray(original)
        data[-1] ^= 1
        f.write_bytes(data)
        (self.c3 / "build/firmware.ota.bin").write_bytes(data[0x20000:])
        self.reject()
        for name in ("firmware.ota.bin", "firmware.factory.bin"):
            (self.c3 / "build" / name).write_bytes((self.s3 / "build" / name).read_bytes())
        self.reject()

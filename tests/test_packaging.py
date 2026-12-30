"""Exercise the static feed layout with synthetic ESP32-S3 images."""
import hashlib
import json
import os
from unittest.mock import patch
from pathlib import Path
import tempfile
import unittest

from tools.package_firmware import SOURCE, package


class PackageTests(unittest.TestCase):
    @patch.dict(os.environ, GITHUB_REF_TYPE="branch")
    def test_release_and_rejections(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            dst = root / "firmware"
            defines = root / "src/esphome/core/defines.h"
            defines.parent.mkdir(parents=True)
            public = ('#define ESPHOME_PROJECT_NAME "xufan6.midea_aux_guard"\n'
                      '#define ESPHOME_PROJECT_VERSION "0.4.0"\n#define USE_AUX_GUARD_DASHBOARD\n')
            defines.write_text(public)
            (root / "build").mkdir()
            app = root / "build/firmware.ota.bin"
            factory = root / "build/firmware.factory.bin"
            data = bytearray(288)
            data[0], data[12], data[23] = 0xe9, 9, 1
            data[32:36] = bytes.fromhex("3254cdab")
            data[80:95] = b"midea-aux-guard"
            data[112:117] = b"0.4.0"
            data[128:128 + len(SOURCE)] = SOURCE
            image = data + hashlib.sha256(data).digest()
            app.write_bytes(image)
            factory.write_bytes(b"\xff" * 0x20000 + image)
            with patch.dict(os.environ, GITHUB_REF_TYPE="tag", GITHUB_REF_NAME="v0.4.1"):
                with self.assertRaisesRegex(ValueError, "tag"):
                    package(root, dst)
                self.assertFalse(dst.exists())
                os.environ["GITHUB_REF_NAME"] = "v0.4.0"
                self.assertEqual(package(root, dst), "0.4.0")
            for line in (dst / "SHA256SUMS").read_text().splitlines():
                checksum, name = line.split()
                self.assertEqual(hashlib.sha256((dst / name).read_bytes()).hexdigest(), checksum)
            build, = json.loads((dst / "manifest.json").read_text())["builds"]
            self.assertEqual(build["chipFamily"], "ESP32-S3")
            self.assertEqual(build["ota"]["path"], "aux-guard-s3-v0.4.0.ota.bin")
            self.assertEqual((dst / build["ota"]["path"]).read_bytes(), image)
            self.assertEqual(build["ota"]["md5"], hashlib.md5(image, usedforsecurity=False).hexdigest())
            self.assertEqual((dst / build["parts"][0]["path"]).read_bytes(), factory.read_bytes())
            for field in ["USE_API", "USE_OTA_VERSION 2", "USE_WEBSERVER_OTA"]:
                defines.write_text(public + "#define " + field + "\n")
                with self.assertRaises(ValueError):
                    package(root, dst)
            defines.write_text(public)
            factory.write_bytes(bytes(0x20000) + image)
            with self.assertRaises(ValueError):
                package(root, dst)
            image[-1] ^= 1
            app.write_bytes(image)
            factory.write_bytes(b"\xff" * 0x20000 + image)
            with self.assertRaises(ValueError):
                package(root, dst)

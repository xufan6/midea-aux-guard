"""Offline, synthetic V3 pairs. No account or board access."""
from contextlib import redirect_stdout
import io
from pathlib import Path
import tempfile
import unittest

from tools import meiju_secrets


class ExportTests(unittest.TestCase):
    def test_export_is_private_and_exclusive(self):
        profiles = {
            1: dict(device_id=1, token_candidates={
                i: {"token": str(i)*128, "key": str(i)*64} for i in [2, 3]}),
            2: dict(device_id=2),
        }
        with tempfile.TemporaryDirectory() as tmp, redirect_stdout(io.StringIO()) as output:
            path = Path(tmp) / "ac.private.yaml"
            meiju_secrets.save(profiles, path)
            self.assertEqual(path.stat().st_mode & 0o077, 0)
            self.assertIn('ac1_id: "1"', path.read_text())
            self.assertIn('ac1_alt1_key: "' + '3'*64 + '"', path.read_text())
            self.assertNotIn('ac2_id', path.read_text())
            with self.assertRaises(FileExistsError):
                meiju_secrets.save(profiles, path)
            for digit in "23":
                self.assertNotIn(digit*64, output.getvalue())

    def test_missing_credentials_do_not_create_file(self):
        with tempfile.TemporaryDirectory() as tmp, redirect_stdout(io.StringIO()):
            path = Path(tmp) / "ac.private.yaml"
            with self.assertRaises(meiju_secrets.SetupError):
                meiju_secrets.save({1: dict(device_id=1)}, path)
            self.assertFalse(path.exists())

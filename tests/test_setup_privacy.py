"""Exercise the public templates and setup messages without a board or cloud request."""

import asyncio
from contextlib import redirect_stdout
import io
import json
import os
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import AsyncMock, patch

import board
import onboarding


EXAMPLES = Path(__file__).resolve().parents[1] / "examples"


class SetupPrivacyTests(unittest.TestCase):
    def test_devices_template_needs_ids_and_accepts_pending_ac(self):
        with TemporaryDirectory() as folder:
            file = Path(folder) / "devices.private.json"
            text = (EXAMPLES / "devices.example.json").read_text(encoding="utf-8")
            file.write_text(text, encoding="utf-8")
            file.chmod(0o600)
            with self.assertRaises(board.BoardError):
                onboarding.load_local(file)
            filled = text.replace("<DECIMAL_DEVICE_ID>", "11").replace("<ANOTHER_DECIMAL_DEVICE_ID>", "12")
            filled = filled.replace("<128_HEX_CHARACTERS>", "ab" * 64).replace("<64_HEX_CHARACTERS>", "cd" * 32)
            file.write_text(filled, encoding="utf-8")
            records = onboarding.load_local(file)
            self.assertEqual(list(records), [11, 12])
            self.assertEqual(board.encode_profiles(records)[1:], (2, 1))

    def test_wifi_template_requires_a_private_copy(self):
        with TemporaryDirectory() as folder:
            file = Path(folder) / "wifi.private.yaml"
            template = (EXAMPLES / "wifi.example.yaml").read_text(encoding="utf-8")
            file.write_text(template, encoding="utf-8")
            file.chmod(0o600)
            with self.assertRaises(board.BoardError):
                board.wifi_from_file(file)
            file.write_text(template.replace("<SSID>", "test").replace("<WIFI_PASSWORD>", "test-only"),
                            encoding="utf-8")
            self.assertEqual(board.wifi_from_file(file), [("test", "test-only")])
            if os.name == "posix":
                file.chmod(0o644)
                with self.assertRaises(board.BoardError):
                    board.wifi_from_file(file)

    def test_wifi_file_preserves_leading_zeros_and_rejects_implicit_types(self):
        with TemporaryDirectory() as folder:
            file = Path(folder) / "wifi.private.yaml"
            file.write_text('wifi_ssid: "on"\nwifi_password: "0012345678"\n', encoding="utf-8")
            file.chmod(0o600)
            self.assertEqual(board.wifi_from_file(file), [("on", "0012345678")])
            for invalid in ('wifi_ssid: on\nwifi_password: "test-only"', 'wifi_ssid: test\nwifi_password: 12345678',
                            'wifi_ssid: test\nwifi_password: "unfinished'):
                file.write_text(invalid, encoding="utf-8")
                with self.assertRaises(board.BoardError) as error:
                    board.wifi_from_file(file)
                self.assertNotIn(invalid.split()[-1], str(error.exception))

    def test_wifi_key_length(self):
        for password in ("", "test-only", "Z" * 63, "0aB1" * 16):
            board.encode_wifi([("sample", password)])
        for password in ("short", "Z" * 64, "0" * 65):
            with self.assertRaises(board.BoardError):
                board.encode_wifi([("sample", password)])

    def test_storage_notice_names_the_location_and_protection(self):
        with redirect_stdout(io.StringIO()) as messages:
            board.storage_notice()
        self.assertIn("plaintext", messages.getvalue())
        self.assertIn("flash", messages.getvalue())

    def test_login_uses_meiju_and_keeps_account_secrets_out_of_export(self):
        from midealocal.cloud import SUPPORTED_CLOUDS
        from midealocal.const import DeviceType

        cloud = AsyncMock()
        cloud.login.return_value = True
        cloud.list_appliances.return_value = {7: {"type": DeviceType.AC, "name": "Sample AC"}}
        cloud.get_cloud_keys.return_value = {}
        with patch("midealocal.cloud.get_midea_cloud", return_value=cloud) as provider_lookup, \
                patch("getpass.getpass", side_effect=["test-account", "test-password"]), \
                patch("builtins.input", return_value=""), redirect_stdout(io.StringIO()) as messages:
            records = asyncio.run(onboarding.from_account())
        provider = provider_lookup.call_args.args[0]
        self.assertEqual(SUPPORTED_CLOUDS[provider]["class_name"], "MeijuCloud")
        self.assertIn(7, records)
        for value in ("test-account", "test-password"):
            self.assertNotIn(value, json.dumps(records) + messages.getvalue())

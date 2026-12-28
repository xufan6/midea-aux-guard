"""Offline checks with synthetic device data and a simulated USB link."""

import io
import os
from contextlib import redirect_stdout
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, patch

import board
import onboarding


def profiles():
    # No valid user or device credentials are needed for these tests.
    return {
        42: onboarding.normalize_credentials({
            "device_id": 42, "model": "TEST0001", "token": "ab" * 64, "key": "cd" * 32,
        }),
        7: onboarding.normalize_credentials({"device_id": 7, "model": "unlisted-model"}),
    }


class ProfileTests(unittest.TestCase):
    def test_mixed_profiles_keep_pending_device(self):
        data, count, pairs = board.encode_profiles(profiles())
        self.assertEqual((count, pairs), (2, 1))
        self.assertEqual(data[:2], bytes([2, 2]))
        self.assertEqual(struct.unpack_from("<Q8sB", data, 2), (42, b"TEST0001", 1))
        self.assertEqual(struct.unpack_from("<Q8sB", data, 2 + 17 + 96 + 2), (7, b"00000000", 0))
        self.assertEqual(data[-2:], b"\0\0")

    def test_labels_do_not_split_utf8_or_repeat_room(self):
        item = {"device_id": 11, "name": "A" + "房" * 20, "room": "Bed 1"}
        data = board.encode_profiles({11: item})[0]
        self.assertEqual(data[19], 46)
        self.assertEqual(data[20:66].decode(), "A" + "房" * 15)
        self.assertEqual(data[66:], b"\x05Bed 1")
        self.assertEqual(onboarding.device_label(dict(item, name="Bed 1")), "Bed 1 · 11")

    def test_invalid_credentials_do_not_discard_device(self):
        item = onboarding.normalize_credentials({"device_id": 7, "token": "bad", "key": "bad"})
        self.assertEqual(item["token_candidates"], {})
        self.assertEqual(board.encode_profiles({7: item})[1:], (1, 0))

    def test_limits_and_duplicate_ids(self):
        with self.assertRaises(board.BoardError):
            board.encode_profiles({i: {"device_id": i} for i in range(1, 10)})
        with self.assertRaises(board.BoardError):
            board.encode_profiles({1: {"device_id": 1}, 2: {"device_id": 1}})
        with self.assertRaises(board.BoardError):
            board.encode_wifi([("example", "12345678")] * 9)

    def test_private_export_is_exclusive(self):
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / "devices.private.json"
            onboarding.export_private(profiles(), path)
            with self.assertRaises(FileExistsError):
                onboarding.export_private({}, path)
            self.assertEqual(onboarding.load_local(path), profiles())
            if os.name == "posix":
                self.assertEqual(path.stat().st_mode & 0o077, 0)
                path.chmod(0o644)
                with self.assertRaises(board.BoardError):
                    onboarding.load_local(path)


class SetupTests(unittest.TestCase):
    empty = "MIDEA_STATUS nvs=plain setup=empty"
    saved = "MIDEA_STATUS nvs=plain setup=locked devices=2 pairs=1 wifi=1"
    ticket = "0123456789abcdef"

    def run_setup(self, link, answers):
        with patch("builtins.input", side_effect=answers), \
                patch("getpass.getpass", return_value="fake-wifi-secret"), \
                redirect_stdout(io.StringIO()) as output:
            onboarding.setup(link, profiles())
        text = output.getvalue()
        for value in ("ab" * 64, "cd" * 32, "fake-wifi-secret", self.ticket):
            self.assertNotIn(value, text)
        return text

    def test_save_all_when_both_offline(self):
        link = Mock()
        link.status.side_effect = [self.empty, self.saved]
        link.request.side_effect = [f"MIDEA_OK trial verified=0 wifi=0 {self.ticket}", "MIDEA_OK saved"]
        text = self.run_setup(link, ["test-network", "y"])
        self.assertIn("Offline", text)
        self.assertIn("Missing credentials", text)
        self.assertEqual([c.args[0] for c in link.request.call_args_list], ["TRY", "SAVE " + self.ticket])
        link.restart.assert_called_once()

    def test_cancel_is_read_only_for_appliances(self):
        link = Mock()
        link.status.return_value = self.empty
        link.request.side_effect = [f"MIDEA_OK trial verified=1 wifi=1 {self.ticket}", "MIDEA_OK cancelled"]
        self.run_setup(link, ["test-network", ""])
        self.assertEqual([c.args[0] for c in link.request.call_args_list], ["TRY", "CANCEL"])
        link.restart.assert_not_called()

    def test_later_import_uses_merge(self):
        link = Mock()
        link.status.return_value = self.saved
        link.request.side_effect = ["MIDEA_OK check verified=1 wifi=1", "MIDEA_OK added"]
        self.assertIn("State verified", self.run_setup(link, ["y"]))
        self.assertEqual([c.args[0] for c in link.request.call_args_list], ["CHECK", "ADD"])
        link.restart.assert_called_once()

    def test_cancel_later_import_discards_check(self):
        link = Mock()
        link.status.return_value = self.saved
        link.request.side_effect = ["MIDEA_OK check verified=1 wifi=1", "MIDEA_OK cancelled"]
        self.run_setup(link, ["n"])
        self.assertEqual([c.args[0] for c in link.request.call_args_list], ["CHECK", "CANCEL"])
        link.restart.assert_not_called()

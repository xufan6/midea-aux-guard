"""Offline tests for USB configuration and authenticated OTA updates."""

import io
import base64
import hashlib
import http.client
from contextlib import redirect_stdout
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

import board


class BoardTests(unittest.TestCase):
    def test_portal_starts_without_labels_or_credentials(self):
        with patch("board.Usb") as usb, \
                redirect_stdout(io.StringIO()) as messages:
            link = usb.return_value.__enter__.return_value
            link.request.return_value = "MIDEA_OK portal AuxSetup-0000"
            board.run(SimpleNamespace(port="TEST", action="portal"))
            link.request.assert_called_once_with("OPEN SETUP", b"MIDEA_OK portal ")
        self.assertIn("AuxSetup-0000", messages.getvalue())
        self.assertIn("http://192.168.4.1/", messages.getvalue())

    def test_reset_requires_confirmation(self):
        for answer in ("", "yes", "reset", "RESET"):
            with self.subTest(answer=answer), patch("board.Usb") as usb, \
                    patch("sys.stdin.isatty", return_value=True), \
                    patch("builtins.input", return_value=answer), redirect_stdout(io.StringIO()):
                link = usb.return_value.__enter__.return_value
                link.status.return_value = "MIDEA_STATUS setup=locked"
                board.reset_controller("TEST")
                link.status.assert_called_once_with()
                if answer == "RESET":
                    link.request.assert_called_once_with("RESET SETTINGS", b"MIDEA_OK reset", timeout=10)
                else:
                    link.request.assert_not_called()

    def test_reset_rejects_redirected_input(self):
        with patch("sys.stdin.isatty", return_value=False), patch("board.Usb") as usb:
            with self.assertRaises(board.BoardError):
                board.reset_controller("TEST")
            usb.assert_not_called()

    def test_code_and_usb_recovery(self):
        raw = bytes(range(64))
        code = "AG1-" + base64.urlsafe_b64encode(raw).decode().rstrip("=")
        self.assertEqual(board.decode_code(code), (raw[:32], raw[32:].hex()))
        for invalid in (code[1:], code + "=", code[:-1] + "B", code.replace("AG1", "AG2")):
            with self.assertRaises(board.BoardError) as error:
                board.decode_code(invalid)
            self.assertNotIn(invalid, str(error.exception))
        with patch("board.Usb") as usb:
            link = usb.return_value.__enter__.return_value
            link.request.return_value = "MIDEA_OK code " + code
            self.assertEqual(board.read_ota_code("TEST"), code)
            link.request.assert_called_once_with("OTA CODE", b"MIDEA_OK code ", timeout=10)

    def test_redirected_code_output_refused(self):
        with patch("board.Usb") as usb, redirect_stdout(io.StringIO()):
            with self.assertRaises(board.BoardError):
                board.run(SimpleNamespace(action="ota-code", port="TEST"))
            usb.assert_not_called()

    def test_pin_checked_before_upload(self):
        for match in (True, False):
            conn = board.PinnedConnection("controller", hashlib.sha256(b"expected").digest())
            tls = Mock()
            tls.getpeercert.return_value = b"expected" if match else b"different"
            with patch.object(http.client.HTTPSConnection, "connect", lambda c: setattr(c, "sock", tls)):
                if match:
                    conn.request("POST", "/firmware", b"data")
                    self.assertTrue(tls.sendall.called)
                else:
                    with self.assertRaises(board.BoardError):
                        conn.request("POST", "/firmware", b"data")
                    tls.sendall.assert_not_called()
                    tls.close.assert_called_once()

    def test_discovery_sends_only_fingerprint(self):
        with patch("board.socket.socket") as socket:
            udp = socket.return_value.__enter__.return_value
            udp.recvfrom.return_value = (b"MIDEA-AUX-OTA/1", ("board", 123))
            pin = bytes(range(32))
            self.assertEqual(board.discover("broadcast", pin), "board")
            udp.sendto.assert_called_once_with(b"MIDEA-AUX-OTA?" + pin, ("broadcast", board.DISCOVERY_PORT))

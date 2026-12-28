#!/usr/bin/env python3
"""USB configuration and authenticated LAN firmware updates for the S3."""

import argparse
import base64
import getpass
import http.client
import hashlib
import re
import os
import secrets
import socket
import ssl
import struct
import sys
import time
import warnings
from pathlib import Path


DISCOVERY_PORT = 34845


class BoardError(Exception):
    """A diagnostic that contains no credentials."""


USB_ERRORS = {
    b"ota_unavailable": "No OTA code yet. Finish setup, restart and try again.",
    b"configured": "Initial setup is locked because the board is already configured.",
    b"expired": "The setup session expired. Run the connection check again.",
    b"invalid_input": "Invalid settings. Check the network and device details.",
    b"network": "Could not join the 2.4 GHz Wi-Fi network. Check the SSID and password.",
    b"storage": "Could not verify the saved settings. Reconnect and check the board.",
    b"merge": "Could not merge devices. Check the saved configuration and the eight-unit limit.",
}


def port_name(preferred):
    if preferred:
        return preferred
    from serial.tools.list_ports import comports
    candidates = [p.device for p in comports() if p.vid == 0x303A and p.pid == 0x1001]
    if len(candidates) != 1:
        raise BoardError("Specify the S3 USB serial port with --port.")
    return candidates[0]


class Usb:
    def __init__(self, port):
        try:
            import serial
        except ImportError:
            raise BoardError("USB requires pyserial. Install requirements.txt in your virtual environment.") from None
        self.link = serial.Serial(timeout=0.25, write_timeout=5)
        self.link.port = port_name(port)
        self.link.baudrate = 115200
        self.link.dtr = False
        self.link.rts = False

    def __enter__(self):
        self.link.open()
        return self

    def __exit__(self, *_):
        self.link.close()

    def request(self, command, expected, data=None, timeout=5):
        message = command.encode("ascii")
        if data is not None:
            message += b" " + base64.b64encode(data)
        self.link.write(message + b"\n")
        self.link.flush()
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            line = self.link.readline().strip()
            if line.startswith(b"MIDEA_ERROR "):
                fields = line.split()
                raise BoardError(USB_ERRORS.get(fields[1], "The board rejected these settings."))
            if line.startswith(expected):
                return line.decode("ascii")
        raise BoardError("No reply over USB. Check the serial port and reconnect.")

    def status(self):
        request_id = secrets.token_hex(8)
        prefix = f"MIDEA_STATUS {request_id} ".encode()
        response = self.request(f"STATUS {request_id}", prefix)
        return "MIDEA_STATUS " + response[len(prefix):]

    def restart(self):
        self.request("RESTART", b"MIDEA_OK restart")


def storage_notice():
    print("The board saves credentials in plaintext in flash. Protect physical and USB access.")


def encode_profiles(profiles):
    if not 1 <= len(profiles) <= 8:
        raise BoardError("Select 1 to 8 air conditioners.")
    result = bytearray([2, len(profiles)])
    count = 0
    ids = set()
    for profile in profiles.values():
        device = int(profile["device_id"])
        model = str(profile.get("model") or "").encode()
        if len(model) != 8 or not model.isalnum():
            model = b"00000000"
        if device in ids or not 0 < device <= 0xFFFFFFFFFFFF:
            raise BoardError("Invalid or duplicate device ID.")
        ids.add(device)
        pairs = list(profile.get("token_candidates", {}).values())
        if not pairs and profile.get("token") and profile.get("key"):
            pairs = [profile]
        if int(profile.get("protocol", 3)) != 3:
            pairs = []
        if len(pairs) > 4:
            raise BoardError("Each AC can have up to four candidate credential pairs.")
        result.extend(struct.pack("<Q8sB", device, model, len(pairs)))
        for pair in pairs:
            try:
                token, key = bytes.fromhex(pair["token"]), bytes.fromhex(pair["key"])
            except (KeyError, TypeError, ValueError):
                raise BoardError("Invalid credential format. Check the token and key.") from None
            if len(token) != 64 or len(key) != 32:
                raise BoardError("Invalid credential length. Check the token and key.")
            result.extend(token)
            result.extend(key)
            count += 1
        for field in ("name", "room"):
            text = str(profile.get(field) or "").strip()
            label = "".join(c for c in text if c.isprintable()).encode()[:48].decode("utf-8", "ignore").encode()
            result.append(len(label))
            result.extend(label)
    return result, len(profiles), count


def encode_wifi(networks):
    if len(networks) > 8:
        raise BoardError("You can save up to eight Wi-Fi networks.")
    payload = bytearray([1, len(networks)])
    for name, password in networks:
        ssid, key = name.encode(), password.encode()
        if not 1 <= len(ssid) <= 32:
            raise BoardError("Use a 1–32 byte SSID.")
        if len(key) == 64:
            if any(char not in b"0123456789abcdefABCDEF" for char in key):
                raise BoardError("A 64-byte Wi-Fi key must use hexadecimal digits.")
        elif key and not 8 <= len(key) <= 63:
            raise BoardError("Use an 8–63 byte Wi-Fi password, a 64-digit hex key or an empty password for an open network.")
        if b"\0" in ssid or b"\0" in key:
            raise BoardError("Wi-Fi settings contain a null byte.")
        payload.extend([len(ssid), len(key)])
        payload.extend(ssid)
        payload.extend(key)
    return payload


def wifi_from_file(path):
    import yaml

    if os.name == "posix" and path.stat().st_mode & 0o077:
        raise BoardError("Set the Wi-Fi file permissions to 0600.")
    try:
        values = yaml.safe_load(path.read_text(encoding="utf-8"))
    except yaml.YAMLError:
        raise BoardError("Check the Wi-Fi YAML file syntax.") from None
    if not isinstance(values, dict) or not all(
        isinstance(values.get(field), str) for field in ("wifi_ssid", "wifi_password")
    ):
        raise BoardError("Use quoted strings for wifi_ssid and wifi_password in the Wi-Fi file.")
    if values["wifi_ssid"] == "<SSID>" or values["wifi_password"] == "<WIFI_PASSWORD>":
        raise BoardError("Replace the Wi-Fi placeholders in a private copy of the template.")
    return [(values["wifi_ssid"], values["wifi_password"])]


def prompt_wifi():
    if not sys.stdin.isatty() or not sys.stderr.isatty():
        raise BoardError("Use an interactive terminal to enter Wi-Fi settings.")
    networks = []
    with warnings.catch_warnings():
        warnings.simplefilter("error", getpass.GetPassWarning)
        while len(networks) < 8:
            ssid = input("Wi-Fi SSID (press Enter to finish) > ")
            if not ssid:
                break
            password = getpass.getpass("Wi-Fi password (hidden) > ")
            networks.append((ssid, password))
    return networks


def decode_code(code):
    if not re.fullmatch(r"AG1-[A-Za-z0-9_-]{86}", code):
        raise BoardError("Invalid OTA code. Copy the full code or use ota-code over USB.")
    raw = base64.urlsafe_b64decode(code[4:] + "==")
    if base64.urlsafe_b64encode(raw).decode().rstrip("=") != code[4:]:
        raise BoardError("Invalid OTA code. Copy the full code again.")
    return raw[:32], raw[32:].hex()


def read_ota_code(port):
    with Usb(port) as board:
        reply = board.request("OTA CODE", b"MIDEA_OK code ", timeout=10)
    code = reply.removeprefix("MIDEA_OK code ")
    decode_code(code)
    return code


def discover(broadcast, fingerprint=b""):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        sock.settimeout(3)
        sock.sendto(b"MIDEA-AUX-OTA?" + fingerprint, (broadcast, DISCOVERY_PORT))
        while True:
            try:
                response, address = sock.recvfrom(64)
            except TimeoutError:
                raise BoardError("No matching controller found. Check Wi-Fi or specify the board IP with --host.") from None
            if response == b"MIDEA-AUX-OTA/1":
                return address[0]


class PinnedConnection(http.client.HTTPSConnection):
    def __init__(self, host, fingerprint):
        # The full fingerprint from the setup code is the trust anchor for this self-signed leaf.
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        context.check_hostname = False
        context.verify_mode = ssl.CERT_NONE
        super().__init__(host, port=8443, timeout=90, context=context)
        self.fingerprint = fingerprint

    def connect(self):
        super().connect()
        # Verify this same socket before http.client can send headers or firmware.
        try:
            cert = self.sock.getpeercert(binary_form=True)
            if not cert or not secrets.compare_digest(hashlib.sha256(cert).digest(), self.fingerprint):
                raise BoardError("This board does not match the OTA code. Nothing was uploaded.")
        except Exception:
            self.close()
            raise


def reset_controller(port):
    if not sys.stdin.isatty():
        raise BoardError("Reset requires confirmation in an interactive terminal.")
    with Usb(port) as board:
        current = board.status()
        print(current)
        print("Reset removes all Wi-Fi networks, AC credentials and the OTA code.")
        print("Firmware and local files are kept. The controller will restart.")
        if input("Type RESET to confirm > ").strip() != "RESET":
            print("Cancelled.")
            return
        board.request("RESET SETTINGS", b"MIDEA_OK reset", timeout=10)
        print("Settings cleared. After restart, join AuxSetup-XXXX and open http://192.168.4.1/ if needed.")
        print("The old OTA code is invalid. Save the new code after setup.")


def run(args):
    if args.action == "ota-code":
        if not sys.stdout.isatty():
            raise BoardError("Display the OTA code in a private terminal without redirecting output.")
        print("Keep this code private. Anyone with the code and network access can update this board.")
        print(read_ota_code(args.port))
        return
    if args.action == "reset":
        reset_controller(args.port)
        return
    if args.action == "portal":
        with Usb(args.port) as board:
            result = board.request("OPEN SETUP", b"MIDEA_OK portal ")
            print(f"Join the open hotspot {result.split()[-1]} within five minutes.")
            print("If setup does not open automatically, visit http://192.168.4.1/ while connected.")
            print("Return to home Wi-Fi when prompted. Finish with Save and restart.")
        return
    if args.action == "lan-status":
        conn = http.client.HTTPConnection(args.host or discover(args.broadcast), timeout=8)
        try:
            conn.request("GET", "/status")
            response = conn.getresponse()
            payload = response.read()
            if response.status != 200:
                raise BoardError(f"Status request failed (HTTP {response.status}).")
            print(payload.decode("ascii"))
        finally:
            conn.close()
        return
    if args.action == "ota":
        if not sys.stdin.isatty():
            raise BoardError("Enter the OTA code in an interactive terminal.")
        with warnings.catch_warnings():
            warnings.simplefilter("error", getpass.GetPassWarning)
            pin, token = decode_code(getpass.getpass("OTA update code (hidden) > ").strip())
        host = args.host or discover(args.broadcast, pin)
        conn = PinnedConnection(host, pin)
        try:
            conn.request("POST", "/firmware", args.image.read_bytes(),
                         {"Authorization": "Bearer " + token, "Content-Type": "application/octet-stream"})
            response = conn.getresponse()
            response.read()
            if response.status != 200:
                raise BoardError(f"OTA rejected the firmware (HTTP {response.status}). Check the application image and OTA code.")
            print("Firmware verified and written to the other slot. The board is restarting.")
        finally:
            conn.close()
        return
    if args.action == "wifi":
        with Usb(args.port) as board:
            fields = dict(item.split("=", 1) for item in board.status().split()[1:])
            if fields.get("setup") != "locked":
                raise BoardError("Complete initial setup with onboarding.py or the setup page first.")
            storage_notice()
            networks = wifi_from_file(args.file) if args.file else prompt_wifi()
            if not networks:
                return
            board.request("WIFI" if args.replace else "WIFI_APPEND", b"MIDEA_OK wifi", encode_wifi(networks))
            print(board.status())
            board.restart()
        return
    with Usb(args.port) as board:
        print(board.status())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="S3 USB serial device (macOS /dev/cu.usbmodem…)")
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("status", help="Show current status over USB")
    commands.add_parser("ota-code", help="Show the private OTA update code over USB")
    commands.add_parser("reset", help="Clear the controller settings over USB after interactive confirmation")
    commands.add_parser("portal", help="Open a temporary password-free setup hotspot")
    wifi = commands.add_parser("wifi", help="Add Wi-Fi networks over USB")
    wifi.add_argument("--file", type=Path, help="Import a private YAML file with wifi_ssid and wifi_password")
    wifi.add_argument("--replace", action="store_true", help="Replace saved networks instead of appending")
    ota = commands.add_parser("ota", help="Upload an application image over HTTPS")
    ota.add_argument("image", type=Path)
    local = commands.add_parser("lan-status", help="Read the current status over the LAN")
    for command in (ota, local):
        command.add_argument("--host", help="Controller IP address, bypassing discovery")
        command.add_argument("--broadcast", default="255.255.255.255", help="Discovery broadcast address")
    try:
        run(parser.parse_args())
        return 0
    except (KeyboardInterrupt, EOFError):
        return 130
    except BoardError as error:
        print(error, file=sys.stderr)
    except Exception as error:
        print(f"Configuration or update failed ({type(error).__name__}).", file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())

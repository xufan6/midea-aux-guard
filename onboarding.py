#!/usr/bin/env python3
"""Set up a controller by USB or export a private JSON backup for the CLI."""

import argparse
import asyncio
import getpass
import json
import logging
import os
import re
import struct
import sys
import warnings
from pathlib import Path

from board import BoardError, Usb, encode_profiles, encode_wifi, storage_notice, wifi_from_file


def device_label(profile):
    name = str(profile.get("name") or "").strip()
    room = str(profile.get("room") or "").strip()
    label = " · ".join(dict.fromkeys(s for s in (room, name) if s)) or profile.get("model") or "AC"
    text = f"{label} · {profile['device_id']}"
    return "".join(char for char in text if char.isprintable())


def load_local(path):
    if os.name == "posix" and path.stat().st_mode & 0o077:
        raise BoardError("Set the private device file permissions to 0600 before importing it.")
    try:
        data = json.loads(path.read_bytes())
        rows = [data] if "device_id" in data else list(data.values())
        profiles = {}
        for row in rows:
            if int(row.get("type", 172)) != 172:
                continue
            item = dict(row)
            key = int(item["device_id"])
            if not 0 < key <= 0xFFFFFFFFFFFF:
                raise ValueError
            profiles[key] = item
        return profiles
    except (AttributeError, TypeError, ValueError, KeyError):
        raise BoardError("Choose a JSON file containing valid AC device IDs.") from None


def select(profiles):
    if not profiles:
        raise BoardError("No air conditioners found.")
    choices = list(profiles)
    for index, key in enumerate(choices, 1):
        print(f"{index}. {device_label(profiles[key])}")
    answer = input("Enter device numbers separated by spaces or commas, or press Enter for all > ").strip()
    if not answer:
        return profiles
    numbers = re.split(r"[,\uFF0C\s]+", answer)
    if not all(n.isdecimal() and 1 <= int(n) <= len(choices) for n in numbers):
        raise BoardError("Choose numbers from the device list.")
    keys = [choices[int(n) - 1] for n in numbers]
    return {key: profiles[key] for key in keys}


async def from_account():
    import ssl

    import certifi
    from aiohttp import ClientSession, ClientTimeout, TCPConnector
    from midealocal.cloud import SUPPORTED_CLOUDS, get_midea_cloud
    from midealocal.const import DeviceType

    print("Use the Meiju account linked to your ACs, usually your phone number.")
    print("If you sign in by SMS, set a login password in the app under Me > Settings first.")
    account = getpass.getpass("Meiju account (hidden) > ").strip()
    password = getpass.getpass("Meiju password (hidden) > ")
    if not account or not password:
        raise BoardError("Enter both the account and the password.")
    context = ssl.create_default_context(cafile=certifi.where())
    async with ClientSession(timeout=ClientTimeout(total=25), connector=TCPConnector(ssl=context)) as session:
        # The library indexes providers by their localized app names.
        provider = next(name for name, info in SUPPORTED_CLOUDS.items()
                        if info["class_name"] == "MeijuCloud")
        cloud = get_midea_cloud(provider, session, account, password)
        if not await cloud.login():
            raise BoardError("Meiju sign-in failed. Check the credentials or use --profiles to import a device file.")
        devices = await cloud.list_appliances(home_id=None) or {}
        profiles = select({
            int(key): {"device_id": int(key), "model": item.get("sn8"),
                       "name": item.get("name"), "room": item.get("room_name"), "protocol": 3}
            for key, item in devices.items() if item.get("type") == DeviceType.AC
        })
        for key, item in profiles.items():
            try:
                item["token_candidates"] = await cloud.get_cloud_keys(key) or {}
            except Exception:
                # Keep the ID for a later enrollment even if this individual request failed.
                item["token_candidates"] = {}
        return profiles


def normalize_credentials(item):
    candidates = list((item.get("token_candidates") or {}).values()) or [item]
    valid = {}
    if str(item.get("protocol", 3)) == "3":
        for pair in candidates:
            if not isinstance(pair, dict):
                continue
            token, key = pair.get("token"), pair.get("key")
            if (isinstance(token, str) and re.fullmatch("[a-fA-F0-9]{128}", token) and
                    isinstance(key, str) and re.fullmatch("[a-fA-F0-9]{64}", key)):
                valid[str(len(valid))] = {"token": token, "key": key}
    return {**{key: item.get(key) for key in ("device_id", "model", "name", "room")},
            "protocol": 3, "token_candidates": valid}


def export_private(profiles, path):
    payload = json.dumps(profiles, ensure_ascii=False, indent=2).encode()
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(payload)
    except Exception:
        path.unlink(missing_ok=True)
        raise


def read_status(link):
    return dict(field.split("=", 1) for field in link.status().split()[1:])


def trial(link, profiles, wifi=None):
    devices, count, pairs = encode_profiles(profiles)
    timeout = 35 + 15 * pairs
    ticket = None
    if wifi is not None:
        data = struct.pack("<BH", 1, len(devices)) + devices + wifi
        reply = link.request("TRY", b"MIDEA_OK trial ", data, timeout=timeout)
        ticket = reply.split()[-1]
        if not re.fullmatch("[0-9a-f]{16}", ticket):
            raise BoardError("Incomplete response to the connection check.")
    else:
        reply = link.request("CHECK", b"MIDEA_OK check ", devices, timeout=timeout)
    fields = dict(x.split("=", 1) for x in reply.split() if "=" in x)
    if not fields.get("verified", "").isdecimal():
        raise BoardError("Missing or invalid device verification result.")
    mask = int(fields["verified"])
    if mask < 0 or mask >= 1 << count:
        raise BoardError("Invalid device status response.")
    if fields.get("wifi") != "1":
        print("Wi-Fi is offline. You can still save the settings. Check the SSID and password.")
    for i, item in enumerate(profiles.values()):
        status = "State verified" if mask & (1 << i) else "Offline"
        if not item["token_candidates"]:
            status = "Missing credentials"
        print(f"{device_label(item)}   {status}")
    return ticket, devices


def setup(link, profiles, wifi_file=None):
    initial = read_status(link)
    if initial.get("setup") not in ("empty", "locked"):
        raise BoardError("Invalid setup state in the controller response.")
    storage_notice()
    wifi = None
    if initial["setup"] == "empty":
        if wifi_file:
            wifi = encode_wifi(wifi_from_file(wifi_file))
        else:
            name = input("2.4 GHz Wi-Fi SSID > ")
            password = getpass.getpass("Wi-Fi password (hidden) > ")
            wifi = encode_wifi([(name, password)])
    else:
        if wifi_file:
            raise BoardError("Use board.py wifi --file to add a network after setup.")
        print("Selected ACs will be merged by device ID. Other devices and saved networks will be kept.")
    print("Reading the state of each AC...")
    ticket, devices = trial(link, profiles, wifi)
    saved = False
    try:
        if input(f"Save all selected ACs ({len(profiles)}) and restart? [y/N] ").strip().lower() not in ("y", "yes"):
            print("Cancelled.")
            return
        if ticket:
            link.request("SAVE " + ticket, b"MIDEA_OK saved")
        else:
            link.request("ADD", b"MIDEA_OK added", devices)
        saved = True
        result = read_status(link)
        if (int(result["devices"]) < len(profiles) or result["setup"] != "locked" or
                (ticket and (int(result["devices"]) != len(profiles) or result["wifi"] != "1"))):
            raise BoardError("Could not verify the saved settings. Reconnect and check the controller.")
        link.restart()
        if ticket:
            print("After restart, run python board.py ota-code over USB and save the update code privately.")
        print(f"Saved. The board now has {result['devices']} ACs and {result['wifi']} Wi-Fi networks.")
    finally:
        if not saved:
            link.request("CANCEL", b"MIDEA_OK cancelled")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="USB serial port (auto-detected for a single S3)")
    parser.add_argument("--profiles", type=Path, help="Import a private JSON device file without signing in to Meiju")
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--wifi-file", type=Path, help="Read Wi-Fi settings from a private YAML file during initial USB setup")
    action.add_argument("--export", type=Path, help="Export a private JSON backup for CLI use without connecting a board")
    args = parser.parse_args()
    logging.disable(logging.CRITICAL)
    warnings.simplefilter("error", getpass.GetPassWarning)
    try:
        if not sys.stdin.isatty() or not sys.stderr.isatty():
            raise BoardError("Run this command in an interactive terminal.")
        records = select(load_local(args.profiles)) if args.profiles else asyncio.run(from_account())
        profiles = {key: normalize_credentials(item) for key, item in records.items()}
        if args.export:
            export_private(profiles, args.export)
            pending = sum(not p["token_candidates"] for p in profiles.values())
            print(f"Exported {len(profiles)} ACs ({pending} missing credentials). The export is plaintext. Keep it private.")
        else:
            with Usb(args.port) as link:
                setup(link, profiles, args.wifi_file)
        return 0
    except (KeyboardInterrupt, EOFError):
        return 130
    except BoardError as error:
        print(error, file=sys.stderr)
    except FileExistsError:
        print("The export file already exists. Choose a new file name.", file=sys.stderr)
    except Exception as error:
        print(f"Setup failed ({type(error).__name__}).", file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())

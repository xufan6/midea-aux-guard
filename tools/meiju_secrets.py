"""Optional Meiju sign-in for the YAML-only component. Never print credentials."""
import asyncio
import getpass
import json
import logging
import os
from pathlib import Path
import re
import sys
import warnings


class SetupError(Exception):
    pass


def device_label(profile):
    name = str(profile.get("name") or "").strip()
    room = str(profile.get("room") or "").strip()
    label = " · ".join(dict.fromkeys(s for s in (room, name) if s)) or profile.get("model") or "AC"
    text = str(label)
    return "".join(char for char in text if char.isprintable())


def select(profiles):
    if not profiles:
        raise SetupError("No air conditioners found.")
    choices = list(profiles)
    for index, key in enumerate(choices, 1):
        print(f"{index}. {device_label(profiles[key])}")
    answer = input("Enter device numbers separated by spaces or commas, or press Enter for all > ").strip()
    if not answer:
        return profiles
    numbers = re.split(r"[,\uFF0C\s]+", answer)
    if not all(n.isdecimal() and 1 <= int(n) <= len(choices) for n in numbers):
        raise SetupError("Choose numbers from the device list.")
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
        raise SetupError("Enter both the account and the password.")
    context = ssl.create_default_context(cafile=certifi.where())
    async with ClientSession(timeout=ClientTimeout(total=25), connector=TCPConnector(ssl=context)) as session:
        # The library indexes providers by their localized app names.
        provider = next(name for name, info in SUPPORTED_CLOUDS.items()
                        if info["class_name"] == "MeijuCloud")
        cloud = get_midea_cloud(provider, session, account, password)
        if not await cloud.login():
            raise SetupError("Meiju sign-in failed. Check the account and password.")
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


def save(profiles, path):
    if len(profiles) > 8:
        raise SetupError("Choose up to eight ACs.")
    values = {}
    count = 0
    for item in profiles.values():
        pairs = list(normalize_credentials(item)["token_candidates"].values())
        if not pairs:
            print("No V3 credentials for a selected AC. Skipping it.")
            continue
        count += 1
        prefix = f"ac{count}_"
        values[prefix + "id"] = str(item["device_id"])
        for index, pair in enumerate(pairs[:4]):
            label = prefix if not index else f"{prefix}alt{index}_"
            values.update({label + field: pair[field] for field in ("token", "key")})
        print(f"ac{count} · {device_label(item)} · {min(4, len(pairs))} credential pair(s)")
    if not count:
        raise SetupError("No usable V3 credentials found.")
    payload = "".join(f"{key}: {json.dumps(value)}\n" for key, value in values.items())
    with open(path, "x", opener=lambda name, flags: os.open(name, flags, 0o600)) as stream:
        stream.write(payload)


def main():
    logging.disable(logging.CRITICAL)
    warnings.simplefilter("error", getpass.GetPassWarning)
    path = Path("ac.private.yaml")
    if path.exists():
        raise SetupError("Move ac.private.yaml to a safe place before running this again.")
    if not sys.stdin.isatty():
        raise SetupError("Use an interactive terminal for hidden input.")
    save(asyncio.run(from_account()), path)
    print("Saved ac.private.yaml. Copy the entries to your local secrets.yaml and keep both private.")


if __name__ == "__main__":
    try:
        main()
    except SetupError as error:
        sys.exit(str(error))
    except (KeyboardInterrupt, Exception):
        sys.exit("Setup stopped. Check Meiju access and the private file location.")

# Midea Aux Guard

[简体中文](README.zh-CN.md) · Local ESPHome experiment v0.4.0 · [External component](components/midea_aux_guard)

**Midea Aux Guard turns off auxiliary electric heat when you start heating with the remote or Meiju app.** Some Midea units enable it again after a temperature change. The ESP32-S3 checks for that too. Daily control runs on your LAN without AC modifications, an IR transmitter or Home Assistant.

The electric heater in the [Midea KFR-35GW/WCBD3@](https://assets.midea.com/ImageStore/109102/instructions/4294219d6ec7a290e8b6556edf3f1ac1.pdf#page=9) alone draws **1,050 W** at rated power. That’s **1.05 kWh** per hour of actual heater use. Savings depend on heater runtime. Turning it off can slow warm-up in cold weather.

## Choose a build

Both examples run independently on a 4 MB ESP32-S3 SuperMini. Put the board and compatible Midea V3 ACs on the same 2.4 GHz LAN with client communication and broadcast enabled. Test your AC model first.

| Example | Credentials | Interface |
| --- | --- | --- |
| [Minimal](minimal.yaml) | Wi-Fi and up to eight ACs via YAML and `!secret` | Optional read-only ESPHome entities. Works on a blank board with no setup portal or preloaded AC data. |
| [Full](aux-guard.yaml) | Phone Wi-Fi setup and Meiju enrollment | Status page, recent actions, chip temperature, memory, signal and BOOT controls. |

[Shared settings](common.yaml) use ESPHome Wi-Fi, logging, encrypted OTA, safe mode and two application slots with rollback. CPU frequency ranges from 40 to 80 MHz with automatic light sleep. USB and network traffic can limit sleep. The encrypted API has no client timeout. Remove `api:` if unused. Neither build needs a Home Assistant server.

## Build locally

Use Python 3.12–3.15, ESPHome 2026.12.0 and its ESP-IDF 6.1.1 toolchain. Run these commands from the project root on macOS or Linux. Generate a unique node key once. The command refuses to overwrite an existing file.

```sh
python3 -m venv .venv
.venv/bin/python -m pip install 'esphome==2026.12.0'
umask 077
.venv/bin/python - <<'PYTHON'
from pathlib import Path
import base64, secrets
with Path('secrets.yaml').open('x') as f:
    f.write('node_key: "' + base64.b64encode(secrets.token_bytes(32)).decode() + '"\n')
PYTHON
```

**Minimal.** Add the Wi-Fi and AC fields from [the template](examples/secrets.example.yaml) to `secrets.yaml`. Use a quoted decimal AC ID, a 128-character hexadecimal Token and a 64-character hexadecimal Key for each unit. If you need credentials, install the web dependencies below and run `.venv-web/bin/python tools/meiju_secrets.py`. This optional interactive tool saves selected V3 pairs to `ac.private.yaml` with owner-only permissions. Merge the entries privately and reference any extra pairs in YAML. This step needs internet.

**Full.** Only the node key is required in `secrets.yaml`. Generate the local browser pages before compiling and after changing their sources.

```sh
python3.12 -m venv .venv-web
.venv-web/bin/python -m pip install -r requirements.txt
.venv-web/bin/python tools/prepare_web.py
```

**First install.** Use a blank S3. When changing partition layouts, back up the old board and erase its flash first. Check the USB port and set `NODE=aux-guard.yaml` for the full build.

```sh
NODE=minimal.yaml
PORT=/dev/ttyACM0
.venv/bin/esphome compile "$NODE"
.venv/bin/esphome upload "$NODE" --device "$PORT"
```

## Add the component to your own ESPHome project

Copy [the component directory](components/midea_aux_guard) into `components/` next to your node YAML. Keep your existing ESP32 ESP-IDF and Wi-Fi settings. This two-AC example shows an optional second credential pair for one unit. Omit `additional_credentials` if you have one pair. Each ID can have up to four pairs.

```yaml
external_components:
  - source:
      type: local
      path: components
    components: [midea_aux_guard]

midea_aux_guard:
  online:
    name: Online ACs
  confirmed_shutoffs:
    name: Confirmed shutoffs
  devices:
    - device_id: !secret ac1_id
      token: !secret ac1_token
      key: !secret ac1_key
      power:
        name: AC 1 power
      aux_heating:
        name: AC 1 auxiliary heat enabled
    - device_id: !secret ac2_id
      token: !secret ac2_token
      key: !secret ac2_key
      additional_credentials:
        - token: !secret ac2_alt1_token
          key: !secret ac2_alt1_key
```

All entities are optional. [minimal.yaml](minimal.yaml) also exposes `room_temperature`, `target_temperature` and `last_aux_off`, a text value in seconds since boot at the last confirmed shutoff. Current readings become unavailable offline. The default entity refresh is 5 seconds. It does not trigger LAN queries. In dashboard mode use `monitors:` instead of `devices:` with just `device_id` and the desired entities. Profiles come from the board.

## Full setup and Status

1. Connect to the open **AuxSetup** hotspot. If no page opens, visit [192.168.4.1](http://192.168.4.1/). Select your network, enter its password and press **Connect**. Wi-Fi saves immediately, independently of Meiju enrollment. If it fails, reconnect to AuxSetup and correct the password. Power-cycle to reopen an expired five-minute window. A saved network gets 90 seconds to connect before fallback. Once connected, later outages during that boot do not reopen the hotspot.
2. Return to your home Wi-Fi and open [Meiju setup](http://midea-aux-guard.local/setup) or use the board's IP address. The first connection with no profiles opens a ten-minute window. The account is usually the bound phone number in Meiju under **Me → Settings**. Set a login password there if you use SMS.
3. Select the ACs, choose **Read AC status**, then **Save and restart**. Offline ACs can be saved. Entries without credentials remain pending. Re-enroll to refresh them. Saving merges by device ID. Cancelling leaves saved ACs unchanged.
4. Open [Status](http://midea-aux-guard.local/) and expand an AC. Times are based on browser time and board uptime. First contact sets a baseline. Recent power, temperature and confirmed shutoff events reset on reboot.

Hold **BOOT** while powered and release after **3–5 seconds** to reopen Meiju setup, or **10–60 seconds** to factory-reset saved Wi-Fi and ACs. The full portal remembers one Wi-Fi network. Use ESPHome `wifi.networks` in a private YAML configuration for multiple networks.

## Verify control

Start heating with the remote, then check the auxiliary heat setting in Meiju and the board's confirmation count. Check the target temperature, fan, swing and any countdown. The field `aux_heating` indicates the enable setting. It cannot tell you how much power the heater is drawing.

The board discovers ACs every 45 seconds and follows their IDs across address changes. Notifications trigger a fresh query, with a 30-second fallback. Only a powered-on AC reporting heat mode and auxiliary heat enabled qualifies. The explicit off frame carries current settings and timer fields. Active timers can delay a write and imminent shutdown prevents one. Each attempt requires a fresh readback. Only matching settings, preserved timers and disabled auxiliary heat count as success. A mismatch stops retries. At most two attempts are made per continuous eligible state. The protocol cannot exclude a concurrent change made between reading and writing.

## Updates and privacy

Keep the same node key and partition layout. Use `aux-guard-mini.local` for minimal, or the current LAN IP. Check the new slot and build at `/status` on the full version after reboot. Allow 45 seconds for boot validation. Recover by USB if the key is lost. This branch uses only native ESPHome OTA and produces private device-specific binaries.

```sh
.venv/bin/esphome compile "$NODE"
.venv/bin/esphome upload "$NODE" --device midea-aux-guard.local
```

- Both builds embed the API and OTA key in plaintext flash. Minimal also embeds Wi-Fi and AC credentials. The full portal stores Wi-Fi in ESPHome preferences and AC IDs, names, rooms and credential pairs in `midea_guard/devices` in unencrypted NVS. A factory reset leaves compiled secrets in both app slots. Erase the entire chip before transfer.
- Keep `secrets.yaml`, generated sources, binaries, backups and build caches private. Limit local access, protect backups, use unique keys and avoid verbose logs. Never publish personalized firmware. Physical flash access can expose these values.
- Status is readable without login and includes room names and activity. The hotspot and setup HTTP traffic are unencrypted. Nearby clients may see Wi-Fi credentials and other LAN clients may access setup during enrollment. Use a trusted network. The browser processes the Meiju password. The board relays setup requests over HTTPS, without persisting the account, password or cloud session. Routine control stays local.

## Offline checks

Use a C++17 compiler. The last test requires generated pages, Playwright and Chromium. The compile fixture uses synthetic ACs without API or dashboard.

```sh
.venv/bin/python -m unittest discover -s tests
PATH="$PWD/.venv/bin:$PATH" .venv/bin/python tests/check_config.py
.venv/bin/esphome compile tests/guard-core.yaml
node tests/setup_browser.cjs
```

[Related projects](RELATED.md) · [MIT license](LICENSE) · [Third-party notices](THIRD_PARTY_LICENSE.md)

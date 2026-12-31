# Midea Aux Guard

[简体中文](README.zh-CN.md) · [v0.4.0](https://github.com/xufan6/midea-aux-guard/releases/tag/v0.4.0) · ESPHome · [External component](components/midea_aux_guard)

**Midea Aux Guard turns off auxiliary electric heat when you start heating with the remote or Meiju app.** Some Midea units enable it again after a temperature change. The controller checks for that too. Daily control runs on your LAN without AC modifications, an IR transmitter or Home Assistant.

The electric heater in the [Midea KFR-35GW/WCBD3@](https://assets.midea.com/ImageStore/109102/instructions/4294219d6ec7a290e8b6556edf3f1ac1.pdf#page=9) alone draws **1,050 W** at rated power. That’s **1.05 kWh** per hour of actual heater use. Savings depend on heater runtime. Turning it off can slow warm-up in cold weather.

## First installation

Already flashed? Go straight to phone setup. For a blank board, open the [USB installer](https://xufan6.github.io/midea-aux-guard/) in desktop Chrome or Edge. Check the version shown, connect a USB data cable, select the right serial port and confirm. The installer detects the chip and chooses the image. **Installation erases the board.**

**Upgrading from v0.3.x?** v0.4.0 moves to ESPHome. Install over USB and set up Wi-Fi and Meiju again. To keep settings on a controller already running v0.4.0, use [Status](http://midea-aux-guard.local/) for future compatible updates.

## Set up with a phone

The 4 MB [ESP32-C3 SuperMini](aux-guard-c3.yaml) and [ESP32-S3 SuperMini](aux-guard.yaml) share the same features. Each chip needs its own firmware. Once flashed, the board only needs a phone for setup. It requires no update code or user-managed keys. Use a trusted 2.4 GHz Wi-Fi LAN that allows broadcasts and communication with your Midea V3 ACs. Check your model before relying on automatic control.

1. Connect to the open **AuxSetup** hotspot. If no page opens, visit [192.168.4.1](http://192.168.4.1/). Select your network, enter its password and tap **Copy link and connect**. If copying is blocked, long-press the setup link to copy it and tap **Connect**. Wi-Fi saves immediately, independently of Meiju enrollment. If it fails, reconnect to AuxSetup and correct the password. Power-cycle to reopen an expired five-minute window. A saved network gets 90 seconds to connect before fallback. Once connected, later outages during that boot do not reopen the hotspot.
2. The Wi-Fi window may close automatically. Return to home Wi-Fi and paste the copied link into your browser to open [Meiju setup](http://midea-aux-guard.local/setup) or use the board's IP address. The first connection with no profiles opens a ten-minute window. The account is usually the bound phone number in Meiju under **Me → Settings**. Set a login password there if you use SMS.
3. After sign-in the form disappears and the controller lists your ACs. Select them and tap **Read AC status**. On **Review and save**, leave the page open. The controller saves and restarts after 30 seconds without input. Tap **Save and restart** to save immediately, or go back to change the selection. If setup is about to expire, save manually before the deadline. Offline ACs can be saved. Entries without credentials remain pending. Re-enroll to refresh them. Saving merges by device ID. Cancelling leaves saved ACs unchanged.
4. Open [Status](http://midea-aux-guard.local/) and expand an AC. Times are based on browser time and board uptime. First contact sets a baseline. Recent power, temperature and confirmed shutoff events reset on reboot.

Keep the board powered and release **BOOT** after the indicated time. Do not press RST.

| Hold time | Action on release |
| --- | --- |
| 0.08–1 second | Allow one manual firmware upload for up to 10 minutes on home Wi-Fi |
| 3–5 seconds | Reopen Meiju enrollment for 10 minutes and close any upload window |
| 10–60 seconds | Erase saved settings and restart phone setup. Use this to replace the single saved Wi-Fi network |

## Verify control

Start heating with the remote, then check the auxiliary heat setting in Meiju and the board's confirmation count. Check the target temperature, fan, swing and any countdown. The field `aux_heating` indicates the enable setting. It cannot tell you how much power the heater is drawing.

The board discovers ACs every 45 seconds and follows their IDs across address changes. Notifications trigger a fresh query, with a 30-second fallback. Only a powered-on AC reporting heat mode and auxiliary heat enabled qualifies. The explicit off frame carries current settings and timer fields. Active timers can delay a write and imminent shutdown prevents one. Each attempt requires a fresh readback. Only matching settings, preserved timers and disabled auxiliary heat count as success. A mismatch stops retries. At most two attempts are made per continuous eligible state. The protocol cannot exclude a concurrent change made between reading and writing.

## Update from [Status](http://midea-aux-guard.local/)

- **Official release.** Tap **Check for updates**, review the version, tap **Install** and confirm. No BOOT press is needed. ESPHome checks only on request and downloads over HTTPS. The fixed [manifest location](https://xufan6.github.io/midea-aux-guard/firmware/manifest.json) is reserved for publication. The feed is available once a matching release has been deployed. Both requests verify the server certificate, refuse redirects and accept only the expected release path. The phone supplies time for certificate checks if the board has no clock.
- **Local file.** Expand **Upload an OTA file** and match the `.ota.bin` to the chip shown under **Runtime** (`aux-guard-c3-` or `aux-guard-s3-`). Trusted custom builds for the same chip are also accepted. Tap BOOT for about half a second. Check the countdown, tap **Upload and restart** and confirm. The first accepted transfer consumes the window even if it fails. A timeout, Wi-Fi disconnect or reboot closes it. No upload is allowed on the setup hotspot. Never select the factory image.

Keep power connected. Compatible updates write the inactive application slot and preserve Wi-Fi and AC profiles. ESP-IDF validates the image and chip. After reboot the page checks the active slot, boot confirmation, version or build, and profile counts. Allow at least 45 seconds for boot validation. The bootloader can roll back a failed startup. A custom image may lack these features or require USB recovery.

**Trust the source.** There is no project signature or anti-rollback lock. HTTPS relies on the official hosting account and TLS. Checksums detect corruption. Local HTTP has no login or encryption. LAN clients can request an official update. During the BOOT window another client could upload first. Custom firmware can read or change all stored credentials.

## Data on the controller

Wi-Fi credentials are stored in ESPHome preferences. AC IDs, room and device names, Tokens and Keys live in `midea_guard/devices` in NVS. Both are plaintext in flash. Protect physical access and backups. Erase the whole chip before transferring it to someone else.

Status exposes names and recent activity on the LAN. The open hotspot and local setup use HTTP. Nearby devices may see the Wi-Fi password and LAN clients can access enrollment while it is open. The browser processes the Meiju password. The board relays cloud requests over HTTPS without saving the account, password or session. Routine control works offline.

## Build and first flash

Use ESPHome 2026.12.0 with ESP-IDF 6.1.1. [Shared settings](common.yaml) enable automatic light sleep, 40–80 MHz power management, safe mode and dual-slot rollback. USB activity can limit sleep. Build from a clean checkout without a secrets file. Regenerate the pages after changing their sources.

```sh
python3 -m venv .venv
.venv/bin/python -m pip install 'esphome==2026.12.0'
python3.12 -m venv .venv-web
.venv-web/bin/python -m pip install -r requirements.txt
.venv-web/bin/python tools/prepare_web.py
.venv/bin/esphome compile aux-guard.yaml
.venv/bin/esphome compile aux-guard-c3.yaml
.venv/bin/python tools/package_firmware.py
```

For a single board, compile only its YAML and skip packaging. Building the shared manifest requires both targets.

| 4 MB board | Build config | BOOT | Filename prefix |
|---|---|---|---|
| ESP32-C3 SuperMini | `aux-guard-c3.yaml` | GPIO9 | `aux-guard-c3-` |
| ESP32-S3 SuperMini | `aux-guard.yaml` | GPIO0 | `aux-guard-s3-` |

Use the matching `.factory.bin` from `dist/firmware/` at offset 0 on a blank board. Back up and erase the chip before changing [partition layouts](partitions.csv). To flash the compiled build over USB, select the matching YAML and port. For example, on S3 use `.venv/bin/esphome upload aux-guard.yaml --device /dev/ttyACM0`. Only the universal build is intended for distribution.

## Build and release

[GitHub Actions](.github/workflows/firmware.yml) runs tests and builds the two public firmware targets on pull requests and pushes to `main`. Only a matching `vX.Y.Z` tag triggers a Release followed by Pages deployment. The installer and the device share `firmware/manifest.json`. Each Release includes a factory and OTA image per chip, the shared manifest and `SHA256SUMS`.

After packaging, run `.venv/bin/python tools/build_site.py` and preview with `python3 -m http.server 8000 --bind 127.0.0.1 --directory _site`. With Playwright and Chromium installed, run `node tests/installer_browser.cjs` to test all four image hashes and the installation prompt on a mock serial port.

## External component example

[Minimal YAML](minimal.yaml) defaults to S3. For C3, uncomment its `esp32` board override. The example runs standalone on a blank board without the portal or preloaded profiles. Copy [the template](examples/secrets.example.yaml) to `secrets.yaml`, use 32 random bytes encoded as Base64 for the private API and OTA key, and supply Wi-Fi plus a decimal ID, 128 hex characters of Token and 64 of Key per AC. Optionally run `.venv-web/bin/python tools/meiju_secrets.py` online to obtain pairs in `ac.private.yaml`. Compile with `.venv/bin/esphome compile minimal.yaml`. These secrets are compiled into flash. Keep the files, caches and personalized binaries private.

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

All entities are optional. [minimal.yaml](minimal.yaml) also exposes `room_temperature`, `target_temperature` and `last_aux_off`, a text value in seconds since boot at the last confirmed shutoff. Current readings become unavailable offline. The default entity refresh is 5 seconds. It does not trigger LAN queries. In a custom dashboard build use `monitors:` instead of `devices:` with just `device_id` and the desired entities. Profiles come from the board.

## Offline checks

Use a C++17 compiler. The last test requires generated pages, Playwright and Chromium. The compile fixture uses synthetic ACs without API or dashboard.

```sh
.venv-web/bin/python -m unittest discover -s tests
PATH="$PWD/.venv/bin:$PATH" .venv/bin/python tests/check_config.py
.venv/bin/esphome compile tests/guard-core.yaml
node tests/setup_browser.cjs
```

[Related projects](RELATED.md) · [MIT license](LICENSE) · [Third-party notices](THIRD_PARTY_LICENSE.md)

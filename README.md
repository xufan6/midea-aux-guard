# Midea Aux Guard

[简体中文](README.zh-CN.md) · [Install](#first-install) · [Quick start](#quick-start) · [Reset](#setup-and-reset) · [Firmware updates](#firmware-updates) · [Build from source](#build-from-source)

**Midea Aux Guard turns off auxiliary electric heat when you start heating with the remote or Meiju app.** Some Midea units enable it again after a temperature change. The ESP32-S3 checks for that too. Daily control runs on your LAN without AC modifications, an IR transmitter or Home Assistant.

The electric heater in the [Midea KFR-35GW/WCBD3@](https://assets.midea.com/ImageStore/109102/instructions/4294219d6ec7a290e8b6556edf3f1ac1.pdf#page=9) alone draws **1,050 W** at rated power. That’s **1.05 kWh** per hour of actual heater use. Savings depend on heater runtime. Turning it off can slow warm-up in cold weather.

## Requirements

- An ESP32-S3 SuperMini with 4 MB flash and an AC supporting the Midea V3 LAN protocol. Only a few models have been tested. [Check the result](#check-the-result) on yours.
- A shared 2.4 GHz Wi-Fi network that allows local device access. Meiju sign-in requires internet. The board remembers up to eight ACs and eight networks and reconnects after IP changes.

## First install

**First installation erases Wi-Fi, AC credentials and the update code.** For a configured board, use [Firmware updates](#firmware-updates).

Connect a blank S3 with a USB data cable. Close serial monitors and open the [USB installer](https://xufan6.github.io/midea-aux-guard/) in desktop Chrome or Edge. Expand **First installation · erases settings**, click **Install and erase settings**, select the S3 port and confirm. After restart, follow [Quick start](#quick-start).

For manual installation, write the [Release](https://github.com/xufan6/midea-aux-guard/releases/latest) `-factory.bin` image at `0x0` with esptool. If the port is missing during first installation, hold BOOT, tap RST, release BOOT and reconnect.

## Quick start

Use a phone or computer browser after installing the firmware.

> Setup uses an open hotspot and HTTP. Choose a trusted network or use [USB setup](#usb-setup).

1. **Join `AuxSetup-XXXX`** after power-on. Stay connected even without internet. If no window opens, visit [192.168.4.1](http://192.168.4.1/).
2. **Select home Wi-Fi.** Check the network name, enter its password and tap **Connect**. Use **Rescan** or **Other network…** if needed.
3. **Rejoin home Wi-Fi.** Note the board address first. Tap **Continue** in a system popup or keep the browser tab open. If the page doesn't redirect, open the address you noted.
4. **Sign in to Meiju.** Use the number under **Me → Settings → Linked phone** and the password from **Set login password** in that menu. Tap **Sign in and list ACs**.
5. **Select ACs** by room and device name. Tap **Read AC status**, then **Save and restart** within two minutes. Offline ACs can be saved too.
6. **Save the update code.** Tap **Copy code**, paste it into a password manager and tap **Continue**. You can **Skip for now** and [recover it over USB](#firmware-updates).

Control pauses during setup and resumes after restart. Reach the review screen within ten minutes of the hotspot closing. If time runs out, [reopen setup](#setup-and-reset).

## Check the result

After restart, open the dashboard at `http://BOARD_IP/`. If the address changed, find `midea-aux-guard` on your router or run `python3 board.py lan-status`.

1. Expand an **Online** AC. Note its **Confirmed shutoffs** count. Start heating with the remote.
2. If auxiliary heat was enabled, tap **Refresh** and check **Aux heat off by board** for a new time. Check the setpoint, fan, swing and any active on-unit countdown. Meiju schedules are separate.

The board acts only when the AC reports **power on, Heat mode and auxiliary heat enabled**. **Aux heat setting** shows the enable flag, not instantaneous power consumption. Only a successful readback with the other settings verified updates the board’s shutoff time and count.

**Activity since boot** shows the latest power-on, power-off and setpoint change for each AC. The browser converts observations to local time. They can lag a button press or miss brief changes between replies. The board cannot identify the remote, app or timer as the source. The first reply after connecting sets a baseline. Only a setpoint change while on in the same temperature-controlled mode counts.

The board keeps one entry per event type in RAM. Restarting clears these entries and counts. A dash means no event was observed. Offline ACs retain their last response time and activity. Live readings such as indoor temperature are hidden until the AC replies again.

**Conflicting commands** — The command includes power and other settings. It can overwrite a shutdown or adjustment made between the read and write. Verification cannot undo that conflict.

<details>
<summary>Offline devices, missing credentials and delayed shutoffs</summary>

- **Offline** — The board discovers ACs by ID about every 45 seconds and reconnects automatically. Allow UDP broadcasts on 6445 and 20086 and TCP connections to ACs on 6444.
- **Missing credentials** — Reopen setup and sign in to the account linked to that AC. The board merges by device ID and retains existing credentials if a new check fails.
- The board queries status on notifications and every 30 seconds. With a countdown it waits for a minute change when possible and skips the command near shutdown. It tries at most twice per event and stops on a settings mismatch.

</details>

## Setup and reset

Press BOOT only after startup. Release it to apply the action. Keep it released while plugging in power or pressing RST.

| Goal | Action | Result |
| --- | --- | --- |
| Restart | Tap RST or EN | Keeps all settings |
| Add Wi-Fi or ACs | Hold BOOT for **3–5 seconds** | Reopens setup and keeps settings. The selected network takes priority. |
| Clear settings | Hold BOOT for **at least 10 seconds** | Clears networks, ACs and the update code. Keeps firmware and starts [setup](#quick-start). |

## Firmware updates

Each method writes the application to the inactive slot and keeps Wi-Fi, AC profiles and the original update code. Leave power connected. Use only trusted firmware. The board checks image integrity and the project name, but cannot authenticate the publisher.

### From the board's status page

1. Download the **`-ota.bin`** application from [Releases](https://github.com/xufan6/midea-aux-guard/releases/latest).
2. On the same LAN, open `http://BOARD_IP/` and expand **Update firmware**.
3. Select the file, paste the `AG1-` code and click **Update and restart**.

**Use HTTP only on a trusted LAN.** Anyone monitoring or tampering with this connection could capture the reusable upload token or modify the firmware. Status remains public on the LAN. The upload requires authorization. Keep the service off the internet.

### From a computer over USB

Connect the running S3 with a USB data cable and close serial monitors. In desktop Chrome or Edge open the [USB updater](https://xufan6.github.io/midea-aux-guard/), click **Update and keep settings**, select the S3 port and confirm the version. The page downloads and checks the application, then sends it over USB. Physical USB access authorizes the update. No code or BOOT press is needed.

Both pages wait for **Verified after restart**. Even for the same version, verify that the active slot changed between `ota_0` and `ota_1`. If the connection drops, check the board's current address and status before retrying.

### HTTPS CLI

Use the Release application image and `board.py` from the source archive on the same LAN. Substitute your filename. The CLI prompts privately for the code and verifies the certificate fingerprint before upload.

```sh
python3 board.py ota midea-aux-guard-s3-v0.3.2-ota.bin
python3 board.py lan-status
```

Check the version and active slot after restart. Append `--host BOARD_IP` if broadcasts are blocked.

**Lost the code?** Connect over USB, close serial monitors and run `python board.py ota-code` in a private terminal with [pyserial installed](#build-from-source). Reconfiguration and updates preserve the code. Clearing settings invalidates it.

## Privacy and credentials

**Settings are stored in plaintext in flash** (`nvs=plain`). Restrict physical and USB access. A reset does not securely erase flash or remove copies from your computer.

| Location | Contents |
| --- | --- |
| Board flash · `midea_guard/setup` | Wi-Fi names and passwords, full AC IDs, models, device and room names, V3 tokens and keys |
| Board flash · `midea_guard/ota` | HTTPS private key, certificate and upload token. The private key stays on the board. |
| Your saved update code | Certificate fingerprint and upload token. Anyone with the code and network access can update this board. Keep it private. |

During setup the raw Meiju password stays in the browser. The board forwards sign-in data without storing it. Wi-Fi passwords, sign-in data, AC credentials and the first update code travel over local HTTP. Anyone who can reach the setup page can change settings during enrollment.

The dashboard and `/status` need no login. Anyone on the LAN can see names, ID suffixes, readings and recent activity. Passwords, keys and update codes are omitted. Keep them off the public internet.

## Build from source

GitHub Actions tests and builds pushes to `main` and pull requests. A version tag matching the project version in `CMakeLists.txt` (for example, `v0.3.2`) publishes both images and `SHA256SUMS` to Releases and updates the USB installer. To check both downloads, put the three files in one directory and run `shasum -a 256 -c SHA256SUMS`.

Use Python 3.12+ in the repository root. Repeat the last command after editing the web pages.

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
python tools/prepare_web.py
```

In a second terminal, activate ESP-IDF (tested with 6.1.1). Replace `PORT` with your USB serial port. A blank board needs the full `flash` step.

```sh
idf.py build
idf.py -p PORT flash
```

## USB setup

Use the Python environment above. You can omit `--port PORT` when only one board is connected.

| Task | Command |
| --- | --- |
| Set up Wi-Fi and ACs interactively | `python onboarding.py --port PORT` |
| Add Wi-Fi | `python board.py --port PORT wifi`. Add `--replace` to replace the entire network list. |
| Open the setup hotspot | `python board.py --port PORT portal` |
| Clear settings | `python board.py --port PORT reset` and confirm with uppercase `RESET` |

<details>
<summary>File imports and exports</summary>

Edit private copies of the templates. They contain plaintext credentials. Keep them out of Git and use file mode `0600` on POSIX systems.

- [AC template](examples/devices.example.json) — Import with `python onboarding.py --profiles devices.private.json`. Export from Meiju with `python onboarding.py --export devices.private.json`. The export excludes Wi-Fi and OTA settings and does not read the board.
- [Wi-Fi template](examples/wifi.example.yaml) — Use `python onboarding.py --wifi-file wifi.private.yaml` during initial setup or `python board.py wifi --file wifi.private.yaml` afterward.

</details>

<details>
<summary>Development and testing</summary>

- With a C++17 compiler installed, run `python -m unittest discover -s tests -v`.
- After generating the web pages and installing Playwright and Chromium, run `node tests/setup_browser.cjs`. After `idf.py build merge-bin` and `python tools/package_release.py`, run `node tests/update_browser.cjs`.

</details>

[Related projects](RELATED.md) · [MIT license](LICENSE) · [Third-party notices](THIRD_PARTY_LICENSE.md) · Independent project, unaffiliated with Midea.

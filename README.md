# Midea Aux Guard

[简体中文](README.zh-CN.md) · [Web installer](https://xufan6.github.io/midea-aux-guard/) · [ESPHome external component](components/midea_aux_guard)

**Turn on heating with your remote or Meiju. An ESP32 switches off auxiliary electric heat over your LAN.** If adjusting the temperature turns it back on, the board checks again and switches it off. Daily control runs locally without Home Assistant, an IR transmitter or any modifications to the AC.

On the [Midea KFR-35GW/WCBD3@](https://assets.midea.com/ImageStore/109102/instructions/4294219d6ec7a290e8b6556edf3f1ac1.pdf#page=9), the auxiliary heater draws **1,050 W** at rated power, or **1.05 kWh** per hour of operation. Savings depend on heater runtime. Rooms may warm up more slowly in cold weather.

## Three steps to get started

Setup, Status and the USB installer use English or Simplified Chinese based on your browser preferences. Switch with **中文** or **EN** at the top of the page. The serial port picker and installation dialogs may use a different language.

Use a **4 MB ESP32-C3 or ESP32-S3 SuperMini** with Midea V3 LAN air conditioners. The board needs 2.4 GHz Wi-Fi. Keep it and the ACs on a trusted LAN that allows broadcasts and direct communication.

### 1. Install from a browser

**Already flashed?** Start at step 2 on your phone. For a new installation, connect the board by USB data cable. In desktop Chrome or Edge, open the [web installer](https://xufan6.github.io/midea-aux-guard/), click **Install and erase settings** and select the serial port. **Web installation erases all flash**, including saved credentials and the storage binding. Hardware eFuse keys survive.

> **Upgrading from v0.4.0?** The partition layout changed in v0.5.0. Use the web installer or a [clean USB installation](#local-build), then repeat setup. Direct OTA from v0.4.0 is unsupported. For updates on the same layout, use **Status → Firmware updates** to keep your settings.

### 2. Connect Wi-Fi and choose storage on your phone

Join the open **AuxSetup** hotspot and stay connected if your phone reports no internet. If no page appears, open [192.168.4.1](http://192.168.4.1/). Setup runs over HTTP, so use a trusted location.

**Choose storage before entering your Wi-Fi password.** New boards default to plaintext. During startup checks the board shows an estimated wait and enables encryption or key reuse once ready. You can connect without encryption right away.

| What you see | What to do |
| --- | --- |
| **Encrypt saved credentials** | Optional. Select it and tap **Request encryption**. This **permanently uses one eFuse key slot**. When the countdown appears, keep power on and tap BOOT once within 60 seconds. After restart, rejoin AuxSetup and check for **Saved credentials are encrypted**. |
| **Saved credentials are encrypted** | Continue with Wi-Fi. A 10-second BOOT reset keeps the existing key and binding. |
| **Reuse KEY…** | Check [Key reuse](#key-reuse) first. If you recognize the slot, confirm it and stay on AuxSetup. The same page resumes setup without a button press or restart. |

**Connect home Wi-Fi.** Select your network, enter its password and tap **Connect**. The board saves Wi-Fi only after the router assigns an IPv4 address. If authentication fails or no address arrives within 30 seconds, retry. If your phone disconnects during a channel change, rejoin AuxSetup and reload [192.168.4.1](http://192.168.4.1/).

**Copy the setup link.** At **Wi-Fi connected**, tap **Copy link and continue** to copy the IP link and close AuxSetup. If copying is blocked, press and hold the link to copy it, then tap **I copied the link · Close hotspot**. Copy again if the IP changes. The hotspot closes within 90 seconds of connecting or 5 minutes of boot, whichever comes first.

### 3. Sign in to Meiju and choose ACs

Return to home Wi-Fi. A regular browser will try to continue automatically. If the system popup closes, paste the copied link in a browser or use [Meiju setup](http://midea-aux-guard.local/setup) as a fallback. The account is usually the phone number under **Me → Settings → Linked phone** in Meiju. Set a login password on that screen if you use SMS.

Tap **Sign in and list ACs**. All ACs start selected. The board checks each one in the background and shows the result beside its name without changing any settings. Adjust the selection and tap **Save N ACs and restart**. Only this tap saves ACs. **Status** opens after restart.

The board holds **up to eight ACs** and merges by device ID. Unchecking an existing AC keeps it on the board. ACs without a LAN reply or credentials can still be saved. Existing credentials stay intact if Meiju returns none. An AC without saved credentials needs them before the board can control it. Sign in again later to add them.

## Check operation

Start heating with your remote. In Meiju, check that auxiliary heat is off and the setpoint, fan speed, swing and timers are unchanged. Open [Status](http://midea-aux-guard.local/) and expand the AC to see **Confirmed shutoffs** and the latest power and temperature changes since boot. The `aux_heating` flag shows whether the feature is enabled. It cannot tell you how much power the heater is drawing.

- The board discovers ACs every 45 seconds and follows their IDs across IP changes. It queries on notifications and every 30 seconds as a fallback.
- It sends an explicit off command only while the AC is on, heating and reporting auxiliary heat enabled. It includes the current settings and timers, skips imminent shutdown and counts a shutoff only after a matching readback.
- It tries at most twice while those conditions persist and stops on a settings mismatch. Using the remote during a write can still cause a conflict.

## BOOT and firmware updates

Keep power connected. Press BOOT alone and release to trigger an action.

| Hold time | Action |
| --- | --- |
| Tap | Confirm a pending first-time encryption request on AuxSetup, or allow one manual OTA upload on home Wi-Fi for up to 10 minutes |
| 3 seconds | Reopen Meiju setup on home Wi-Fi for 10 minutes |
| 10 seconds | Clear Wi-Fi and AC credentials and restart setup, keeping encryption and the original slot if enabled |

Power-cycle the board to reopen an expired 5-minute hotspot. At startup, a saved network has 90 seconds to connect before hotspot fallback. If `.local` fails, use the board’s IP address from your router.

Use **Status → Firmware updates** for upgrades. Plaintext and encrypted storage share one channel per chip. Compatible OTA preserves settings and the binding, writes the other partition and supports rollback on boot failure. Keep power on and wait at least 45 seconds after restart before checking the version and active partition.

- **Official update** — Tap **Check for updates**, review the version and tap **Install v…**. The board downloads on demand from a fixed HTTPS source with no button press needed.
- **Local upload** — Under **Upload an OTA file**, select the matching `.ota.bin`, tap BOOT, check the countdown and tap **Upload and restart**. Starting a transfer consumes the grant, and disconnection or restart closes it. Never upload a `.factory.bin` here.

## Storage and privacy

On [Status](http://midea-aux-guard.local/), **Credential storage** shows **Plaintext in flash** or the actual encrypted slot, such as **Encrypted · KEY0**.

- **On the board** — `guard_secure` holds the Wi-Fi name and password, AC IDs, names, rooms, Tokens and Keys. Encryption uses hardware HMAC to derive NVS keys automatically. `guard_meta` stores the binding and transaction state in plaintext. The browser processes the Meiju password. The board forwards requests over HTTPS without saving your account, password or session.
- **Setup hotspot** — Nearby devices could intercept your Wi-Fi password or submit Wi-Fi or key reuse requests. AuxSetup never forwards internet traffic. Meiju enrollment, Status and OTA are unavailable until it closes.
- **Home LAN** — Local pages require no controller login. Account details, sign-in data and AC credentials travel over HTTP. Other devices can view names and activity, access enrollment while open, request official updates or upload first during the manual update window.
- **Firmware** — Encryption protects a flash copy at rest. Replacement firmware on the original board can still read credentials. The project uses no firmware signing, Secure Boot or whole-flash encryption. Install only trusted builds.

### Key reuse

A full erase removes settings and the binding. The eFuse key survives, but it cannot restore those settings. Reuse is offered only when both partitions are blank and the detected HMAC slots are fully protected. **HMAC_UP cannot identify the project that created the key.** Stop if unsure.

Select the known Aux Guard slot if several appear. Tap **Reuse KEY…** and stay on AuxSetup. Once the board verifies both the encrypted record and binding, the same page shows **Saved credentials are encrypted**. No BOOT press, restart, backup or eFuse write is needed. Re-enter your settings or restore a private backup from this board.

If startup checks are running, wait for the button to become available, then tap it once. If the reply is lost, reload [192.168.4.1](http://192.168.4.1/) on AuxSetup. Verification errors, incomplete writes, damaged bindings or residual unbound credentials stop setup. Preserve the flash for diagnosis.

## Local build

Use ESPHome 2026.12.0, ESP-IDF 6.1.1 and the [shared partition table](partitions.csv). Universal builds use a clean checkout without private files.

```sh
python3.12 -m venv .venv
.venv/bin/python -m pip install 'esphome==2026.12.0'
python3.12 -m venv .venv-web
.venv-web/bin/python -m pip install -r requirements.txt
.venv-web/bin/python tools/prepare_web.py
.venv/bin/esphome compile aux-guard.yaml
.venv/bin/esphome compile aux-guard-c3.yaml
.venv/bin/python tools/package_firmware.py
.venv/bin/python tools/build_site.py
python3 -m http.server 8000 --bind 127.0.0.1 --directory _site
```

Open [localhost:8000](http://localhost:8000/) on your computer. For one target, compile only [C3](aux-guard-c3.yaml) or [S3](aux-guard.yaml) and skip packaging and site generation.

**Manual USB installation with esptool**

- **Blank board** — Write the matching `.factory.bin` at address 0.
- **Clean reinstall** — Verify the target port. Run `esptool erase-flash` first, then write the factory image. An ordinary [write-flash](https://docs.espressif.com/projects/esptool/en/latest/esp32c3/esptool/basic-commands.html) erases only affected sectors. These factory images end before `guard_secure` and `guard_meta`, so old credentials and the binding may remain.
- **Keep settings** — Use compatible OTA from Status. Never rely on a factory write to preserve settings.

### External component and tests

- **External component** — [Minimal YAML](minimal.yaml) runs independently on a blank board. Copy the [template](examples/secrets.example.yaml) to `secrets.yaml`, and optionally run `.venv-web/bin/python tools/meiju_secrets.py` to retrieve AC credentials. This example compiles secrets into flash outside the encrypted store, so keep configuration, caches and binaries private.
- **Automated tests** — [Actions](.github/workflows/firmware.yml) runs `.venv/bin/python tests/virtual_efuse.py` before compilation to check virtual slot protection and repeated write rejection on both chips. It never opens a port or tests hardware HMAC.
- **Hardware tests** — Both targets compile. A C3 retained encryption after a BOOT reset. After a full flash erase, the C3 reused its original protected slot without rebooting. Phone setup completed and the saved ACs were verified after restart. The eFuse state was unchanged. A remote-control heating test confirmed auxiliary heat switched off with the same setpoint, fan speed and swing. No on-unit timer was active in that run.
- **Simulation** — Automated tests cover first-time encryption confirmation, multiple slots, the startup countdown, clipboard handling and redirects. This run used an existing key and did not test those interactions on a phone or run on S3 hardware.

[Related projects](RELATED.md) · [MIT license](LICENSE) · [Third-party notices](THIRD_PARTY_LICENSE.md)

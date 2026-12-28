# Related Midea LAN projects

For a dedicated auxiliary heat controller, three questions matter. Can it run unattended? Can it explicitly disable auxiliary heat? Does it read the AC again to verify the countdown and other settings?

| Project | Documented capabilities | Relevance |
| --- | --- | --- |
| [midea_ac_lan](https://github.com/wuwentao/midea_ac_lan/blob/main/doc/AC_hans.md) | Home Assistant integration exposing `aux_heating` and `aux_heat_mode` on supported models | A starting point for an automation in an existing Home Assistant installation |
| [midea-esp32-thermostat](https://github.com/setownley/midea-esp32-thermostat) | Standalone ESP32-C3 thermostat that switches a portable AC on and off over Wi-Fi | Similar hardware and unattended operation |
| [Freedea](https://github.com/insunaa/freedea) | ESP32-C3 e-ink remote with multi-AC discovery, V2/V3 support and a web portal | Device selection and credential setup |
| [ESP32-AC](https://github.com/christiandt/ESP32-AC) | Local control including Midea PortaSplit, with computer-assisted setup and a device hotspot | Credential transfer and protocol testing |
| [coolth-cpp](https://github.com/a904guy/coolth-cpp) | C++ LAN library for discovery, V2/V3 sessions, control and state queries | Independent implementation for protocol comparison |
| [midea-lan](https://github.com/wuwentao/midea-lan) | Python LAN library and command-line tools | Protocol reference and desktop diagnostics |
| [midea-local](https://github.com/midea-lan/midea-local) | Python library with Meiju account and device credential support | Used by the setup CLI |

The public documentation reviewed here did not identify a standalone ESP32 product combining automatic auxiliary heat shutoff, preservation of the on-unit countdown and readback of the other settings. This comparison covers published features. We have not tested each project on hardware.

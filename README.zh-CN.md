# Midea Aux Guard · 空调辅热管家

[English](README.md) · [网页刷机](https://xufan6.github.io/midea-aux-guard/) · [ESPHome 外部组件](components/midea_aux_guard)

**照常用遥控器或美居开制热，ESP32 自动关闭电辅热。** 如果调温后辅热再次开启，板子会再次关闭。日常控制只走局域网，无需拆机、红外模块或 Home Assistant。

以[美的 KFR-35GW/WCBD3@](https://assets.midea.com/ImageStore/109102/instructions/4294219d6ec7a290e8b6556edf3f1ac1.pdf#page=9) 为例，电辅热额定功率 **1,050 W**，按额定功率运行一小时耗电 **1.05 度**。实际节电量取决于加热器运行时间。寒冷天气下关闭辅热可能让升温变慢。

## 三步上手

使用 **4 MB 的 ESP32-C3 或 ESP32-S3 SuperMini** 和支持美的 V3 局域网协议的空调。板子需连接 2.4 GHz Wi-Fi，与空调在同一可信局域网内，允许广播和设备间直接通信。

### 1. 网页刷机

**已刷好固件？** 直接用手机从第 2 步开始。首次刷机请用 USB 数据线连接电脑，在桌面版 Chrome 或 Edge 打开[网页刷机](https://xufan6.github.io/midea-aux-guard/)，点击 **Install and erase settings** 并选择板子的串口。**网页安装会清空整片 Flash**，包括 Wi-Fi、空调凭据和存储绑定。eFuse 硬件密钥仍保留。

> **从 v0.4.0 升级**　v0.5.0 更换了分区布局。请用网页刷机或通过 [USB 彻底重装](#本地构建)，然后重新配网、录入空调。v0.4.0 不支持直接 OTA。分区布局相同的兼容版本可通过 **Status → Firmware updates** 升级并保留配置。

### 2. 手机配网并选择存储方式

连接免密热点 **AuxSetup**，手机提示无互联网时保持连接。若未弹出页面，请打开 [192.168.4.1](http://192.168.4.1/)。配网页面使用 HTTP，请在可信环境下操作。

**输入 Wi-Fi 密码前，先看页面上的存储提示。** 新板默认明文保存。启动检查期间，页面会显示预计剩余时间。板子确认就绪后，加密或复用按钮会自动启用。普通明文配网无需等待。

| 页面显示 | 怎么操作 |
| --- | --- |
| **Encrypt saved credentials** | 可选。勾选后点 **Request encryption**。首次启用会**永久占用一个 eFuse 密钥槽，无法撤销**。看到倒计时后保持供电，60 秒内单独短按 BOOT 一次。重启后重连 AuxSetup，确认显示 **Saved credentials are encrypted**。 |
| **Saved credentials are encrypted** | 直接配网。长按 BOOT 10 秒重置后，原密钥和绑定仍在。 |
| **Reuse KEY…** | 先看[原槽复用](#原槽复用)。确认槽位来源后再点，保持连接 AuxSetup。同一页会继续配网，无需按键或重启。 |

**连接家庭 Wi-Fi。** 选择网络，输入密码并点 **Connect**。板子取得路由器分配的 IPv4 地址后才会保存 Wi-Fi。若密码错误或 30 秒内未取得地址，请按提示重试。若切换信道导致手机断开，重连 AuxSetup 并刷新 [192.168.4.1](http://192.168.4.1/)。

**复制录入链接。** 看到 **Wi-Fi connected** 后，点 **Copy link and continue**，复制带实际 IP 的链接并关闭热点。若复制受阻，长按链接手动复制，再点 **I copied the link · Close hotspot**。IP 变化后请重新复制。热点最多再保留 90 秒，总时限为开机后 5 分钟。

### 3. 登录美居并选择空调

切回家庭 Wi-Fi。普通浏览器会尝试自动跳转。若系统弹窗关闭，请在浏览器粘贴刚复制的链接，或使用备用入口[美居录入页](http://midea-aux-guard.local/setup)。账号通常是美居 App **我的 → 设置 → 绑定手机** 中的手机号。平时使用短信登录的话，请在同一页面通过 **设置登录密码** 设置密码。

点 **Sign in and list ACs**。列表默认全选，每台空调旁会显示后台只读检查的结果。调整勾选后，点一次 **Save N ACs and restart** 才会保存空调。重启后自动打开 **Status**。

板上**最多保存 8 台空调**，按设备 ID 合并。取消勾选不会删除已有设备。离线或缺凭据的空调也能保存。若美居未返回凭据，板子会保留已有凭据。没有可用凭据的空调需重新登录补齐后才能自动控制。

## 查看运行状态

用遥控器开制热，在美居里确认电辅热已关闭，并核对设定温度、风速、摆风和定时。打开 [Status](http://midea-aux-guard.local/)，展开空调可查看本次启动以来确认关辅热的次数（**Confirmed shutoffs**）及最近的开关机、调温记录。`aux_heating` 表示辅热是否启用，无法据此判断加热器此刻的功耗。

- 板子每 45 秒发现一次设备，按 ID 跟踪 IP 变化。收到通知后查询状态，另每 30 秒查询一次兜底。
- 仅在空调开机制热且辅热启用时，板子才发送明确的关闭指令，并带上当前设置和定时。临近关机时跳过。读回确认辅热已关、其他设置和定时保持后才计数。
- 条件持续满足时最多尝试两次，发现设置不一致就停止。读写期间同时使用遥控器仍可能造成冲突。

## BOOT 按键与固件更新

保持通电，单独按 BOOT 并松开即可触发对应操作。

| 按住时长 | 操作 |
| --- | --- |
| 短按 | 在 AuxSetup 热点下确认待处理的首次加密申请，或在家庭 Wi-Fi 下开放一次最长 10 分钟的手动 OTA 上传窗口 |
| 3 秒 | 在家庭 Wi-Fi 下重新开放美居录入 10 分钟 |
| 10 秒 | 清空 Wi-Fi 和空调凭据并重启配网，若已启用加密则保留加密状态与原槽位 |

热点 5 分钟超时后可重新上电开启。开机后已保存的网络有 90 秒连接时间，超时仍未连上则回退到 AuxSetup 热点。若 `.local` 无法访问，可改用路由器显示的板子 IP 地址。

升级通过 **Status → Firmware updates** 完成。同一芯片的明文和加密模式共用一个更新通道。兼容的 OTA 保留配置和绑定，写入另一分区，并在启动失败时支持回滚。保持供电，重启后请至少等待 45 秒再核对版本和当前分区。

- **官方更新**　点击 **Check for updates**，核对版本后点击 **Install v…**。板子按需从固定 HTTPS 地址下载，无需按键。
- **本地上传**　在 **Upload an OTA file** 下选择对应芯片的 `.ota.bin`，短按 BOOT，看到倒计时后点击 **Upload and restart**。开始传输即消耗本次授权，断网或重启也会关闭窗口。切勿在此上传 `.factory.bin`。

## 存储与隐私

在 [Status](http://midea-aux-guard.local/) 的 **Credential storage** 查看实际存储方式。明文显示 **Plaintext in flash**，加密时显示实际槽号，例如 **Encrypted · KEY0**。

- **板上存储**　`guard_secure` 保存 Wi-Fi 名称和密码、空调 ID、设备名、房间、Token 和 Key。启用加密后，硬件 HMAC 自动派生 NVS 密钥。`guard_meta` 以明文保存绑定和写入状态。美居密码在浏览器处理，板子通过 HTTPS 转发请求，不保存账号、密码或会话。
- **配网热点**　附近的人可能监听 Wi-Fi 密码，或提交配网和密钥复用请求。热点不转发上网，关闭前不开放美居录入、Status 和 OTA。
- **家庭局域网**　本地页面无需板端登录。美居账号、登录数据和空调凭据通过 HTTP 传输。其他设备可查看名称与动作、在录入期间访问配置页、请求官方更新，或在手动上传窗口内抢先上传。
- **固件来源**　加密只保护静态 Flash 副本。替换固件在原板上运行时仍能读取凭据。项目未启用固件签名、Secure Boot 或整片 Flash 加密，请只安装可信固件。

### 原槽复用

整片擦除会删除配置和绑定，eFuse 密钥仍在。只有两个分区都已擦空且检测到的 HMAC 槽位保护完整时，页面才提供复用。**仅凭 HMAC_UP 用途无法判断密钥属于哪个项目。** 来源不明时请停止操作。

有多个槽位时，手动选择之前用于 Aux Guard 的槽。点 **Reuse KEY…**，保持连接 AuxSetup。板子核对加密记录和绑定后，同一页会显示 **Saved credentials are encrypted**。无需按 BOOT、重启或提供旧备份，也不会写入 eFuse。原配置需重新录入或从同板私有备份恢复。

若启动检查尚未完成，等按钮可用后点一次即可。若未收到确认，在 AuxSetup 下刷新 [192.168.4.1](http://192.168.4.1/)。验证失败、写入未完成、绑定损坏或存在未绑定的残留凭据时，配网会停止。请保留 Flash 内容以便排查。

## 本地构建

使用 ESPHome 2026.12.0、ESP-IDF 6.1.1 和[共用分区表](partitions.csv)。通用固件请使用不含私有文件的干净源码。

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

用电脑浏览器打开 [localhost:8000](http://localhost:8000/)。只构建单个目标时，仅编译 [C3](aux-guard-c3.yaml) 或 [S3](aux-guard.yaml)，跳过打包和建站即可。

**用 esptool 手动刷机**

- **空白板**　将对应芯片的 `.factory.bin` 写入地址 0。
- **彻底重装**　核对目标串口，先运行 `esptool erase-flash` 整片擦除，再写入工厂镜像。普通 [write-flash](https://docs.espressif.com/projects/esptool/en/latest/esp32c3/esptool/basic-commands.html) 只擦除写入涉及的扇区。这两款工厂镜像都未覆盖末尾的 `guard_secure` 和 `guard_meta`，直接写入可能留下旧凭据和绑定。
- **保留配置**　请从 Status 使用兼容的 OTA 升级。直接写入工厂镜像无法保证保留配置。

### 外部组件与测试

- **外部组件**　[精简示例](minimal.yaml) 可在空白板独立运行。按[模板](examples/secrets.example.yaml) 创建 `secrets.yaml`，也可运行 `.venv-web/bin/python tools/meiju_secrets.py` 获取空调凭据。该示例将凭据编入 Flash 且不在上述加密存储区保护范围内，请妥善保管配置、缓存和固件。
- **自动测试**　[Actions](.github/workflows/firmware.yml) 在编译前运行 `.venv/bin/python tests/virtual_efuse.py`，检查两款芯片的虚拟槽位保护和重复写入拒绝。该测试不打开串口，也不测试硬件 HMAC。
- **真机验证**　两款固件均已编译。C3 长按 BOOT 重置后保留加密。整片擦除后，C3 免重启复用原槽，手机完成配网和录入，重启后已核对空调配置。eFuse 状态未变。遥控器开制热后，板子自动关闭辅热并读回确认，设定温度、风速和摆风保持不变。此次没有运行中的机身倒计时。
- **模拟验证**　短按首次加密、多槽选择、启动倒计时、复制链接与页面跳转均有自动化测试。本轮使用已有密钥，未单独核实这些手机交互，也未用 S3 真机验收。

[相关项目](RELATED.md) · [MIT 许可](LICENSE) · [第三方声明](THIRD_PARTY_LICENSE.md)

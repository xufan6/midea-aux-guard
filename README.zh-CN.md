# Midea Aux Guard · 空调辅热管家

**本地 ESPHome 实验版 · v0.4.0**　可以[编译独立固件](#从源码刷机)，也可以[复用外部组件](#esphome-外部组件)。公开网页刷机和 Releases 仍提供稳定版。

[English](README.md) · [首次刷机](#首次刷机) · [首次配网](#首次配网) · [重新配网与重置](#重新配网与重置) · [固件升级](#固件升级) · [从源码刷机](#从源码刷机)

**照常用遥控器或美居开制热，ESP32-S3 自动关掉电辅热。** 部分美的挂机开制热时默认启用辅热，调温后还可能再次开启。板子会持续检查，日常控制只走局域网，无需改装空调、加装红外模块或安装 Home Assistant。

以[美的 KFR-35GW/WCBD3@](https://assets.midea.com/ImageStore/109102/instructions/4294219d6ec7a290e8b6556edf3f1ac1.pdf#page=9) 为例，电辅热额定功率为 **1,050 W**，按额定功率工作一小时就用 **1.05 度电**。辅热按需工作，实际节电量取决于加热器运行时间。低温时关闭辅热可能让房间升温变慢。

## 使用条件

- ESP32-S3 SuperMini（4 MB 闪存）和支持美的 V3 局域网协议的空调。仅在部分机型上实测过，请先[确认控制效果](#确认辅热已关闭)。
- 板子与空调连接同一个允许设备互访的 2.4 GHz Wi-Fi。登录美居需要互联网。最多保存 8 台空调和 8 组网络，IP 变化后自动重连。

## 首次刷机

**首次安装会清除 Wi-Fi、空调凭据和升级码。** 已配网的板子请用[固件升级](#固件升级)。

先按下方步骤编译。用 USB 数据线连接空白 S3，确认串口后，用 esptool 将本地 `dist/*-factory.bin` 完整镜像写入 `0x0`。找不到串口时，按住 BOOT，短按 RST，松开 BOOT 后重新连接。重启后进行[首次配网](#首次配网)。

## 首次配网

已刷好固件的板子只需手机或电脑浏览器。

> 设置热点免密，配网页使用 HTTP。请在可信环境操作，或选择 [USB 配置](#usb-配置)。

1. **连接板子**　上电后连接 `AuxSetup-XXXX`，提示无互联网时保持连接。没弹窗就打开 [192.168.4.1](http://192.168.4.1/)。
2. **选择家庭 Wi-Fi**　核对网络名，输入密码，点 **Connect**。找不到时点 **Rescan** 或选 **Other network…**。
3. **切回家庭 Wi-Fi**　记下板子地址。系统弹窗中点 **Continue**，普通浏览器保留标签页。切回后若未自动跳转，打开刚才的地址。
4. **登录美居**　账号通常是美居 App **我的 → 设置 → 绑定手机** 中的手机号。请使用同一页 **设置登录密码** 中设定的密码。点 **Sign in and list ACs**。
5. **选择空调**　按房间和设备名勾选，点 **Read AC status**，在两分钟内点 **Save and restart**。离线设备也可以保存。
6. **保存升级码**　点 **Copy code**，存入密码管理器后点 **Continue**。也可选 **Skip for now**，以后[用 USB 找回](#固件升级)。

配网时自动控制暂停，重启后恢复。热点关闭后 10 分钟内需进入确认页，超时可[重新配网](#重新配网与重置)。

## 确认辅热已关闭

重启后，在浏览器打开板子的地址（`http://BOARD_IP/`）查看状态。若地址变了，在路由器里查找 `midea-aux-guard`，或运行 `python3 board.py lan-status`。

1. 展开显示 **Online** 的空调，记下该设备的 **Confirmed shutoffs**（已确认关闭次数），用遥控器开制热。
2. 如果辅热已启用，点 **Refresh**，查看 **Aux heat off by board**（板子最近一次关闭辅热）是否出现新时间。核对设定温度、风速和摆风，检查机内倒计时是否继续递减。美居云端日程独立运行。

只有空调**已开机、处于制热模式且启用了辅热**，板子才会发送关闭指令。**Aux heat setting** 表示辅热开关状态，无法判断加热器此刻是否耗电。板子读回确认辅热已关、其他设置符合预期后才更新时间和次数。

**Activity since boot** 分别显示每台空调最近一次开机、关机和调温。时间由浏览器按本地时区换算，表示板子发现变化的时刻，可能晚于按键，也可能漏掉两次回包之间的短暂变化。板子无法区分遥控器、美居或定时触发。首次连接和重连时仅建立基准。只有连续开机、模式相同且支持调温时，设定温度变化才记为调温。

每类动作只在内存中保留最近一次，板子重启后记录和计数清零。横线表示尚无记录。空调离线后保留 **Last response**（最后回包时间）和动作记录，室内温度等实时数据在重新收到回包后恢复显示。

**操作冲突**　指令包含电源和其他设置。若恰好在读写之间关机或调温，手动操作可能被覆盖，读回无法撤销。

<details>
<summary>设备离线、缺少凭据或关辅热有延迟</summary>

- **Offline**　板子约每 45 秒按设备 ID 发现空调并自动重连。检查路由器是否允许 UDP 6445、20086 广播和到空调的 TCP 6444 连接。
- **Missing credentials**　重新配网并登录绑定该空调的账号。按设备 ID 合并时，未验证的新凭据不会覆盖旧凭据。
- 收到通知后立即查询，平时每 30 秒查询一次。有倒计时时会尽量等分钟数变化，临近定时关机时跳过。每轮最多尝试两次，设置异常就停止重试。

</details>

## 重新配网与重置

正常上电后再按 BOOT，松手生效。不要按住 BOOT 插电或同时按 RST。

| 目的 | 操作 | 结果 |
| --- | --- | --- |
| 重启 | 短按 RST 或 EN | 保留全部配置 |
| 添加 Wi-Fi 或空调 | 按住 BOOT **3–5 秒**后松开 | 保留配置，重新开启热点。新选的 Wi-Fi 优先，其他网络备用 |
| 清空配置 | 按住 BOOT **至少 10 秒**后松开 | 清除 Wi-Fi、空调资料和升级码，保留固件，重新进入[首次配网](#首次配网) |

## 固件升级

以下方法都把应用写到备用分区，保留 Wi-Fi、空调资料和原升级码。升级期间请保持供电。板子检查镜像完整性和项目名，无法验证发布者身份，请只用可信来源的固件。

### 板载状态页

1. 使用本地 `dist/` 中以 **`-ota.bin`** 结尾的应用镜像。完整镜像仅用于空白板。
2. 手机或电脑接入同一局域网，打开 `http://BOARD_IP/`，展开 **Update firmware**。
3. 选择文件，粘贴 `AG1-` 开头的升级码，点 **Update and restart**。

**仅在可信局域网内使用 HTTP。** 监听或篡改连接的人可能截获可重复使用的上传令牌或替换固件。状态读取免登录，写入需要授权。请勿将接口映射到公网。

### 电脑 USB 网页升级

[编译打包](#从源码刷机)后，在仓库根目录运行 `python -m http.server 8000 --bind 127.0.0.1 --directory _site`。用电脑 Chrome 或 Edge 打开[本机刷机页面](http://localhost:8000/)，关闭串口监视器，点 **Update and keep settings**，核对 S3 串口和版本。通过 USB 实物接入即可升级。

两个页面都要等到 **Verified after restart**。即使版本相同，活动分区也应在 `ota_0` 和 `ota_1` 之间切换。

### HTTPS 命令行

电脑接入同一局域网，按提示输入升级码，输入时不回显。CLI 核对 TLS 证书指纹后上传应用镜像。

```sh
python board.py ota dist/midea-aux-guard-s3-v0.4.0-ota.bin
python board.py lan-status
```

重启后核对版本和活动分区。若广播受限，可在命令末尾加 `--host BOARD_IP`。

**找回升级码**　用 USB 连接板子，关闭串口监视器，在装有 pyserial 的 [Python 环境](#从源码刷机)中运行 `python board.py ota-code`。终端会显示完整升级码，请勿录屏。重新配网和升级会保留原码，清空配置后旧码失效。

## 隐私与凭据

**配置明文保存在板载闪存中**（`nvs=plain`）。请限制对板子和 USB 的物理访问。重置不会安全擦除整片闪存，也不会删除电脑上的副本。

| 位置 | 保存的内容 |
| --- | --- |
| 板载 `midea_guard/setup` | Wi-Fi 名称和密码，空调完整 ID、型号、设备名、房间名及 V3 Token/Key |
| 板载 `midea_guard/ota` | HTTPS 私钥、证书和上传令牌。私钥留在板上 |
| 用户保存的升级码 | 证书指纹和上传令牌。持码者可在局域网内更新固件，请勿分享 |

网页配网时，美居密码原文留在浏览器，板子不保存账号、登录衍生值或会话。Wi-Fi 密码、登录数据、空调凭据和首次显示的升级码通过本地 HTTP 传输。能访问配网页的人也能修改配置。

状态页和 `/status` 免登录，局域网内可查看房间名、设备名、ID 尾号、实时读数和最近动作，不显示密码、密钥或升级码。请勿映射到公网。

## 从源码刷机

在仓库根目录用 Python 3.12 或更新版本生成内嵌网页。修改网页后重新运行最后一条命令。

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
python tools/prepare_web.py
```

使用 ESPHome 2026.12.0 和原生 ESP-IDF 6.1.1 工具链。ESPHome 可放在单独的 Python 环境，打包命令使用 Python 3.12 或更新版本。若更改了 ESPHome 数据目录，打包时传入实际包含 `firmware.ota.bin` 的目录。

```sh
esphome compile aux-guard.yaml
python tools/package_release.py --esphome-build .esphome/build/midea_aux_guard/build
```

完整镜像、应用镜像和校验值在 `dist/`。独立配置运行在 80 MHz，启用自动浅睡眠。板子自行管理 Wi-Fi、配网热点、USB、Status 和带授权的双分区升级，无需 Home Assistant，YAML 里不用填凭据。固件项目名使用下划线，路由器中显示的主机名为 `midea-aux-guard`。可从 `/status` 中的 `runtime=esphome` 确认运行环境。根目录原生 ESP-IDF 构建和 GitHub 工作流仍面向原应用。

## ESPHome 外部组件

[外部组件](components/midea_aux_guard/) 可共用已有 ESPHome 节点的 `wifi:`。参考[编译示例](tests/guard-core.yaml)，替换为自己的 Wi-Fi 配置，沿用仓库分区表。先用独立版录入空调，组件会从 NVS 的 `midea_guard/setup` 读取资料。记录缺失或无效时，组件停止初始化，不会发控制指令。示例只有测试网络，未启用配网页、Status、Aux Guard USB 和升级服务，请保留 USB 刷机恢复途径。

可选传感器 `online` 和 `confirmed_shutoffs` 分别提供在线台数和本次启动后经读回确认的关辅热次数。`update_interval` 默认每 5 秒从内存发布计数。收到空调通知后会主动查询状态，另有 30 秒兜底查询。此模式也无需 Home Assistant。

## USB 配置

在上面的 Python 环境中运行。只连接一块板时可省略 `--port PORT`。

| 操作 | 命令 |
| --- | --- |
| 交互配网和添加空调 | `python onboarding.py --port PORT` |
| 追加 Wi-Fi | `python board.py --port PORT wifi`，加 `--replace` 会替换全部网络 |
| 开启配网热点 | `python board.py --port PORT portal` |
| 清空配置 | `python board.py --port PORT reset`，输入大写 `RESET` 确认 |

<details>
<summary>文件导入与导出</summary>

只编辑模板的私有副本。文件含明文凭据，请勿提交。POSIX 系统上将权限设为 `0600`。

- [空调模板](examples/devices.example.json)　用 `python onboarding.py --profiles devices.private.json` 导入。用 `python onboarding.py --export devices.private.json` 从美居导出空调资料。导出不读取板子，不含 Wi-Fi 和 OTA 配置。
- [Wi-Fi 模板](examples/wifi.example.yaml)　首次配网用 `python onboarding.py --wifi-file wifi.private.yaml`，之后用 `python board.py wifi --file wifi.private.yaml`。

</details>

<details>
<summary>开发与测试</summary>

- 安装 C++17 编译器后，运行 `python -m unittest discover -s tests -v`。
- 生成网页并安装 Playwright 和 Chromium 后，运行 `node tests/setup_browser.cjs`。本地打包后，可用 `node tests/update_browser.cjs` 测试升级流程。

</details>

[社区项目对比](RELATED.md) · [MIT 许可证](LICENSE) · [第三方声明](THIRD_PARTY_LICENSE.md) · 本项目独立开发，与美的官方无隶属关系。

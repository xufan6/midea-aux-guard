# Midea Aux Guard · 空调辅热管家

[English](README.md) · [v0.4.0](https://github.com/xufan6/midea-aux-guard/releases/tag/v0.4.0) · ESPHome · [外部组件](components/midea_aux_guard)

**照常用遥控器或美居开制热，ESP32 自动关掉电辅热。** 部分美的挂机开制热时默认启用辅热，调温后还可能再次开启。板子会持续检查，日常控制只走局域网，无需改装空调、加装红外模块或安装 Home Assistant。

以[美的 KFR-35GW/WCBD3@](https://assets.midea.com/ImageStore/109102/instructions/4294219d6ec7a290e8b6556edf3f1ac1.pdf#page=9) 为例，电辅热额定功率为 **1,050 W**，按额定功率工作一小时就用 **1.05 度电**。辅热按需工作，实际节电量取决于加热器运行时间。低温时关闭辅热可能让房间升温变慢。

## 首次安装

已刷好固件可以直接用手机初始化。空白板用电脑 Chrome 或 Edge 打开[网页刷机](https://xufan6.github.io/midea-aux-guard/)，先核对页面显示的版本，再连接 USB 数据线、选择对应串口并确认安装。网页会识别芯片并选择镜像。**首次安装会擦除整块板。**

**从 v0.3.x 升级**　v0.4.0 已迁移到 ESPHome，需通过 USB 重新安装，再配网并登录美居。已运行 v0.4.0 的设备，后续可在 [Status](http://midea-aux-guard.local/) 页面保留配置升级到兼容版本。

## 用手机初始化

支持 4 MB 的 [ESP32-C3 SuperMini](aux-guard-c3.yaml) 和 [ESP32-S3 SuperMini](aux-guard.yaml)。两者功能相同，固件按芯片区分。刷好后只需手机，不用电脑、升级码或自备密钥。板子和支持美的 V3 局域网协议的空调应在同一可信局域网，2.4 GHz Wi-Fi 需允许设备互访和广播。不同机型请先实测。

1. 连接免密热点 **AuxSetup**。没有弹窗就打开 [192.168.4.1](http://192.168.4.1/)。选择网络，输入密码，点 **Copy link and connect**。如果系统禁止自动复制，长按页面上的链接复制，再点 **Connect**。Wi-Fi 随即单独保存。连接失败时重新连热点改密码。配网窗口为 5 分钟，超时可重新上电。已存网络开机后 90 秒仍连不上时才会回退到热点。本次启动成功联网后，日常掉线只会重连。
2. 手机配网弹窗可能自动关闭。切回家庭 Wi-Fi 后，在浏览器粘贴刚复制的链接，打开[美居录入页](http://midea-aux-guard.local/setup)，也可用路由器里显示的板子地址。空设备列表首次联网时开放录入 10 分钟。账号一般是美居 **我的 → 设置 → 绑定手机** 中的手机号，密码用同页 **设置登录密码** 设置，暂不支持短信验证码。
3. 登录成功后输入框会消失，页面开始获取空调列表。选好设备，点 **Read AC status**。保持 **Review and save** 页面打开，30 秒无操作会自动保存并重启。也可点 **Save and restart** 立即保存，或返回修改选择。录入窗口即将过期时，请按页面提示手动保存。离线也能保存，缺凭据的设备可以稍后重新登录补齐。保存会按设备 ID 合并。取消录入会保留原有空调配置。
4. 打开 [Status](http://midea-aux-guard.local/) 展开空调。网页根据浏览器当前时间和板子运行时长显示最近开关机、调温、确认关辅热的时间。每次连接的首次读数作为基线，重启清空最近动作。

保持通电，单独按住 **BOOT** 后松开，别按 RST。

| 按住时长 | 松开后的操作 |
| --- | --- |
| 0.08–1 秒 | 在家庭 Wi-Fi 上开放一次手动上传，最长 10 分钟 |
| 3–5 秒 | 重新开放美居录入 10 分钟，同时关闭手动上传窗口 |
| 10–60 秒 | 清除已存配置并重启配网。板子只保存一组 Wi-Fi，换网络可用此操作 |

## 确认辅热已关闭

用原装遥控器开制热，核对美居里的辅热设置、板上确认次数、设定温度、风速、摆风和倒计时。`aux_heating` 表示辅热功能是否启用，无法判断加热器当前功率。

板子每 45 秒发现一次设备，按 ID 跟踪 IP 变化。收到通知立即查询，另有 30 秒兜底。只有回包同时显示开机、制热、辅热启用，才会携带当前设置和定时字段发送明确的关闭指令。有倒计时时可能等待分钟变化，临近关机跳过写入。每次写入后重新查询，确认辅热已关且其他设置和定时符合预期才计数。其他设置异常时停止重试，连续符合条件期间最多尝试两次。协议无法排除读写间隙内的并发遥控操作。

## 在 [Status](http://midea-aux-guard.local/) 升级

- **官方更新**　点 **Check for updates** 查看版本，再点 **Install** 并确认，无需按键。ESPHome 只在用户请求时联网检查和下载。[清单地址](https://xufan6.github.io/midea-aux-guard/firmware/manifest.json)已固定，只有发布并部署此版本后，板子才能从对应地址拉取更新。清单和固件均通过 HTTPS 校验服务器证书，只接受预期路径，不跟随重定向。板子没有当前时间时，使用手机提供的时间校验证书。
- **手动上传**　展开 **Upload an OTA file**，按 **Runtime** 显示的芯片选择对应的 `.ota.bin`（文件名前缀为 `aux-guard-c3-` 或 `aux-guard-s3-`），也可使用同芯片的可信自编固件。轻按 BOOT 约半秒后松开，看到倒计时再点 **Upload and restart** 并确认。板子开始接收就消耗本次授权，传输失败也要重新按键。超时、断网或重启会关闭窗口。配网热点期间禁止上传。不要选整机镜像。

升级期间保持通电。兼容的应用写入另一分区，保留 Wi-Fi 和空调配置。ESP-IDF 校验镜像与芯片。重启后网页会核对分区、启动确认状态、版本或构建标识及配置数量，请至少等 45 秒完成启动验证。启动失败时引导程序可回滚。自编固件可能缺少这些功能，必要时用 USB 恢复。

**请确认固件来源。** 项目不做固件签名或防降级锁定。官方更新依赖发布账号和 HTTPS 的安全性，校验和用于发现传输损坏。局域网 HTTP 免登录、未加密，其他设备也能请求安装官方更新。手动上传窗口内，其他设备可能抢先上传。自编固件能读取或修改 Wi-Fi 和空调凭据。

## 板上数据与隐私

Wi-Fi 凭据保存在 ESPHome 偏好设置中。空调 ID、房间、设备名、Token 和 Key 保存在 NVS 的 `midea_guard/devices`。两者均为 Flash 明文。请妥善保管板子和备份，转交他人前擦除整片 Flash。

Status 免登录，局域网可见名称和最近动作。免密热点和本地配网页使用 HTTP，附近的人可能看到 Wi-Fi 密码，录入窗口内其他局域网设备也能访问录入页。美居密码由浏览器处理，板子通过 HTTPS 转发录入请求，不持久保存账号、密码或云端会话。日常控制只走局域网。

## 编译与首次刷入

使用 ESPHome 2026.12.0 和 ESP-IDF 6.1.1。[公共配置](common.yaml)启用自动浅睡眠、40–80 MHz 动态调频、安全模式和双分区回滚。USB 活动可能限制睡眠。通用固件使用干净的仓库编译，无需密钥文件。修改网页后重新生成页面。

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

自用只需编译对应的 YAML，可跳过打包。生成共用清单需先编译两个目标。

| 4 MB 开发板 | 编译配置 | BOOT | 文件名前缀 |
|---|---|---|---|
| ESP32-C3 SuperMini | `aux-guard-c3.yaml` | GPIO9 | `aux-guard-c3-` |
| ESP32-S3 SuperMini | `aux-guard.yaml` | GPIO0 | `aux-guard-s3-` |

空白板可将 `dist/firmware/` 中对应芯片的 `.factory.bin` 写入地址 0。更换[分区布局](partitions.csv)前先备份并擦除整片 Flash。用 ESPHome 通过 USB 刷入时，请选择对应的 YAML 和串口，例如 S3 使用 `.venv/bin/esphome upload aux-guard.yaml --device /dev/ttyACM0`。只分发通用固件。

## 构建与发布

[GitHub Actions](.github/workflows/firmware.yml) 在拉取请求和 `main` 更新时运行测试，构建两款芯片的通用固件。推送与 YAML 版本匹配的 `vX.Y.Z` 标签才会创建 Release 并部署 Pages。网页首次安装和板载 HTTPS 更新共用 `firmware/manifest.json`。Release 包含每款芯片的首次安装和 OTA 镜像，共四个文件，另附共用清单和 `SHA256SUMS`。

编译打包后运行 `.venv/bin/python tools/build_site.py`，再用 `python3 -m http.server 8000 --bind 127.0.0.1 --directory _site` 预览。安装 Playwright 和 Chromium 后运行 `node tests/installer_browser.cjs`，用模拟串口验证安装确认和镜像校验。

## 在自己的 ESPHome 工程里使用

[精简 YAML](minimal.yaml) 是可独立运行的组件示例。默认使用 S3，C3 请取消示例中 `esp32` 配置的注释。空白板无需预写配置或先运行配网页。将[模板](examples/secrets.example.yaml)复制为 `secrets.yaml`，填入 32 字节随机数的 Base64 编码作为私有 API 和 OTA 密钥，另填 Wi-Fi 及每台空调的十进制 ID、由 128 个十六进制字符组成的 Token 和 64 个十六进制字符组成的 Key。需要时可联网运行 `.venv-web/bin/python tools/meiju_secrets.py`，将凭据保存到 `ac.private.yaml`。用 `.venv/bin/esphome compile minimal.yaml` 编译。凭据会编入固件，请妥善保管配置、缓存和个性化镜像。

把[组件目录](components/midea_aux_guard)复制到节点 YAML 旁的 `components/` 下。沿用工程里的 ESP32 ESP-IDF 和 Wi-Fi 配置。下面的两台空调示例给第二台加了一组备用凭据。只有一组时删去 `additional_credentials`，每台最多支持 4 组。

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

所有实体都可选。[精简版示例](minimal.yaml)还提供室温 `room_temperature`、设定温度 `target_temperature` 和最近确认关闭辅热的时刻 `last_aux_off`。后者显示事件发生在开机后的第几秒。掉线后当前读数失效。实体默认每 5 秒刷新一次，刷新不会额外查询空调。自定义带网页的固件使用板上配置，需要逐台实体时可写 `monitors:`，每项只填 `device_id` 和所需实体，省去 `devices:` 和凭据。

## 离线检查

需要 C++17 编译器。最后一项需要先生成网页，并安装 Playwright 和 Chromium。编译测试使用模拟设备，省去 API 和网页。

```sh
.venv-web/bin/python -m unittest discover -s tests
PATH="$PWD/.venv/bin:$PATH" .venv/bin/python tests/check_config.py
.venv/bin/esphome compile tests/guard-core.yaml
node tests/setup_browser.cjs
```

[同类项目](RELATED.md) · [MIT 许可证](LICENSE) · [第三方声明](THIRD_PARTY_LICENSE.md)

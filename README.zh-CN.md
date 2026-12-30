# Midea Aux Guard · 空调辅热管家

[English](README.md) · 本地 ESPHome 实验版 v0.4.0 · [外部组件](components/midea_aux_guard)

**照常用遥控器或美居开制热，ESP32-S3 自动关掉电辅热。** 部分美的挂机开制热时默认启用辅热，调温后还可能再次开启。板子会持续检查，日常控制只走局域网，无需改装空调、加装红外模块或安装 Home Assistant。

以[美的 KFR-35GW/WCBD3@](https://assets.midea.com/ImageStore/109102/instructions/4294219d6ec7a290e8b6556edf3f1ac1.pdf#page=9) 为例，电辅热额定功率为 **1,050 W**，按额定功率工作一小时就用 **1.05 度电**。辅热按需工作，实际节电量取决于加热器运行时间。低温时关闭辅热可能让房间升温变慢。

## 选择版本

两个示例都可以在 4 MB 的 ESP32-S3 SuperMini 上独立运行。板子和支持美的 V3 局域网协议的空调需要在同一局域网，使用支持设备互访和广播的 2.4 GHz Wi-Fi。不同机型请先实测。

| 示例 | 凭据来源 | 使用方式 |
| --- | --- | --- |
| [精简版](minimal.yaml) | YAML 通过 `!secret` 引用 Wi-Fi 和最多 8 台空调的凭据 | 空白板可以直接使用，按需添加只读实体。无需配网页或预写配置 |
| [完整版](aux-guard.yaml) | 手机配网和美居录入 | 提供 Status、最近动作、芯片温度、内存、信号和 BOOT 按键操作 |

[公共配置](common.yaml) 使用 ESPHome 原生 Wi-Fi、日志、加密 OTA、安全模式和双分区回滚。主频范围 40–80 MHz，启用自动轻度睡眠。USB 和网络活动会影响休眠。两个版本都无需 Home Assistant，加密 API 不会因没有客户端而重启。用不到时可删除 `api:` 配置段。

## 本地编译

使用 Python 3.12–3.15、ESPHome 2026.12.0 及其 ESP-IDF 6.1.1 工具链。在 macOS 或 Linux 的项目根目录执行以下命令。每块板只需生成一次独立的节点密钥，命令会保留已有文件并报错退出。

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

**精简版**　参照[示例文件](examples/secrets.example.yaml)，把 Wi-Fi 和每台空调的凭据填入 `secrets.yaml`。设备 ID 使用带引号的十进制字符串，Token 和 Key 分别为 128 位和 64 位十六进制字符串。若缺少凭据，可以先安装下方网页依赖，再运行 `.venv-web/bin/python tools/meiju_secrets.py` 联网登录美居。工具将所选设备的可用 V3 凭据写到仅当前用户可读写的 `ac.private.yaml`。在本机把内容合并进 `secrets.yaml`，按需引用备用凭据。

**完整版**　`secrets.yaml` 只需节点密钥。首次编译前和每次修改网页源码后生成本地网页。

```sh
python3.12 -m venv .venv-web
.venv-web/bin/python -m pip install -r requirements.txt
.venv-web/bin/python tools/prepare_web.py
```

**首次安装**　使用空白 S3。更换分区布局时先备份原板，再擦除整片 Flash。核对 USB 串口，完整版将第一行改为 `NODE=aux-guard.yaml`。

```sh
NODE=minimal.yaml
PORT=/dev/ttyACM0
.venv/bin/esphome compile "$NODE"
.venv/bin/esphome upload "$NODE" --device "$PORT"
```

## 在已有 ESPHome 工程中使用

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

所有实体都可选。[精简版示例](minimal.yaml)还提供室温 `room_temperature`、设定温度 `target_temperature` 和最近确认关闭辅热的时刻 `last_aux_off`。后者显示事件发生在开机后的第几秒。掉线后当前读数失效。实体默认每 5 秒刷新一次，刷新不会额外查询空调。完整版使用板上配置，需要逐台实体时可写 `monitors:`，每项只填 `device_id` 和所需实体，省去 `devices:` 和凭据。

## 完整版配网和状态页

1. 连接免密热点 **AuxSetup**。没有弹窗就打开 [192.168.4.1](http://192.168.4.1/)。选择网络，输入密码，点 **Connect**。Wi-Fi 随即单独保存。连接失败时重新连热点改密码。配网窗口为 5 分钟，超时可重新上电。已存网络开机后 90 秒仍连不上时才会回退到热点。本次启动成功联网后，日常掉线只会重连。
2. 切回家庭 Wi-Fi，打开[美居录入页](http://midea-aux-guard.local/setup)，也可用路由器里显示的板子地址。空设备列表首次联网时开放录入 10 分钟。账号一般是美居 **我的 → 设置 → 绑定手机** 中的手机号，密码用同页 **设置登录密码** 设置，暂不支持短信验证码。
3. 选择空调，点 **Read AC status**，再点 **Save and restart**。离线也能保存，缺凭据的设备可以稍后重新登录补齐。保存会按设备 ID 合并。取消录入会保留原有空调配置。
4. 打开 [Status](http://midea-aux-guard.local/) 展开空调。网页根据浏览器当前时间和板子运行时长显示最近开关机、调温、确认关辅热的时间。每次连接的首次读数作为基线，重启清空最近动作。

保持通电，单独按住 **BOOT** 后松开。**3–5 秒**重新开放美居录入，**10–60 秒**恢复出厂设置，清空已存 Wi-Fi 和空调配置。完整版手机配网保存一组 Wi-Fi，多网络可在私有 YAML 中使用 ESPHome 的 `wifi.networks`。

## 确认辅热已关闭

用原装遥控器开制热，核对美居里的辅热设置、板上确认次数、设定温度、风速、摆风和倒计时。`aux_heating` 表示辅热功能是否启用，无法判断加热器当前功率。

板子每 45 秒发现一次设备，按 ID 跟踪 IP 变化。收到通知立即查询，另有 30 秒兜底。只有回包同时显示开机、制热、辅热启用，才会携带当前设置和定时字段发送明确的关闭指令。有倒计时时可能等待分钟变化，临近关机跳过写入。每次写入后重新查询，确认辅热已关且其他设置和定时符合预期才计数。其他设置异常时停止重试，连续符合条件期间最多尝试两次。协议无法排除读写间隙内的并发遥控操作。

## 升级和隐私

保持节点密钥和分区布局不变。精简版地址用 `aux-guard-mini.local`，也可使用当前局域网 IP。完整版重启后在 `/status` 核对分区和构建标识，等待 45 秒完成启动确认。丢失密钥时通过 USB 恢复。此分支只用 ESPHome 原生 OTA，生成的固件仅供对应设备私用。

```sh
.venv/bin/esphome compile "$NODE"
.venv/bin/esphome upload "$NODE" --device midea-aux-guard.local
```

- 两版的 API 和 OTA 密钥都明文编入 Flash。精简版还会编入 Wi-Fi 和空调凭据。完整版配网后把 Wi-Fi 存入 ESPHome 偏好设置，设备 ID、名称、房间和凭据保存在未加密 NVS 的 `midea_guard/devices`。恢复出厂设置后，两个应用分区中的编译期密钥仍在。转交设备前应擦除整片 Flash。
- 妥善保管 `secrets.yaml`、生成的源码、固件、备份和构建缓存，限制本机访问，保护备份，每板独立密钥，避免详细日志。不要公开个性化固件。能读取 Flash 的人可以取得其中的明文。
- Status 免登录，局域网可见房间名和活动。免密热点和本地 HTTP 配置链路未加密，附近的人可能看到 Wi-Fi 密码，录入窗口内其他局域网设备也能访问配网页。请只在可信网络操作。美居密码由浏览器处理，板子通过 HTTPS 转发录入请求，不持久保存账号、密码或云端会话。日常控制只走局域网。

## 离线检查

需要 C++17 编译器。最后一项需要先生成网页，并安装 Playwright 和 Chromium。编译测试使用模拟设备，省去 API 和网页。

```sh
.venv/bin/python -m unittest discover -s tests
PATH="$PWD/.venv/bin:$PATH" .venv/bin/python tests/check_config.py
.venv/bin/esphome compile tests/guard-core.yaml
node tests/setup_browser.cjs
```

[同类项目](RELATED.md) · [MIT 许可证](LICENSE) · [第三方声明](THIRD_PARTY_LICENSE.md)

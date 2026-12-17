# ESP32-S3 桌面环境监测站

用 C 和 Python 完成的免焊接学习项目：采集室内温湿度、本地显示与温度告警，Wi-Fi 联网对时，经 MQTT 发送到电脑并保存为 CSV。

> 当前为已验收的桌面原型，不提供天气预报。电池、外壳、历史曲线、固定 IP 与后台服务暂缓。软件授权尚未指定；公开托管不等于授予开源许可。

## 已完成功能

- SHT30 每约 2 秒采样，OLED 显示实时值和本次启动的最高、最低温度。
- K1 翻页；长按进入设置；15～35°C 阈值保存在 NVS。
- 温度达到阈值触发 LED，低于阈值 1°C 时解除；告警不阻止正常操作。
- Wi-Fi 自动重连、SNTP 北京时间显示、断网继续走时。
- 每约 10 秒通过 MQTT QoS 1 上报 JSON；断线后自动重连。
- Python 自动订阅、按天追加 CSV，断线重连后恢复记录。

```text
SHT30 --I²C--> ESP32-S3 --> OLED / K1 / LED
                  |
               Wi-Fi / MQTT
                  |
            Mosquitto on Windows
                  |
             Python --> CSV
```

## 仓库结构

```text
firmware/          ESP-IDF 工程与无密码配置示例
collector/         Python 接收程序、依赖和配置示例
mqtt/              Mosquitto 配置模板和 Windows 操作说明
docs/              接线、数据接口、开发记录、DOCX / PDF 说明
tools/             静态自检脚本
```

## 硬件与软件基线

| 项目 | 版本或型号 |
|---|---|
| 开发板 | ESP32-S3 N16R8，实测 16MB Flash、8MB PSRAM；当前未启用 PSRAM |
| 传感器 | SHT30 I²C，0x44 |
| 显示 | SSD1306，0.96 英寸，128×64，I²C 0x3C |
| 交互 | 独立按键 K1，带限流电阻的高电平 LED 模块 |
| 固件 | ESP-IDF v5.5.6；目标 esp32s3 |
| 电脑 | Windows 11；Mosquitto 2.1.4 |
| Python | 建议 3.10 或更高；paho-mqtt==2.1.0 |

接线详见 [docs/wiring.md](docs/wiring.md)。只通过一条 USB 线供电，不将 5V 接入 3V3 或传感器的 3.3V 电源轨。

## 运行前填写配置

**此公开包不含可直接使用的真实地址、账号或密码。** 所有 `<...>` 必须先替换。完整清单与三端字段对应关系见 [docs/configuration.md](docs/configuration.md)。

| 必填信息 | 去哪里填写 |
|---|---|
| Wi-Fi 名称和密码 | firmware/main/station_config.h |
| 电脑局域网 IP | 固件 MQTT_URI、接收端 MQTT_HOST、服务端 listener 三处一致 |
| MQTT 用户名和密码 | 服务端创建账号、固件、接收端三处一致；Python 推荐启动时输入密码 |
| Mosquitto 安装目录 | 按 mqtt/README.md 填写 |
| 开发板串口 | 用实际值替换 `<ESP_PORT>` |

`<REPO_DIR>` 是解压后的仓库根目录。建议路径不含中文或空格；运行命令前先进入仓库根目录。

## 1. 配置并烧录固件

在 **ESP-IDF PowerShell** 中，从仓库根目录执行：

```powershell
Copy-Item .\firmware\main\station_config.example.h .\firmware\main\station_config.h
```

编辑 `firmware/main/station_config.h`，填写 Wi-Fi 和 MQTT 参数。Wi-Fi 使用 2.4GHz；MQTT 地址填写电脑局域网 IP。`<BROKER_IPV4>` 必须换成真实电脑地址。

```powershell
cd firmware
idf.py set-target esp32s3
idf.py -p "<ESP_PORT>" build flash monitor
```

`<ESP_PORT>` 需替换为设备管理器显示的实际串口。Ctrl+] 退出监视器。`sdkconfig.defaults` 已指定 16MB Flash。不要为了更新程序执行 `erase-flash`，以免清除保存的阈值。

## 2. 启动本地 MQTT 服务

安装 Mosquitto 2.1.x，按 [mqtt/README.md](mqtt/README.md) 创建账号、填写配置并启动。电脑与开发板处于互通的家庭局域网，防火墙仅放行必要的专用网络范围。

不要向公共互联网开放当前明文 1883 服务。服务开启后保持窗口运行。

## 3. 启动 CSV 接收程序

在普通 PowerShell 中，从仓库根目录执行：

```powershell
cd collector
py -3 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
Copy-Item config.example.ps1 config.local.ps1
```

编辑 `config.local.ps1` 的电脑 IP 和 MQTT 用户名，然后在同一窗口执行：

```powershell
. .\config.local.ps1
.\.venv\Scripts\python.exe .\mqtt_to_csv.py
```

若 PowerShell 策略阻止配置脚本，可直接在窗口中逐条执行文件里的 `$env:...` 赋值，无需更改全局执行策略。密码默认在运行时隐藏输入，无需写入源文件。不要同时启动多份记录程序。

输出保存在 `collector/data/station_YYYY-MM-DD.csv`，按电脑接收时的北京时间日期分文件。Ctrl+C 停止；用 Excel 查看前先停止记录，重启记录前关闭 Excel。

## 操作与数据

短按 K1：实时温湿度 → 最高最低 → 北京时间。长按约两秒进入设置，短按阈值加 1°C，再长按保存。时间页 W 表示联网状态，S 表示本次启动曾成功对时。

MQTT 主题为 `desktop_station/sensor`。字段与 CSV 定义见 [docs/data-format.md](docs/data-format.md)。

## 验收状态与限制

原部署版本已完成本地显示、按键、回差告警、NVS、网络重连、对时、MQTT 收发及 CSV 追加/重连验收。本仓库在其基础上只整理目录和配置入口；验证范围见 [docs/verification.md](docs/verification.md)。

QoS 1 可能重复，不提供严格去重；程序关闭或离线期间的历史数据不会自动补回。服务端确认不等于 CSV 已持久保存。电脑不运行服务时，本地屏幕、按键和告警仍可工作。

## 文档与上传

- [开发记录](docs/development.md)
- [产品使用说明 PDF](docs/桌面环境监测站_产品使用说明_V1.0.pdf)
- [开发与维护文档 PDF](docs/桌面环境监测站_开发与维护文档_V1.0.pdf)
- 同目录提供可编辑 DOCX；DOCX/PDF 中的原部署地址、路径、账号、时间记录和源码指纹均已替换或移除。占位符说明见配置清单。
- [GitHub 上传步骤](docs/github-upload.md)

实际凭据、密码文件、完整 sdkconfig、编译目录、虚拟环境和历史 CSV 均不属于仓库内容。

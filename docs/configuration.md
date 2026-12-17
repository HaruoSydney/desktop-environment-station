# 运行前必须填写的真实字段

所有 `<...>` 均为占位符，不能原样运行，也不要把尖括号保留在最终值中。地址、账号和密码必须在对应位置一致。默认 GPIO、主题、端口、时区及工具版本是公开技术参数，可以保持。

## 一、必须填写

| 占位符 / 字段 | 实际填写什么 | 填写位置 |
|---|---|---|
| `<REPO_DIR>` | 解压或克隆后仓库根目录的绝对路径 | 命令及个人文档中的路径 |
| `<WIFI_SSID>` / WIFI_SSID | 开发板使用的 2.4GHz Wi-Fi 名称 | firmware/main/station_config.h |
| `<WIFI_PASSWORD>` / WIFI_PASSWORD | 对应 Wi-Fi 密码 | 同上，仅本地 |
| `<BROKER_IPV4>` | 运行 Mosquitto 的电脑当前局域网 IPv4 | 固件 MQTT_URI、collector/config.local.ps1 的 MQTT_HOST、mqtt/mosquitto.local.conf 的 listener |
| `<MQTT_USERNAME>` | 自己创建的 MQTT 用户名 | mosquitto_passwd 创建账号、固件 MQTT_USERNAME、接收端 MQTT_USERNAME |
| `<MQTT_PASSWORD>` | 自己设置的 MQTT 密码 | 密码工具交互输入、固件本地头文件、Python 启动时隐藏输入 |
| `<MOSQUITTO_DIR>` | Mosquitto 安装目录 | MQTT 启动命令、插件路径 |
| `<PASSWORD_FILE_PATH>` | 本地密码文件绝对路径，配置文件中使用正斜杠 | MQTT 本地配置；本仓库脚本自动生成 |
| `<ESP_PORT>` | 设备管理器实际显示的串口名 | 烧录命令 `idf.py -p '<ESP_PORT>' ...` |

## 二、仅在对应操作时填写

| 占位符 | 用途 |
|---|---|
| `<IDF_DIR>` / `<ESPRESSIF_DIR>` | 实际 SDK / 工具链目录；使用已激活的 ESP-IDF 终端时通常不需手动填 |
| `<LAN_CIDR>` / `<WLAN_INTERFACE>` | 防火墙规则中使用的真实局域网网段和专用网络接口名称 |
| `<GITHUB_ACCOUNT>` | 新建仓库后的 GitHub 账号名，用于 remote URL |
| `<DOCUMENT_DATE>` / `<SOURCE_SHA256>` | 个人归档信息，可填写或删去；不是运行配置，公开包校验值另见 CHECKSUMS.sha256 |
| `<VIRTUAL_ADAPTER>` / `<VIRTUAL_ADAPTER_IP>` | 文档中用于说明不要误选虚拟网卡；运行不需要填写 |
| `<MEASURED_3V3_VOLTAGE>` | 个人万用表实测值；不是运行配置 |

## 三、由程序自动产生，不手动配置

`<TEMPERATURE_C>`、`<HUMIDITY_RH>`、`<ALARM_THRESHOLD_C>`、`<ALARM_CLEAR_C>`、`<ALARM_BOOL>`、`<SENSOR_OK_BOOL>`、`<DEVICE_TIME_ISO8601>`、`<DEVICE_TIME>` 是数据/说明模板。温湿度由传感器读取，阈值由 K1 设置并保存；恢复温度为阈值减 1°C；时间由网络对时产生。

`<TEST_TRIGGER_C>`、`<TEST_CLEAR_C>` 仅用于开发记录的个人测试值。包含这些占位符的数据示例不是可直接发送的 JSON；需要替换为正确数字、布尔值或时间字符串。

## 四、可以保持的公开默认值

- MQTT_PORT / listener 默认端口：1883；更改时服务端、固件 URI、接收端及防火墙一起更新。
- MQTT_TOPIC：desktop_station/sensor；若更改，固件与接收端保持一致。
- NTP_SERVER：ntp.aliyun.com；可按网络条件更换。
- UTC+8 北京时间、GPIO4/5/6/7、I²C 地址、采样周期、上报周期：与当前硬件一致时无需改动。
- `station` 若出现在 NVS 命名空间或文件名 station.passwd / station_YYYY-MM-DD.csv 中，是程序约定，不表示 MQTT 必须使用同名账号。

## 五、填写和启动顺序

1. 复制 station_config.example.h 为 station_config.h，填写固件参数。
2. 按 mqtt/README.md 创建账号、生成本地服务配置并启动。
3. 在 ESP-IDF 终端编译烧录，使用实际串口。
4. 复制 collector/config.example.ps1 为 config.local.ps1，填写相同电脑 IP 与用户名；启动时输入相同 MQTT 密码。
5. 确认开发板连接成功、Python 订阅成功、CSV 连续追加。

IP 可由 `Get-NetIPConfiguration` 查看，选择与开发板互通的物理网卡地址，不使用虚拟代理地址。用户名在三处一致，MQTT 密码在三处一致；Wi-Fi 密码不等同于 MQTT 密码。

真实值只保存在本地忽略文件或环境变量。不要修改示例文件后直接提交；不要上传设备固件镜像、日志、CSV 或密码文件。

# MQTT 与 CSV 数据格式

主题：`desktop_station/sensor`。每约十秒一次，QoS 1，retain=0。

```text
{"temperature":<TEMPERATURE_C>,"humidity":<HUMIDITY_RH>,"threshold":<ALARM_THRESHOLD_C>,"alarm":<ALARM_BOOL>,"sensor_ok":<SENSOR_OK_BOOL>,"time":"<DEVICE_TIME_ISO8601>"}
```

上面是占位模板，不可直接作为 JSON 发送；这些数据由固件自动生成，见 [字段清单](configuration.md)。

| 字段 | 含义 |
|---|---|
| temperature | °C；最近读取失败为 null |
| humidity | %RH；最近读取失败为 null |
| threshold | 生效告警阈值，15～35°C |
| alarm | 是否正在告警 |
| sensor_ok | 最近读取是否正常；失败时本地告警停止 |
| time | 带 +08:00 的北京时间；本次启动首次对时前为 null |

CSV 列依次为 `received_at,device_time,temperature,humidity,threshold,alarm,sensor_ok,mqtt_dup,topic`。

接收时间与设备时间分开保存。按电脑接收时的北京时间日期创建文件，UTF-8 BOM 编码，每行写完关闭文件。null 在 CSV 中为空值。追加写入，不覆盖旧记录。

QoS 1 允许重复；mqtt_dup 只是订阅链路的协议标志，不能识别全部重复。离线周期数据不补传，少量已入队未确认的数据可能重传。本项目不提供端到端无损或恰好一次存储保证。

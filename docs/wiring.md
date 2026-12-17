# 接线与供电

| 对象 | ESP32-S3 |
|---|---|
| SHT30 SDA、OLED SDA | GPIO4 |
| SHT30 SCL、OLED SCL | GPIO5 |
| SHT30 VCC、OLED VCC | 3V3 |
| 所有模块 GND | 公共 GND |
| LED IN / VCC | GPIO7 / 3V3 |
| 独立按键 K1 / GND | GPIO6 / GND；不接 VCC |

供电使用已验证的 COM USB-C 接口。板为双 USB-C 的 ESP32-S3 N16R8，具体针位以实物丝印为准，不按物理排针序号猜测。

SHT30 地址 0x44，SSD1306 地址 0x3C；I²C 总线 100kHz，共用 SDA/SCL。面包板用于分配 3.3V 与 GND；断电后检查通断和电源轨是否分段。

只使用单路 USB 供电。严禁把 5V 接到 3V3 电源轨或直接连接锂电池。电池供电、外壳和固定结构暂未完成。当前仅适合干燥室内桌面试验。

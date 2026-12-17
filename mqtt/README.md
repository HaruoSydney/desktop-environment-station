# Windows Mosquitto 配置

本页所有 `<...>` 都是占位符，必须先替换。以普通英文路径存放工具和仓库更便于操作。1883 是本项目默认端口，不是原部署隐私。

## 1. 创建账号

在仓库根目录 PowerShell 中填写真实参数：

```powershell
$mosquittoDir = '<MOSQUITTO_DIR>'
$mqttUsername = '<MQTT_USERNAME>'
$brokerIPv4 = '<BROKER_IPV4>'
$mqttFolder = (Resolve-Path .\mqtt).Path
& "$mosquittoDir\mosquitto_passwd.exe" -c "$mqttFolder\station.passwd" $mqttUsername
```

安装目录须包含 mosquitto.exe、mosquitto_passwd.exe 和 mosquitto_password_file.dll。按提示输入两次新密码，不把密码写入命令历史。`-c` 只用于首次创建；更新账号时去掉 `-c`。

## 2. 生成本地配置

在同一个窗口执行：

```powershell
$template = Get-Content .\mqtt\mosquitto.conf.example -Raw
$localConfig = $template.Replace('<BROKER_IPV4>', $brokerIPv4)
$localConfig = $localConfig.Replace('<MOSQUITTO_DIR>', $mosquittoDir.Replace('\','/'))
$localConfig = $localConfig.Replace('<PASSWORD_FILE_PATH>', "$mqttFolder\station.passwd".Replace('\','/'))
$localConfig | Set-Content .\mqtt\mosquitto.local.conf -Encoding ascii
& "$mosquittoDir\mosquitto.exe" -c "$mqttFolder\mosquitto.local.conf" --test-config
```

仅在检查无错误后启动：

```powershell
& "$mosquittoDir\mosquitto.exe" -c "$mqttFolder\mosquitto.local.conf" -v
```

保持窗口打开，Ctrl+C 停止。程序只监听填写的电脑局域网地址。防火墙仅允许实际家庭网段 `<LAN_CIDR>`、实际专用网络接口 `<WLAN_INTERFACE>` 访问该程序的 TCP 1883；不要关闭整个防火墙。这里不自动改动系统设置。

## 3. 检查

```powershell
Get-NetTCPConnection -LocalPort 1883 -State Listen -ErrorAction SilentlyContinue |
    Select-Object LocalAddress, LocalPort, OwningProcess
Get-Service -Name mosquitto -ErrorAction SilentlyContinue
```

只监听 127.0.0.1 / ::1 时，开发板不能访问。端口占用时先找已有进程或服务，不重复启动。密码文件无法读取时检查实际运行账号的权限，不授予 Everyone 完全控制。当前为可信局域网明文 MQTT，未配置 TLS。

全部字段对应关系见 [配置清单](../docs/configuration.md)。本地配置、密码文件均被 Git 忽略。

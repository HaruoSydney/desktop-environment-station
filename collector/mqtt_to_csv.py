import csv
import os
import getpass
import json
import logging
import math
import sys
from datetime import datetime, timedelta, timezone
from pathlib import Path

import paho.mqtt.client as mqtt


# ================= 用户配置 =================

MQTT_HOST = os.getenv("MQTT_HOST", "<BROKER_IPV4>")
MQTT_PORT = int(os.getenv("MQTT_PORT", "1883"))
MQTT_USERNAME = os.getenv("MQTT_USERNAME", "<MQTT_USERNAME>")

# 推荐保持为空：启动时隐藏输入；也可从本地环境变量读取。
MQTT_PASSWORD = os.getenv("MQTT_PASSWORD", "")

MQTT_TOPIC = os.getenv("MQTT_TOPIC", "desktop_station/sensor")

# CSV 保存到本程序旁边的 data 文件夹。
BASE_DIR = Path(__file__).resolve().parent
DATA_DIR = BASE_DIR / "data"

BEIJING_TZ = timezone(timedelta(hours=8))

CSV_FIELDS = [
    "received_at",
    "device_time",
    "temperature",
    "humidity",
    "threshold",
    "alarm",
    "sensor_ok",
    "mqtt_dup",
    "topic",
]


# ================= 日志 =================

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s | %(levelname)s | %(message)s",
    datefmt="%Y-%m-%d %H:%M:%S",
)

logger = logging.getLogger("mqtt_csv")


# ================= 数据检查 =================

def is_finite_number(value):
    """接受正常数字，排除布尔值、NaN 和无穷大。"""
    return (
        type(value) in (int, float)
        and math.isfinite(value)
    )


def validate_payload(data):
    """检查开发板发送的数据结构。"""
    if not isinstance(data, dict):
        raise ValueError("JSON 最外层必须是对象")

    required = {
        "temperature",
        "humidity",
        "threshold",
        "alarm",
        "sensor_ok",
        "time",
    }

    missing = required - data.keys()
    if missing:
        raise ValueError(
            "缺少字段：" + ", ".join(sorted(missing))
        )

    if type(data["alarm"]) is not bool:
        raise ValueError("alarm 必须是 true 或 false")

    if type(data["sensor_ok"]) is not bool:
        raise ValueError("sensor_ok 必须是 true 或 false")

    if not is_finite_number(data["threshold"]):
        raise ValueError("threshold 必须是有效数字")

    for field in ("temperature", "humidity"):
        value = data[field]

        if value is not None and not is_finite_number(value):
            raise ValueError(f"{field} 必须是数字或 null")

        if data["sensor_ok"] and value is None:
            raise ValueError(
                f"sensor_ok=true 时，{field} 不能为 null"
            )

    device_time = data["time"]

    if device_time is not None:
        if not isinstance(device_time, str):
            raise ValueError("time 必须是字符串或 null")

        try:
            parsed_time = datetime.fromisoformat(device_time)
        except ValueError as exc:
            raise ValueError("time 不是有效的 ISO 日期时间") from exc

        if parsed_time.tzinfo is None:
            raise ValueError("time 缺少时区信息")


# ================= CSV 保存 =================

def save_csv_row(data, message):
    """
    按电脑接收时的北京时间分文件。
    每条消息写完立即关闭文件，便于停止程序后查看。
    """
    received_at = datetime.now(BEIJING_TZ)

    csv_path = DATA_DIR / (
        f"station_{received_at:%Y-%m-%d}.csv"
    )

    row = {
        "received_at": received_at.isoformat(
            timespec="seconds"
        ),
        "device_time": data["time"] or "",
        "temperature": (
            data["temperature"]
            if data["temperature"] is not None
            else ""
        ),
        "humidity": (
            data["humidity"]
            if data["humidity"] is not None
            else ""
        ),
        "threshold": data["threshold"],
        "alarm": str(data["alarm"]).lower(),
        "sensor_ok": str(data["sensor_ok"]).lower(),
        "mqtt_dup": str(bool(message.dup)).lower(),
        "topic": message.topic,
    }

    # a：追加写入，不覆盖已有记录。
    # utf-8-sig：方便 Windows Excel 识别编码。
    with csv_path.open(
        mode="a",
        encoding="utf-8-sig",
        newline="",
    ) as file:
        needs_header = file.tell() == 0

        writer = csv.DictWriter(
            file,
            fieldnames=CSV_FIELDS,
        )

        if needs_header:
            writer.writeheader()

        writer.writerow(row)

    return csv_path


# ================= MQTT 回调 =================

def on_connect(
    client,
    userdata,
    connect_flags,
    reason_code,
    properties,
):
    if reason_code.is_failure:
        logger.error(
            "MQTT 登录失败：%s；请检查账号和密码",
            reason_code,
        )
        return

    logger.info(
        "已连接 MQTT：%s:%s",
        MQTT_HOST,
        MQTT_PORT,
    )

    # 每次重新连接，都重新订阅。
    result, message_id = client.subscribe(
        MQTT_TOPIC,
        qos=1,
    )

    if result != mqtt.MQTT_ERR_SUCCESS:
        logger.error(
            "订阅请求发送失败，错误码：%s",
            result,
        )
    else:
        logger.info(
            "已发送订阅请求：%s",
            MQTT_TOPIC,
        )


def on_subscribe(
    client,
    userdata,
    message_id,
    reason_code_list,
    properties,
):
    if any(code.is_failure for code in reason_code_list):
        logger.error(
            "服务端拒绝订阅：%s",
            reason_code_list,
        )
    else:
        logger.info("订阅成功，正在等待开发板数据")


def on_connect_fail(client, userdata):
    logger.warning(
        "暂时连接不到 MQTT 服务，将自动重试；"
        "请确认 Mosquitto 正在运行"
    )


def on_disconnect(
    client,
    userdata,
    disconnect_flags,
    reason_code,
    properties,
):
    if reason_code.is_failure:
        logger.warning(
            "MQTT 连接断开：%s；将自动重连",
            reason_code,
        )
    else:
        logger.info("MQTT 连接已关闭")


def on_message(client, userdata, message):
    try:
        text = message.payload.decode("utf-8")
        data = json.loads(text)
        validate_payload(data)

    except (
        UnicodeDecodeError,
        ValueError,
        TypeError,
        OverflowError,
        RecursionError,
    ) as exc:
        logger.warning(
            "跳过格式异常的消息，主题=%s，原因=%s",
            message.topic,
            exc,
        )
        return

    try:
        csv_path = save_csv_row(data, message)

    except OSError:
        # 写入失败时明确停止，避免一直显示接收成功，
        # 实际却没有保存文件。
        logger.exception(
            "CSV 写入失败，程序将停止。"
            "请检查文件权限、磁盘空间，"
            "以及 CSV 是否被 Excel 占用"
        )

        userdata["write_failed"] = True
        client.disconnect()
        return

    userdata["saved_count"] += 1

    logger.info(
        "已保存第 %d 条 | T=%s°C | H=%s%% | "
        "阈值=%s°C | 告警=%s | 时间=%s | 文件=%s",
        userdata["saved_count"],
        data["temperature"],
        data["humidity"],
        data["threshold"],
        data["alarm"],
        data["time"],
        csv_path.name,
    )


# ================= 程序入口 =================

def main():
    for field, value in (("MQTT_HOST", MQTT_HOST), ("MQTT_USERNAME", MQTT_USERNAME)):
        if not value.strip() or "<" in value or ">" in value:
            logger.error("请先在 config.local.ps1 或环境变量中填写真实的 %s", field)
            return 1

    try:
        DATA_DIR.mkdir(
            parents=True,
            exist_ok=True,
        )
    except OSError:
        logger.exception("无法创建 data 文件夹")
        return 1

    password = MQTT_PASSWORD

    if not password:
        try:
            password = getpass.getpass(
                "请输入 MQTT 密码（输入不显示）："
            )
        except (EOFError, KeyboardInterrupt):
            print("\n已取消启动。")
            return 1

    state = {
        "saved_count": 0,
        "write_failed": False,
    }

    client = mqtt.Client(
        callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
        protocol=mqtt.MQTTv311,
        userdata=state,
        reconnect_on_failure=True,
    )

    client.username_pw_set(
        MQTT_USERNAME,
        password,
    )

    # 连接失败后逐步延长重试间隔，最多 30 秒。
    client.reconnect_delay_set(
        min_delay=2,
        max_delay=30,
    )

    client.on_connect = on_connect
    client.on_subscribe = on_subscribe
    client.on_connect_fail = on_connect_fail
    client.on_disconnect = on_disconnect
    client.on_message = on_message

    logger.info("数据保存目录：%s", DATA_DIR)
    logger.info("按 Ctrl+C 停止程序")
    logger.info("正在连接 MQTT 服务……")

    try:
        client.connect_async(
            MQTT_HOST,
            MQTT_PORT,
            keepalive=60,
        )

        # 自动处理网络通信和重连，
        # 包括第一次连接时服务尚未启动的情况。
        client.loop_forever(
            retry_first_connection=True
        )

    except KeyboardInterrupt:
        logger.info("收到停止指令")

    except Exception:
        logger.exception("程序异常退出")
        return 1

    finally:
        client.disconnect()

        logger.info(
            "本次运行成功保存 %d 条消息",
            state["saved_count"],
        )

    return 1 if state["write_failed"] else 0


if __name__ == "__main__":
    sys.exit(main())

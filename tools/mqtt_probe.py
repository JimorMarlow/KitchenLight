"""Диагностика брокера wqtt.ru: показывает retain-сообщения по топикам устройства.

Зачем: проверить, что LWT сработал (в `.../online` лежит `offline`), и что именно
видит дашборд/Алиса в `.../state`, когда плата обесточена. Плату для этого
подключать не нужно.

Запуск (из корня проекта): python tools/mqtt_probe.py [/home/guest/#]

Параметры подключения берутся из src/secret.h — в скрипте их нет.
"""
import re
import sys
import time
from pathlib import Path

import paho.mqtt.client as mqtt

SECRET = Path(__file__).resolve().parent.parent / "src" / "secret.h"


def read_secret(name: str) -> str:
    """Достаёт значение #define из secret.h."""
    text = SECRET.read_text(encoding="utf-8")
    m = re.search(rf'^#define\s+{name}\s+(?:"([^"]*)"|(\S+))', text, re.MULTILINE)
    if not m:
        sys.exit(f"{name} not found in {SECRET}")
    return m.group(1) if m.group(1) is not None else m.group(2)


def main() -> None:
    host = read_secret("MQTT_BROKER_HOST")
    port = int(read_secret("MQTT_BROKER_PORT"))
    user = read_secret("MQTT_USERNAME")
    password = read_secret("MQTT_PASSWORD")
    topic = sys.argv[1] if len(sys.argv) > 1 else "/home/guest/#"

    received = []

    def on_connect(client, userdata, flags, reason_code, properties=None):
        print(f"connected to {host}:{port}: {reason_code}")
        client.subscribe(topic, qos=1)

    def on_message(client, userdata, msg):
        received.append(msg.topic)
        print(f"  {msg.topic}  retain={msg.retain}  payload={msg.payload!r}")

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="kitchenlight_probe")
    client.username_pw_set(user, password)
    client.on_connect = on_connect
    client.on_message = on_message
    client.connect(host, port, keepalive=10)
    client.loop_start()
    time.sleep(6)
    client.loop_stop()
    client.disconnect()
    print(f"total: {len(received)} message(s)")


if __name__ == "__main__":
    main()

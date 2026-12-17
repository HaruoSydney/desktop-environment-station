# Copy to config.local.ps1 and replace placeholders before use.
$env:MQTT_HOST = "<BROKER_IPV4>"
$env:MQTT_PORT = "1883"
$env:MQTT_USERNAME = "<MQTT_USERNAME>"
$env:MQTT_TOPIC = "desktop_station/sensor"
# Leave MQTT_PASSWORD unset: enter it privately at startup.

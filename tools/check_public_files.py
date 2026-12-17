"""Static checks; does not connect to devices or network."""
import ast
from pathlib import Path

root = Path(__file__).resolve().parents[1]
required = [
    'README.md', '.gitignore', '.gitattributes',
    'firmware/CMakeLists.txt', 'firmware/sdkconfig.defaults',
    'firmware/main/hello_world_main.c',
    'firmware/main/station_config.example.h',
    'collector/mqtt_to_csv.py', 'collector/requirements.txt',
    'mqtt/mosquitto.conf.example',
]
for name in required:
    assert (root / name).is_file(), f'Missing: {name}'
for f in root.rglob('*.py'):
    ast.parse(f.read_text(encoding='utf-8-sig'), filename=str(f))
for f in root.rglob('*'):
    if not f.is_file() or '.git' in f.relative_to(root).parts:
        continue
    rel = f.relative_to(root)
    assert f.suffix not in {'.csv', '.passwd', '.bin', '.elf', '.log'}, rel
    assert not any(p in {'.venv', 'build', '__pycache__', 'data'} for p in rel.parts), rel
    assert f.name not in {'station_config.h','config.local.ps1','mosquitto.local.conf'}, rel
example = (root/'firmware/main/station_config.example.h').read_text(encoding='utf-8')
assert '<WIFI_PASSWORD>' in example and '<MQTT_PASSWORD>' in example
main = (root/'firmware/main/hello_world_main.c').read_text(encoding='utf-8')
assert '#include "station_config.h"' in main
assert '#define WIFI_PASSWORD' not in main and '#define MQTT_PASSWORD' not in main
print('PASS: public files, templates and Python syntax')

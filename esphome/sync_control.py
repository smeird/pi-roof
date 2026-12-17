#!/usr/bin/env python3
"""Embed the reviewed/tested control routine into the ESPHome YAML."""
from pathlib import Path
import re

root = Path(__file__).resolve().parent
config = root / 'roof-esp.yaml'
source = (root / 'roof-control.cpp.inc').read_text()
pattern = r'(  - id: control_event\n.*?      - lambda: \|-\n).*?(?=\n  - id: )'
replacement = ''.join('          ' + line + '\n' for line in source.splitlines())
result, count = re.subn(pattern, lambda m: m.group(1) + replacement, config.read_text(), flags=re.S)
if count != 1:
    raise SystemExit(f'Expected one control_event lambda, found {count}')
config.write_text(result)

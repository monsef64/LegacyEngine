#!/usr/bin/env python3
"""Copy the canonical editor API metadata into the standalone Zed extension."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = root / 'extensions/legacyengine-angelscript/src/api.json'
target = root / 'extensions/zed-legacyengine-angelscript/server/api.json'
target.write_bytes(source.read_bytes())
print(f'Updated {target.relative_to(root)}')

#!/usr/bin/env bash
set -uo pipefail
bash tools/build_dependencies.sh 2>&1 | tee dependency-producer.log
code=${PIPESTATUS[0]}
if [[ "$code" != 0 ]]; then
  python3 - <<'PY'
from pathlib import Path
text = Path('dependency-producer.log').read_text(errors='replace')[-40000:]
print('::error title=Dependency SDK build failed::' + text.replace('%', '%25').replace('\r', '%0D').replace('\n', '%0A'))
PY
fi
exit "$code"

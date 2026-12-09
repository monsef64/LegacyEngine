#!/usr/bin/env python3
"""Run a CI command, preserving its exit code and exposing its diagnostic tail."""
import collections
import subprocess
import sys

process = subprocess.Popen(sys.argv[1:], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True, errors='replace', bufsize=1)
tail = collections.deque(maxlen=160)
errors = []
for line in process.stdout:
    print(line, end='', flush=True)
    # Windows runners emit some UTF-16 messages; drop their NUL padding.
    line = line.replace("\x00", "")
    tail.append(line.rstrip())
    if any(marker in line for marker in (
            "error:", "undefined reference", "CMake Error", "Traceback", "Error:",
            "FAILED:", "No such file", "not found")):
        errors.append(line.rstrip())
code = process.wait()
if code:
    # The diagnostic lines, then the output's end, which holds a traceback.
    lines = list(dict.fromkeys(list(errors) + list(tail)[-16:]))
    for start in range(0, len(lines), 8):
        message = '\n'.join(lines[start:start + 8]).replace('%', '%25').replace('\r', '%0D').replace('\n', '%0A')
        print(f'::error title=Command failed::{message}', flush=True)
sys.exit(code)

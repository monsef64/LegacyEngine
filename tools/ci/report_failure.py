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
    tail.append(line.rstrip())
    if "error:" in line or "undefined reference" in line or "CMake Error" in line:
        errors.append(line.rstrip())
code = process.wait()
if code:
    lines = list(dict.fromkeys(errors)) or list(tail)
    for start in range(0, len(lines), 8):
        message = '\n'.join(lines[start:start + 8]).replace('%', '%25').replace('\r', '%0D').replace('\n', '%0A')
        print(f'::error title=Command failed::{message}', flush=True)
sys.exit(code)

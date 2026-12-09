#!/usr/bin/env python3
"""Run a CI command, preserving its exit code and exposing its diagnostic tail."""
import collections
import subprocess
import sys

# Windows consoles default to a legacy code page; child output (paths, UTF-16
# runner messages) must not crash the echo with an encoding error.
sys.stdout.reconfigure(encoding='utf-8', errors='replace')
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
    # Workflow-command messages are dropped when too long or full of control
    # characters, so the text is cleaned and split into bounded annotations.
    clean = [''.join(ch if ch >= ' ' or ch == '\t' else ' ' for ch in line)[:600] for line in lines]
    clean = [line for line in clean if line.strip()]
    chunks, current = [], ''
    for line in clean:
        candidate = current + '\n' + line if current else line
        if len(candidate) > 2500:
            chunks.append(current)
            current = line
        else:
            current = candidate
    if current:
        chunks.append(current)
    for chunk in chunks[:6]:
        message = chunk.replace('%', '%25').replace('\r', '%0D').replace('\n', '%0A')
        print(f'::error title=Command failed::{message}', flush=True)
sys.exit(code)

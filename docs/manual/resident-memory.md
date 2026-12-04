# Resident memory and detailed diagnostics

No automated tests/targets were added/run. Display-free manual source:
`resident-memory.cpp`.

Observed Linux probe:
- Successful /proc/self/smaps capture, 39 mappings grouped into 12 labels in this
  small standalone process (not the full editor).
- RSS/PSS/private/shared grouped sums equal the captured totals.
- Log rotation exercised with >8 MiB of generated messages and checked each log
  remained below the per-file bound. Scratch logs removed afterwards.
- Editor/player/renderer and material-texture C++ syntax checks passed.

Pending: Windows MinGW runtime page scans; interactive profiler filtering/export;
read-only/disk-full logging; editor and exported-game log routing; comparison with
external RSS/profiling tools on a large project. No claim of exact per-subsystem
resident attribution or measured leak resolution. OS snapshots are non-atomic;
allocator estimates overlap OS pages. Signal crash logs deliberately remain raw
stderr-only. Persistent logs are bounded; resident reports overwrite the previous
snapshot. Existing manual binary outputs/logs stay under ignored .cache.

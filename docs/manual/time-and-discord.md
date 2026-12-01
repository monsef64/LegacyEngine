# Time / Discord RPC — native and desktop verification

No automated tests, CI test jobs or CMake/CTest test targets were added/run. These
sources are manually invoked walkthroughs, retained for reproducing observations.

## Performed

- Linked `time-discord.cpp` manually with the existing native scripting runtime,
  Luau, SDL, JSON and compression libraries (same flags/libraries as the native
  Luau walkthrough, with pthread). Ran `time.luau` with RPC disabled.
- Observed `SCRIPT_OK: all Time functions, constants, namespace names and RPC opt-in gate`.
  All 17 Time entry points were exercised, along with month/weekday constants,
  leap day, date-only and Z strings, -1/-0.1 Unix timestamps, years 1 and 9999,
  weekday omission, both separators, offset signs and monotonic ticks.
- Native negative probes reported `Manually rejected invalid inputs=7/7`: 1900
  Feb 29, Unix year 10000, unsupported timezone suffix, fractional offset minutes,
  constant mutation, numeric application ID and negative Discord timestamp.
- Ran `discord-ipc-peer.py` manually in a scratch runtime directory and the native
  walkthrough with `XDG_RUNTIME_DIR` pointing there and `--rpc`. This is a local
  protocol peer, not the real Discord client. It printed the app-ID handshake,
  SET_ACTIVITY fields/assets/Unix timestamp/process ID/nonce, opcode-4 heartbeat
  response and clean disconnect after Play stop. Native status changed Connected
  to Disabled. The peer's acknowledgement uses `evt: null`, matching the RPC shape.
- Existing native walkthrough still passed script references, Timer events,
  project disk persistence, tags and prefab fields.
- Native Luau definition analysis loaded the updated declarations and reported zero
  diagnostics on the Time and DiscordPresence Lua examples.

For reproduction, link the manual executable using the runtime walkthrough's
include/library flags; no dedicated build target is supplied. Run:

```
manual-time-discord docs/manual/time.luau
python3 docs/manual/discord-ipc-peer.py /absolute/scratch/ipc
# In another terminal, point runtime-dir at that same scratch directory:
XDG_RUNTIME_DIR=/absolute/scratch/ipc manual-time-discord data/examples/luau/DiscordPresence.luau --rpc
```

The standard example logs connection status rather than the walkthrough's SCRIPT_OK
marker; for the native runner's success marker, use a local copy with its connected
log message changed to `SCRIPT_OK`. Never point the manual peer at a real Discord
runtime directory or replace another process's socket. The peer refuses an existing
socket and removes only its own endpoint on exit. Generated activity payloads stay
in the scratch directory, outside tracked source.

## Pending desktop/platform verification

- Real Discord desktop clients on Linux (native and Flatpak) and Windows MinGW:
  application acceptance, Art Asset keys, elapsed/countdown display, activity
  privacy controls, graceful close, reconnect/retry, and app-ID changes.
- Windows overlapped named-pipe transport was implemented but not compiled/run
  in this Linux sandbox. Check CRT variants and Windows 7 compatibility as part
  of the normal MinGW build; do not substitute an MSVC-only path.
- Project checkbox, Undo/Redo, Save As, export packaging and default-off behavior.
  Editor idle must publish nothing; disabled refresh must not connect. Stopping
  Play should clear presence in the real client, not just close the local pipe.
- Stress repeated refreshes, disconnected/unresponsive clients, malformed frames
  and maximum-length strings; ensure bounded waits and coalescing, not UI stalls.
- System local time and timezone behavior on DST transitions and different OS
  timezone/locale settings, and long process-uptime tick precision.

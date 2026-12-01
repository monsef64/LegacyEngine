# Time and Discord Rich Presence

## Namespace spelling

Engine namespaces start uppercase: `Game`, `Screen`, `Random`, `File`, `GameObject`,
`Color`, `Debug`, `Time`, `DiscordRPC`. `Color` replaces `color`, and `Debug` replaces
the engine's old `debug` logging object; lowercase aliases are not retained.
Component properties such as `renderer.color` are unchanged. Standard Luau libraries
remain lowercase (`math`, `string`, `table`, `utf8`, `bit32`). Method names retain
lower camel case. No custom language syntax is introduced.

## Time

Use `Time.functionName(...)` with a dot. System getters default to local time;
pass `true` for UTC. `useSpace` defaults false: datetime strings use `T` unless true
requests a space. Calendar and Unix conversion functions always interpret dates
as UTC, without applying the system timezone or daylight-saving adjustments.

| Function | Result |
|---|---|
| `getDateDictFromSystem(utc?)` | Date dictionary |
| `getTimeDictFromSystem(utc?)` | Time dictionary |
| `getDateTimeDictFromSystem(utc?)` | Combined dictionary |
| `getDateStringFromSystem(utc?)` | `YYYY-MM-DD` |
| `getTimeStringFromSystem(utc?)` | `HH:MM:SS` |
| `getDateTimeStringFromSystem(utc?, useSpace?)` | Combined string |
| `getTimeZoneFromSystem()` | `{name = string, bias = number}` |
| `getOffsetStringFromOffsetMinutes(offsetMinutes)` | Signed `HH:MM`, e.g. `+05:30` |
| `getUnixTimeFromSystem()` | Wall-clock Unix seconds, with fractional precision |
| `getTicksMsec()` | Monotonic milliseconds since process initialization |
| `getTicksUsec()` | Monotonic microseconds since process initialization |
| `getUnixTimeFromDateTime(dateTimeDict)` | Whole UTC Unix seconds |
| `getDateTimeDictFromUnixTime(unixTime)` | Combined UTC dictionary |
| `getDateTimeStringFromUnixTime(unixTime, useSpace?)` | Combined UTC string |
| `getDateTimeDictFromDateTimeString(text, weekday?)` | Parsed UTC dictionary |
| `getUnixTimeFromDateTimeString(text, weekday?)` | Whole UTC Unix seconds |
| `getDateTimeStringFromDateTimeDict(dict, useSpace?)` | Combined string |

Date dictionaries contain `year`, `month` (1–12), `day`, `weekday` (Sunday=0) and
`dst`. Time dictionaries contain `hour`, `minute`, `second`. Combined dictionaries
contain both. For system-local dates `dst` reports current daylight saving; UTC
conversions report false. `getTimeZoneFromSystem().bias` is the **current** local
UTC offset in minutes, positive east of UTC, including current DST. `name` is the
OS-provided timezone abbreviation/name, not necessarily an IANA zone identifier.

Input dictionaries default omitted fields to `1970-01-01T00:00:00`. `weekday` and
`dst` input fields do not affect conversion. Valid years are 1–9999; invalid dates,
noninteger calendar fields and leap seconds are rejected. Unix inputs may be
fractional and are floored to the preceding whole second (including before 1970).
Supported range: -62135596800 inclusive to 253402300800 exclusive. Civil conversion
does not depend on the platform's `time_t` range.

String parsing accepts `YYYY-MM-DD` or `YYYY-MM-DDTHH:MM:SS` (a space may replace
`T`), with an optional trailing `Z` on combined strings. Numeric timezone suffixes
and fractional-second strings are not accepted. `weekday` defaults true; false
omits that key from parsed dictionaries. The Unix-from-string function accepts
that option for signature compatibility but its numeric result is unaffected.
Offset formatting accepts integer minutes -1439..1439.

Ticks are process-relative, monotonic and do not reset when Play restarts. They are
not gameplay delta time and continue during pause. System Unix time can jump when
the OS clock changes; use ticks for measuring intervals. Values use Luau numbers,
with their usual numeric precision limits.

Constants are read-only:
- `Time.MONTH_JANUARY` through `Time.MONTH_DECEMBER`: 1–12.
- `Time.WEEKDAY_SUNDAY` through `Time.WEEKDAY_SATURDAY`: 0–6.

Example: `data/examples/luau/Time.luau`.

## Discord RPC opt-in

Open **Project → Discord RPC** and enable **Discord Rich Presence** before Play.
It is off by default and stored in `Settings/DiscordRPC.json` (version 1). The
setting participates in editor Undo/Redo and Save As, and ships with exported
project settings. Configuration changes are disabled during Play. Editor idling
never publishes presence; the scripting runtime enables it only for gameplay.

The Discord desktop client must be running on the same machine. No bot token,
Discord login, network API or proprietary Discord SDK is required. This feature
uses Discord's local IPC protocol: Unix-domain sockets on Linux and named pipes
on Windows. Browser-only Discord cannot supply that endpoint. Flatpak's common
runtime socket directory is also checked; other sandboxes may need permissions.

```lua
function onStart()
    DiscordRPC.appId = "1099618430065324082"
    DiscordRPC.details = "A demo activity by vaporvee"
    DiscordRPC.state = "Checkpoint 23/23"
    DiscordRPC.largeImage = "example_game"
    DiscordRPC.largeImageText = "Try it now!"
    DiscordRPC.smallImage = "boss"
    DiscordRPC.smallImageText = "Fighting the end boss! D:"
    DiscordRPC.startTimestamp = math.floor(Time.getUnixTimeFromSystem())
    -- Optional remaining-time display:
    -- DiscordRPC.endTimestamp = DiscordRPC.startTimestamp + 3600
    local queued, reason = DiscordRPC.refresh()
    if not queued then Debug.warning(reason) end
end
```

Use your application's ID and uploaded Discord Art Asset keys. The ID must be a
**decimal string**, not a Luau number, to preserve its digits. Its initial value
is the example ID above; other strings start empty, timestamps start omitted.
Strings are limited to 128 bytes without embedded NUL. Timestamps are nonnegative
whole Unix seconds (up to year 9999); nil or zero omits them. An end timestamp must
not precede a supplied start timestamp. `DiscordRPC.status` is read-only.

Fields are shared gameplay service state, not per-Script Inspector declarations.
Changing them does not publish anything until `refresh()`. It returns true when
queued, **not** when Discord has accepted/displayed the activity. When project
opt-in is disabled it returns false and an explanation without opening IPC.
Observe `DiscordRPC.status` for connection and rejection diagnostics. Discord
privacy/activity settings and application asset configuration can prevent display.

IPC runs off the rendering thread. Updates are bounded/coalesced to the latest
request, at most one submission every two seconds; a refresh burst does not create
a growing queue. Connections have bounded transfer waits and service pings. If the
client is absent or disconnects, status reports the failure; call refresh again to
retry. The worker keeps the IPC connection open between updates. Stopping Play,
restarting gameplay or shutting down disconnects and clears local service state;
Discord is expected to remove that process's activity on disconnect. No activity
or IPC handle is serialized in the scene.

Full example: `data/examples/luau/DiscordPresence.luau`.

## Verification scope

Native manual walkthroughs exercised all Time functions/constants, invalid inputs,
namespace spelling and the disabled RPC gate. A separate manual Linux IPC peer
observed handshake, SET_ACTIVITY payload, acknowledgement with null event field,
ping/pong and disconnect-on-stop. Engine and language-server checks are documented
in `docs/manual/time-and-discord.md`. Live Discord display, image assets, Windows
named pipes, and graphical settings/Undo checks still require desktop verification.
No automated tests or test targets were added/run.

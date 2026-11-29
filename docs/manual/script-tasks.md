# Manual task and wait verification

Use the [Luau runtime checklist](luau.md) and [reference](../scripting-reference.md).
Create tasks inside `onStart`, yield with `waitForSeconds`, and verify other owners
and `onUpdate` continue executing. Verify pause freezes playing time, task errors
are reported, and script removal, object destruction, Stop and level replacement
cancel owned work. Exercise nested tasks and audio/animation event waits separately.
Run the exported player as well as editor Play. These checks remain manual.

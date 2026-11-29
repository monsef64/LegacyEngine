# Manual export and task verification

Use the [Luau checklist](luau.md). Export a scene with a script that starts a
`task(function() waitForSeconds(1) print("resumed") end)` inside `onStart`.
Verify rendering continues while it waits; pause freezes game time; Stop and
level replacement cancel owned tasks; the exported player resumes the task.
No automated tests or gameplay source evaluation are introduced.

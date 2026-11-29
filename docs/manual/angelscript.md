# Manual verification: AngelScript integration

## Build, editing and persistence

- Build the editor/player with the pinned SDK; confirm `.as` creation and the
  AngelScript attachment picker are available without an internal code editor.
- Attach the same asset to two owners; save/reopen, duplicate, undo/redo and test
  Play/Stop restoration of the attachment path and enabled state.
- Export a saved scene and inspect the packaged `.as` dependency.

## Runtime and safety

- Run data/examples/angelscript/Spin.as on two owners: each module has isolated globals
  and self; callbacks use global functions, not automatic class instances.
- Change a transform with Vector3 values/operators, translate/rotate, name and active.
  Verify value-copy setters and hierarchy/physics pose synchronization.
- Define an input action and use Input::isButtonDown/Pressed/Released in Update and
  FixedUpdate. Focus gating and fixed-step edge handling should match native input.
- Verify Awake runs once before Start, with self assigned. Inactive owners defer
  loading/Awake. If Awake deactivates self, reactivation runs Start without a second
  Awake. Check Update and FixedUpdate never precede Start.
- Check old on-prefixed names report a rename diagnostic; invalid Awake signatures
  fail before lifecycle execution.
- Pause and object inactivity freeze callbacks; Stop/Play resets module globals.
  Stop/project replacement/level replacement must release scripts before world swap.
- Compile error: Console/log includes asset, row/column and message. Exception or
  infinite loop: affected attachment stops; another valid script keeps updating.
- Invalid lifecycle signatures produce diagnostics. A failed script does not call
  Destroy. Destroyed-object mutations fail safely; isAlive becomes false.
- More than 256 attachments logs the runtime cap. Source over 64 KiB is rejected.
- Trusted project scripts only: no hard heap quota and no claim of full hostile-code
  isolation; compilation, native operations and teardown are not fully preemptible.

## Player

- Export a saved level containing .as attachments, then run from a clean folder.
  Source appears in the package and compiles using the same bindings as Play.
- Change levels; old Destroy precedes world replacement, new Start sees its
  own owner. Older exported games need a fresh export/editor+player build.
- The Console remains read-only; runtime string evaluation is not exposed.

## Validation performed

- CMake configure; Release build of AngelScript plus engine scripting library.
- Targeted editor/player/export/level/JSON syntax checks and offline manual build.
- Headless JSON version-28 roundtrip restored an attachment; export dependency closure
  included its Spin.as source.
- Headless manual execution of the bundled spinner and value/input/lifecycle
  fragments; compile-error and infinite-loop cases exercised against the real VM.
- No automated tests or Windows/graphical execution performed.


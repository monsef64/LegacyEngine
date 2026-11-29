# Manual loading presentation verification

- Launch and open a large project from the startup launcher. The launcher remains
  presented until decoding, dependencies and private first-use rendering finish.
  No loading/black screen or partial editor should be presented.
- Open another large project from the editor. Keep the previous editor image until
  the new world is ready. On failure retain the previous world and report the error.
- Press Play with Game visible, hidden, resized and on a HiDPI display. Game must
  first become visible; preload shows centered Loading.. on black only inside the
  Game image. Hierarchy, Scene, Inspector and toolbars retain the completed editor
  snapshot. Repeat Play/Stop and verify the snapshot refreshes each time.
- Check separate Game window and exported player startup: loading is confined to
  their game window. Check close/cancel, missing assets and preload failure.
- Repeat on Linux compositors and MinGW-w64 Windows/OpenGL. Resize and minimize
  during loading and ensure no crash or permanent black editor after completion.

C++17 syntax checks pass for editor/player with cached dependency headers. These
are manual desktop/GPU checks, not automated tests, and have not been run in this
headless environment. The blocking preloader freezes surrounding editor interaction.

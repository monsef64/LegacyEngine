# Native window, SDL dialogs and simple Animator arrows

Editor C++ syntax and diff whitespace checks passed. No automated tests or test
targets added/run. Desktop behavior remains pending (sandbox has no desktop).

Manual desktop walkthrough:
- Linux GNOME/XWayland: launch and verify native titlebar controls, maximize,
  restore, minimize, close/save prompt. Check explicit SDL_VIDEO_DRIVER=wayland
  separately on a compositor with decorations/libdecor. Windows: check same controls.
- Open/save project, cancel, import single/multiple files, import directories,
  export directory/icon/player selection. Confirm SDL picks the system dialog,
  filters/multi-selection work, cancel unblocks controls and native errors surface.
  No ImGui browser should appear even with an old saved ImGui preference.
- Animator: Entry/Any State edges, opposing transitions, self-loop, all directions,
  zoom/pan, move nodes and click arrows to change conditions/fades. Straight lines
  deliberately do not route around intervening nodes; repeated identical-direction
  transitions may overlap. Save/reload graph data should be unchanged.

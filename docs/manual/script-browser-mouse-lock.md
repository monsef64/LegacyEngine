# Integrated scripts and mouse-lock isolation — desktop walkthrough

No automated tests added or run. Editor/player C++ syntax checks passed; graphical
interaction still requires desktop verification.

1. Create nested folders containing scripts and non-script assets. Open Integrated
   Editor: only scripts and folders leading to scripts should appear. Click files
   with identical basenames in separate folders and verify separate tabs/paths.
2. Add/delete/rename a script externally. Refresh (or wait two seconds while the
   panel is visible), switch projects, and check paths follow the active Assets root.
   Test empty projects and the existing 16-tab/64-KiB limits and dirty-close prompts.
3. Play a script using mouse lock, and separately test a locking TPS camera, in
   embedded and detached Game views. Try resizing/docking tabs/windows, Inspector
   textboxes, file selection/dragging, Ctrl+S, Ctrl+Z and scene selection. Nothing
   in the authoring interface should respond; gameplay motion/buttons should.
4. Escape must release capture without immediately relocking. Editor interactions
   should resume; click Game to permit capture again. Test API unlock, focus loss,
   stopping Play and a text field focused before capture (no stuck keys/buttons).

## Compact Script Editor errors panel

The diagnostics panel now defaults to one text row (plus its padding/border), rather
than consuming the space below a fixed-height source panel. A dedicated horizontal
divider expands it upward; double-clicking collapses it back to one row. Expanded
height is remembered per open document while the source follows the window size.
The empty state reads No errors. Editor C++ syntax and diff whitespace checks
passed; desktop divider/scroll/click-to-error checks remain pending. No automated
tests added/run.

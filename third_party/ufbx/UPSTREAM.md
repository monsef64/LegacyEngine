# ufbx

Vendored `ufbx.h`, `ufbx.c`, and `LICENSE` from https://github.com/ufbx/ufbx
revision `11d3539f95bd65216549f2a961fb3f087c6df800` (version 0.24.0).
Source files are unmodified. MIT or public domain, at your option; see LICENSE.

Only the CPU FBX parser is used. External file opening is disabled; the engine
resolves texture companions through its own path validation and dependency tracking.
Allocations use the engine tracked allocator without memory budget ceilings.

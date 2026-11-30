# Manual Luau language-tooling verification

- Definition file loaded successfully through the native Luau analysis frontend.
- Strict sample with RigidBody/Transform/NavMeshAgent object-method lookups accepted.
- Unknown RigidBody method produced the expected semantic diagnostic.
- Global scanner found ordinary assignments but ignored metadata inside
  long strings and block comments. JavaScript syntax checks passed.
- Ordinary top-level Inspector globals discovered two fields; native runtime
  received overridden speed=5 and resolved its RigidBody reference. Tasks/events,
  lifecycle and serialization observations remained unchanged.
- VSIX packaged locally with definitions, snippets and both JavaScript modules.

These are manual probes, not automated test targets. The analysis library was
built only in an ignored validation workspace; normal engine builds still use
precompiled Luau SDKs and do not link the analysis library.

Desktop follow-up: install both extensions, configure a project with existing
settings/comments and other definitions, verify completion/hover/signatures,
strict nil checks, callback snippets, save/rename/delete
refresh, restart fallback, multi-root configuration and untrusted workspace blocking.
Do not claim interactive VS Code verification until these checks are performed.

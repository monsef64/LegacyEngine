# Animator controller — manual desktop verification

No automated tests added or run. Native builds/syntax checks do not establish visual runtime correctness.

Limits: 256 states, 64 parameters, 1024 ordered transitions, 32 conditions per transition, 64 queued script commands; controller JSON max 1 MiB. Layering, blend trees, triggers and AnimatorSheet are outside this implementation.

## Current scripting scope

For current scripting checks, use [AngelScript verification](angelscript.md).
Only callbacks and bindings in the [API reference](../scripting-reference.md) are
supported; native editor/component checks here do not imply script bindings.

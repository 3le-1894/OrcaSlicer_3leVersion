# Project process MCP candidate

This separate, default-off endpoint edits the current FFF project's global process working
configuration. It does not save a named preset. Orca's normal project-dirty and recovery behavior
still applies; an edit is not a promise that no recovery file is written. Object, height-range and
plate overrides may still determine the effective settings of individual parts. This first scope
does not edit overrides, printer/filament profiles, plate recipes, speeds, supports or scripts.

## Activation and tools

`ORCA_MCP_PROCESS_PORT` explicitly enables a loopback port in the range 1–65535. An absent value
leaves it off; malformed values refuse activation. It uses a third private credential/discovery
namespace, `<datadir>/mcp-process-actions/{token,server.json}`. The existing inspection and slicing
credentials and exact tool catalogs remain independent. This candidate does not configure a
launcher or Codex client, and it does not activate anything in an installed runtime.

The exact tool catalog is:

- `project_process_context {}`: approved values, native numeric bounds/enum IDs, canonical printer
  and process names, opaque session/revision context, readiness and a refusal code.
- `project_process_apply {request_id, context, changes}`: reserve a bounded edit. `changes` is an
  array of `{key, value}` entries. An ID is 1–64 bytes and a context is 1–128 bytes. Fetch context
  first, use a new ID for new work, and reuse the exact original arguments after a disconnect.
- `project_process_status {job}`: recover an owned receipt without dispatching another edit.

Only these seven scalar keys are accepted: `layer_height`, `wall_loops`, `top_shell_layers`,
`bottom_shell_layers`, `sparse_infill_density`, `sparse_infill_pattern`, `sparse_infill_strategy`.
Numbers must be finite JSON numbers; counts must be JSON integers. No numeric strings, booleans,
duplicate keys, unknown keys or display-label enum aliases are accepted. Numeric bounds and exact
enum IDs come from native definitions; counts are additionally capped at 1,000. Layer height is
conservatively limited by the intersection of all configured nozzle diameters and positive layer
limits, with a 0.001 mm floor. Density is expressed as percentage points, e.g. `20` means 20%.
The current composed printer/filament/process config must pass native CLI consistency validation
with the proposed changes before any working-config write.

## Dispatch and outcomes

HTTP threads access only a bounded queue and GUI-captured values. They never call GUI/native
config objects or wait for a GUI result. The GUI timer rechecks context, readiness and policy
before dispatch. Context identity includes the native project revision and a private,
length-delimited composed-config fingerprint. Arbitrary full config, macros and exception text
are not returned. Context snapshots expire after five seconds; queued edits expire after ten.
The session retains 64 receipts and refuses new work at capacity rather than losing duplicate
protection. GUI recreation/restart creates a new session; receipts are not persisted.

Edits refuse native workers, pending updates, modals, UI drags/gizmo edits, non-FFF/G-code-only
projects, broken filament identities, missing required plugins, known validation errors and
configured processing hooks. Empty FFF projects are allowed. **Automatic/background slicing must
both be disabled by the user first.** The endpoint never changes those preferences, starts a
slice, runs a hook, uploads a file or commands a printer.

A validated batch is staged together and sent through native built-field or unbuilt-option-group
callbacks. A temporary native modal hook throws before a dialog opens; the agent never answers
a confirmation. Unexpected dependent changes, clamping or callback errors trigger restoration
of the full global process snapshot and callback bookkeeping, followed by native UI propagation.
All plate slice caches are invalidated after a dispatched change or restoration. The calculator
project identity is retained and marks old plate results stale. Native mutation depth excludes
inspection capture and slice admission during propagation. Local device linking, filament
identity and custom plate code paths are retained.

Terminal states are immutable:

- `applied`: requested global values were applied through native callbacks.
- `unchanged`: values were already set; no callback or cache invalidation was needed.
- `rejected` / `superseded`: preflight, expiry or context prevented dispatch.
- `restored`: a dispatched callback did not complete; the global config was restored and native
  UI refresh succeeded. Caches may have been invalidated; this is not a side-effect-free refusal.
- `indeterminate`: completion/derived-state restoration is uncertain. Inspect Orca natively and
  restart the endpoint before deciding on another edit. Further new edits are blocked for that
  endpoint session, while existing receipts remain readable.

There is no generic Undo/redo claim, rollback tool, cancel tool or preset-save tool. Native model
Undo snapshots do not include this global working process config. Explicit preset saving remains
a separate future capability and authorization.

## Qualification limits

Focused tests cover production policy, queue, idempotency, context/expiry/history rules,
HTTP/protocol/credentials and the rollback result helper. GUI translation units receive syntax
checks. A private native GTK fixture verifies the modal block and unwinding, including a failing
control without that block. A native config fixture checks real definitions, serialization and
composed validation using a previously qualified library with identical config sources.

These checks do not establish linked application behavior, real field/group callback behavior,
project save/reopen, GUI recreation, calculator refresh or Artemis/Hephaestus/Vulcan switching.
Those remain for independent review followed by an isolated application build and disposable GUI
qualification. Windows/macOS runtime behavior and physical printing are separate checks.

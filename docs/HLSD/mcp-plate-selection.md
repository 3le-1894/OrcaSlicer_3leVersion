# Existing-plate selection MCP candidate

This isolated candidate adds a separate, default-off endpoint for selecting an
existing FFF project plate. It never imports, creates, deletes, arranges or renames
plates, saves presets, slices, exports, or controls a printer. No launcher, client,
installed runtime or live profile is configured by this source change.

## Authorization and catalog

`ORCA_MCP_PLATE_PORT` opts into a loopback listener (integer 1–65535). Missing means
off; malformed values refuse activation. Credentials/discovery use a fifth private
namespace, `<datadir>/mcp-plate-actions/{token,server.json}`, separate from the
unchanged inspection, slicing, project-process and export scopes. Existing tokens
and tool catalogs do not gain selection permission.
Token and discovery paths share one exhaustive scope mapping. Publication/loading,
ownership checks and shutdown of plate discovery cannot alias or remove the export
scope's record. Regression coverage publishes all five records and removes plate
discovery while retaining the other four records and every token.

- `plate_selection_context {}` returns an opaque session/revision context, selected
  one-based plate number, ordered native stable plate IDs, readiness/refusal, and
  `prepare_only: true`. It does not disclose settings, macros or credentials.
- `plate_select {request_id, context, plate}` reserves one selection. `plate` must be
  an integer from 1 through the existing plate count (native limit 36). The shared
  MCP transport normalizes numeric strings such as `"2"` before validation; these
  become the same canonical request as integer `2`. Fractional values, malformed
  strings, aliases and unknown fields are refused. The core independently requires
  an integer after transport normalization. Request IDs are 1–100 bytes;
  contexts are 1–256 bytes; embedded NULs are refused.
- `plate_selection_status {job}` reads this session's retained receipt.

HTTP threads only handle bounded values/queues. The GUI timer captures context and
rechecks on the UI owner immediately before mutation. Snapshots expire after five
seconds; queued work expires after ten. At most 64 receipts are retained without
eviction. Reuse the **exact original arguments and request ID** after disconnects.
An exact retry returns its original receipt, even after subsequent navigation; it
does not select the old target again. A changed request under the same ID is refused.

## Admission and native behavior

The first candidate requires the Plater's Prepare canvas, with automatic and
background slicing off. It refuses Preview instead of changing views or invoking
Preview's slice-capable selection path. The Calculator tab may remain visible when
the underlying Plater canvas is Prepare. The feature does not change those user
preferences. UI jobs, nonquiescent workers/queued completion, export/upload/publish,
modal/menus, pending updates/preview edits, dragging/gizmos, broken mixed-filament
identity and lifecycle transactions refuse selection. Empty plates remain selectable.
All active gizmos are conservatively refused through the pure current-tool query;
the legacy `is_in_editing_mode` helper is not called by plate context capture.
Project/tool/worker/selection postconditions are checked before and after canvas
cleanup, so a reentrant tool activation or project replacement is not closed or
committed by cleanup on the original request.

A private bounded fingerprint covers project epoch/model identity, native ownership
revision, current plate, ordered stable plate IDs, every plate override and composed
configuration. Execution validates the fresh revision, order/IDs/current selection,
target and admission before any snapshot or mutation. No raw native pointer crosses
HTTP or timer lifetimes.

Selecting the current plate is a true no-op: no native snapshot, export clearing or
ownership revision. A real switch revokes MCP slice/export eligibility **before**
entering native selection and retains native configuration/preview/background
synchronization. Calculator/inspection/action readers are guarded against intermediate
state. An uncertainty fences further selection/process/slice/export work until
Plater recreation/reopen; inspection can still help diagnose the resulting state.
No uncertain result claims a rollback or cancels another native task.

The programmatic ObjectList notification fence is enabled only after an MCP switch
and survives that transaction/endpoint. It prevents stale item events from invoking
plate actions or dereferencing the old item, while preserving ordinary object
multiselection updates. An event for the already selected native plate performs
normal canvas deselection without re-entering the plate-selection/slicing path.
The MCP adapter itself also performs this cleanup after a real switch because
the in-transaction tree event is suppressed. A same-plate MCP request remains a
true no-op, including for canvas selection.
This protects delayed events arriving after entry into Preview. A genuine manual
selection of a different plate retains its normal native behavior. The slicing and
sliced-plate native entry points also refuse nested selection transactions. When
the new feature has never been used, ordinary event behavior remains unchanged.

Native selection may update undo/project-dirty/recovery bookkeeping and normalize
the selected plate's normal slicing configuration. This endpoint is not a promise
of no native recovery/cache writes. It does not explicitly save a project or preset.

## Preserved contracts

Custom plate IDs keep absent/inherited, explicit-empty/built-in and explicit-custom
semantics. Material-shared first/later bed temperatures and Z adjustments are composed
through the existing native path. Invalid custom IDs retain normal validation; no
recipe is automatically substituted or repaired. Filament/nozzle identity guards,
Bambu stock plates and removed printer-to-device links remain intact.

Selection does not reset calculator epoch/model, clear cached plate statistics or
quotes, or invent slice-completion events. Native cached results may remain useful
to the calculator independently of MCP ownership. A→B→A never restores old export
eligibility; a fresh explicit MCP-owned slice is required before a new export.
Existing terminal slice/export receipts stay immutable; `already_sliced` does not
adopt cached/native/UI/CLI results. Old queued process/slice/export actions still
recheck their native context/ownership before execution.

## Qualification boundary

Focused tests cover the bounded core/HTTP and extracted production selection,
admission and ObjectList bodies with real SliceOwner and synthetic UI/config/worker
adapters. They are not a native wx event-loop, application ABI, real calculator
refresh, project file persistence or hardware qualification. Independent review,
isolated application build and disposable multi-plate GUI/save/reopen checks are
required later. Preview selection remains intentionally unsupported. The reconnect
patch and its review remain on hold.

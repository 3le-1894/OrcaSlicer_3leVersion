# Selected-plate MCP slicing candidate

This opt-in endpoint is separate from inspection. It queues native FFF slicing of the selected
plate, reads its owned jobs and requests their cancellation. It has no export, model import,
settings/preset edit, generic command, script, upload or printer control tool.

## Activation and credentials

`ORCA_MCP_SLICE_PORT` must explicitly name a valid port (1–65535). Missing means disabled; a
malformed value refuses activation. The inspection endpoint and `ORCA_MCP_INSPECTION_PORT`
remain independent. Binding an occupied port fails without credential takeover.

Credentials and discovery use `<datadir>/mcp-slice-actions/{token,server.json}`. Inspection
continues to use `<datadir>/mcp-inspection`. Both use the same private-file implementation, with
distinct namespaces and independently created tokens. HTTP binds to loopback and requires the
action bearer token. No Codex entry, launcher or live credential is changed by this candidate.

## Tools

1. `slice_context {}` returns an opaque context, public one-based selected plate number and a
   readiness/refusal code. It neither changes selection nor validates by altering settings.
2. `plate_slice {request_id, context, plate}` reserves one job and returns immediately. The plate
   must still be selected. Use a unique request ID of 1–64 bytes. Repeat the same ID and original
   arguments after a transport timeout to recover the existing job; do not make a new ID to retry.
3. `slice_job_status {job}` reports queued, starting, running, cancelling, awaiting_completion or a terminal result. It also reports
   the age of the last usable GUI context, or null while unavailable. A running job can continue
   while the GUI is blocked; a status response is not proof the GUI is currently responsive.
4. `slice_job_cancel {job}` requests cancellation of an endpoint-owned job. A queued job is
   cancelled without running. Active cancellation waits for the GUI and rechecks native ownership;
   it cannot stop a replacement/manual/CLI-companion task. A finished worker awaits completion.
   Cancellation is a request: if the worker completed before cancellation took effect, the result
   remains succeeded. An idle worker with a queued completion waits up to two seconds of observed
   completion grace; a missing callback leaves an indeterminate outcome rather than a false failure.

GUI dispatch rechecks context and admission. Queued requests expire after ten seconds without
starting. The core retains up to 64 jobs per endpoint session and then refuses new work rather
than evicting duplicate protection. Contexts contain a fresh session nonce; old contexts cannot
start work after a GUI recreation or endpoint restart. Job history is not persisted.

Terminal outcomes are immutable: `succeeded`, `already_sliced`, `failed`, `cancelled`,
`superseded` or `indeterminate`. `already_sliced` means no new native run was needed; it is not a
newly completed slice. A native error exposes a fixed code, not exception text/config/macros.
`indeterminate` blocks further new requests in that endpoint session: inspect native state and
restart the action endpoint before deciding whether another slice is needed. Stopping/recreating
the endpoint does not cancel native work and must not be treated as successful cancellation.

## Native compatibility

The endpoint timer runs on the GUI thread. HTTP workers access only a mutex-protected bounded
queue and values; they never call wx/Plater or wait for the UI. Nested timer dispatch is excluded.
Shutdown stops admission before joining HTTP handlers. No raw GUI owner pointer is queued.

The native entry refuses busy workers, pending background updates/auto-slices, exports/uploads,
publish operations, editing, empty/non-FFF/G-code-only projects, broken filament identities and
known validation/plugin blocks. Configured `post_process` scripts or `slicing_pipeline_plugin`
hooks are unsupported and refused; they are never silently removed. The initial version is
intentionally conservative and can refuse harmless UI/background updates.

Accepted work goes through the existing `Plater::reslice` apply/validate path, retaining missing
plugin checks, filament/nozzle guards and custom plate material temperature/Z settings. Background
completion events carry the successful native start generation; synthetic events have ID zero.
Only the matching worker event can report success. Edit/update/selection/project transitions
conservatively supersede ownership; subsequent native work is not adopted or cancelled.
Historical Slice All mode flags do not mean the worker is active. Actual worker/UI slicing state
still blocks admission. The GUI button and MCP share single-plate preparation, which initializes
the extruder/speed metadata and resets both prior Slice All modes to the selected plate.

## Qualification status

The focused standalone suite exercises production queue/owner/protocol/HTTP/token code; native
GUI sources receive syntax checks against the existing dependency prefix/generated headers.
These do not establish full application linking, real GUI dispatch/slicing/cancellation, modal or
recreation behavior, calculator refresh or three-printer compatibility. Those require the next
independent review and isolated application/disposable GUI stages before integration/install.
Windows/macOS runtime qualification and physical print checks remain separate.

Native modal admission uses wxWidgets' global modal-hook count in addition to the top-level
wxDialog fallback. This includes native GTK permission/message dialogs whose IsModal() stays
false. Both inspection capture and slice dispatch invalidate their caches while a modal is open.
The build requires the native modal-hook API supplied by the pinned wxWidgets dependency.

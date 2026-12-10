# Inspection-only MCP candidate

This first-stage adapter reads the open application's state. It does not provide full upstream MCP
control. The installed companion remains a separate CLI/REST slicing service.

## Scope and activation

The feature is off by default. A candidate GUI launch explicitly opts in with
`ORCA_MCP_INSPECTION_PORT=13619`. Invalid, empty or zero values refuse activation. There is no persisted
preference or plugin permission change. This environment switch is for candidate qualification; it is
not installed or enabled by building tests.

The HTTP endpoint is `http://127.0.0.1:<port>/mcp`. A bearer token and connection details live under the
candidate data directory's private `mcp-inspection/` namespace, separate from upstream full MCP.
Never copy the token into logs, project files or a shared report. A conflicting port fails; the
candidate does not take over another window's server. There is no stdio launcher in this stage.

Four commands are exposed through standard MCP tools/list and tools/call:

| Command | Arguments | Read-back |
|---|---|---|
| app_state | none | selected printer/process identities, connected device name and counts |
| plate_list | offset, limit (1–100) | cached plates, slice validity, inherited/overridden custom plate ID and saved material recipes |
| preset_list | type: printer/process/filament; offset, limit | stored names and aliases separately, compatibility/visibility flags |
| settings_get | target: printer/process/filament/project; keys; optional 1-based filament slot | only keys declared in InspectionCore::setting_keys, using Orca's serialized setting values |

No generic tool_call/action_run route, callbacks, plugin command sources, scripts, screenshots,
replay, selection, synchronization, editing, slicing, exporting, uploading or printer operations are
registered. The caller resolves only its own sealed catalog and does not execute NativeCommand::run.
Unknown settings, extra arguments and out-of-range pagination/slots are refused. Credentials, host
addresses, macros, G-code, filesystem paths and complete configuration dumps are not exposed.

## Snapshot ownership and lifetime

An endpoint-owned wxTimer reads existing owners on the UI thread once a second and publishes an
independent JSON copy. Network workers only read that copy under a mutex. No network call posts a UI
closure, waits for a GUI action or owns deferred work. This deliberately avoids the wider upstream
Operations and runtime dependency graph while only inspection is available. Future mutating support
must adopt the current upstream operation admission, UI invocation and partial-call retry handling
before it exposes any action.

Every successful command reports snapshot_sequence and snapshot_age_ms. Snapshots older than five
seconds, invalidated when the timer observes a modal transaction, or invalidated during
shutdown/recreation are refused. An already published snapshot can precede a newly opened modal;
its age remains explicit. Stored snapshots are capped at 4 MiB, strings at 4096 bytes, preset/plate rows at 1000,
filament slots at 64, custom plate table input at 256 KiB and material rows at 64. Cached counts and
actual totals distinguish truncation. Snapshot reads are eventually consistent, not live printer
telemetry or a transactional read of a freshly clicked control.

The endpoint is destroyed before GUI recreation/shutdown, stops its timer, invalidates/stops the
cache, then stops HTTP. Detached HTTP handlers retain only the independent core/protocol, never GUI
pointers. A recreated GUI starts a new cache only when explicitly opted in. Expired state is never
reused as the new window's state.

Custom plate recipes report saved per-material temperature and Z adjustment, not actual
bed-contacting material or final composed G-code Z. Missing/invalid recipes produce an observation
error without repairing configuration. The non-Klipper path is inert for custom recipes. Exact
numeric MCP replies can be requested using upstream's orcaslicer/exact_numbers metadata.

## Dependencies and qualification

Protocol/catalog/HTTP sources derive from OrcaSlicer main
4c3743fab7de3eacecc7e156db5b6d7fb6ffb031 (upstream PR17819). Token code is adapted for the separate
namespace and fails closed on shared or symlinked credentials on POSIX. First-use tokens are fully
written privately and published without replacement, so concurrent startups read the same winner;
filesystems without atomic hard-link publication refuse activation. Existing malformed tokens are
refused rather than silently rotated. The declared settings-key array limit is enforced by the
argument validator. Windows retains upstream's
per-user directory ACL assumption and requires separate platform qualification.

libslic3r_inspection has no wx, Python or libslic3r dependency; InspectionEndpoint is the GUI adapter.
The existing approved dependency recipe is unchanged. The dedicated tests/inspection suite builds
the transport and dispatch without the application or GUI dependencies. A full application link,
independent review and disposable GUI/calculator/device/plate acceptance are later qualification
stages. Passing core tests and syntax checks alone is not release qualification.

Disposable GUI qualification also reproduced a pre-existing startup timer race in the installed
baseline: BackgroundSlicingProcess::apply inspected mainframe->m_plater before MainFrame had been
published by its constructor. The candidate checks the main window before that viewer-mode read.
The normal slicing/identity/custom-plate paths are unchanged. Baseline failure and guarded startup
must be recorded as an actual GUI regression check, separate from the inspection core unit suite.
The same early-yield setup also reaches get_login_info before the frame is published; its optional
login-panel visibility update now uses the same owner check as the existing run_script path.

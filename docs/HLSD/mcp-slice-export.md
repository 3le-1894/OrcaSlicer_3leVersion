# Opt-in completed-slice export MCP (isolated candidate)

This fourth endpoint is separate from inspection, slicing and process editing. It does not change their catalogs, credentials or defaults. Set neither export environment variable for the existing behavior.

The initial implementation is Linux-only. Windows/macOS refuse activation until equivalent handle-based no-replace publication is qualified. No launcher or Codex configuration is changed by this candidate.

Configuration requires an explicit `ORCA_MCP_EXPORT_PORT` and an existing absolute `ORCA_MCP_EXPORT_DIR`. The final folder must be owned by the current user with mode 0700; ancestors must be trusted directories, without symlinks. Configuration is owner-managed. The endpoint never creates/repairs the chosen root or changes slicing preferences. Its token/discovery namespace is `mcp-export-actions`, independent of the other three namespaces.

Tools:

- `slice_export_context`: reads selected plate eligibility and its opaque current context.
- `slice_export`: queues `{request_id, context, filename}`. Filename is a portable ASCII basename, at most 100 bytes, with extensions normalized once. Format follows the native printer family: raw G-code for non-Bambu FFF, sliced G-code 3MF for Bambu FFF. No arbitrary path, overwrite option or format override is accepted.
- `slice_export_status`: reads this endpoint session's receipt. Only verified success includes final path, byte count and SHA-256. Native exception text, source paths, full config and macros are not returned.

Enable export before requesting a new slice through the slicing endpoint. Only a completed, current MCP-owned slice qualifies. An existing/manual/imported slice or an `already_sliced` receipt does not establish ownership. Current revision, native run, selected plate, composed/plate configuration, source path, file stamp and digest bind the artifact. Changing these requires a new qualifying slice. Export endpoint restart/recreation clears eligibility.

Automatic and background slicing must already be disabled. Empty/error/stale/non-FFF/busy/modal/editing states, broken filament identity and missing plugins refuse admission. Both composed and native processing hooks (`post_process`, `slicing_pipeline_plugin`) are refused; the configuration is never stripped to force success. Printer start/end G-code remains printable content, not a host-side command capability.

The native GUI thread drains a bounded queue; HTTP threads never call Plater. Context expires after five seconds, unstarted jobs after ten seconds; at most 64 receipts are retained. Retry exactly the same request ID/arguments after disconnects. Changed-argument reuse fails. Uncertain started work blocks further exports until native inspection and endpoint restart. No active-cancel promise is made for synchronous native archive work.

Raw export calls native finalization on a current completed print without apply/restart/reslicing. Its bytes must match the qualified source. Bambu export uses native sliced-3MF packaging, secure effective config and native thumbnails/metadata, omits editable embedded presets/model publishing/auxiliary assets, and redirects its config scratch file into private staging. It does not save or rename the project or a named preset. ZIP integrity, selected G-code identity, single selected-plate metadata, filament nozzle diameters and absence of private host configuration/embedded editable presets are checked before publication. Full physical correctness and detailed nozzle/filament metadata parity still require disposable application qualification.

Staging is an exclusive 0700 random directory inside the root, addressed through pinned Linux descriptors. Publication hard-links the verified pinned file descriptor without replacement, checks directory/file identity and syncs the file/directory. Concurrently created destinations survive. Cleanup removes only owned fixed staging names. G-code/archive size is limited to 1 GiB, aggregate uncompressed ZIP content to 1 GiB, ZIP members to 4096 and config/fingerprint text to 2 MiB. Larger artifacts/configurations and unsupported filesystems refuse rather than weaken the contract. Source FIFOs/devices/symlinks/empty files are refused without blocking.

The root is local and private. Export grants no upload, print, queue, import, preset-save, settings-edit or arbitrary script/native-command capability. Printable artifacts naturally contain the configured printer G-code and project metadata; sharing them remains a separate owner action. Protection is against accidental or cross-user path traversal/overwrite; a hostile process with the same user privileges can already manipulate the application's files and is outside a credential-isolation guarantee.

Qualification in this stage: focused native core/filesystem/ZIP tests, three deliberately regressed production controls, and syntax checks of the five affected application translation units. Full application build, disposable GUI/three-printer exports, project-state preservation, launcher lifecycle and other-platform qualification are later stages. No independent review, integration, commit, installation or client activation is implied.

## Historical integration and navigation limit — December 11, 2026

The December 12 navigation correction below supersedes this earlier navigation restriction. These earlier results remain historical evidence.

The R2 correction reuses the existing background-update suppression guard while loading completed Preview toolpaths. A display-only load does not invent an update; an already-pending update is restored conservatively. Slice revision, ownership, fingerprint and admission guards are unchanged.

Select the intended plate and final view before obtaining a genuinely new MCP-owned slice, then export while its context remains current. Fresh owned completion/export was qualified with Preview visible on Artemis, Hephaestus, Vulcan and Vulcan plate 2. Prepare-to-Preview navigation still enters native reslicing and conservatively revokes ownership even if it reuses prior results. Navigation-transparent eligibility is not supported. A slice retry returning `already_sliced` cannot recover ownership; do not change customer print settings merely to manufacture eligibility. Manual/native export is a separate workflow.

Independent source review passed; the focused core suite passed 83 cases / 1,286 assertions, and the isolated full application build passed. Parent-operated offline GUI checks demonstrated four same-view exports, stable readiness beyond the former timer interval, real-edit invalidation, native raw byte parity, selected-plate archive checks, imported raw display with MCP off, calculator reslice updates and normal shutdown. The reviewer independently inspected that evidence rather than repeating GUI execution. R1 native archive parity and CLI results remain historical evidence.

These checks are bounded Linux synthetic qualification, not a blanket GUI or hardware PASS. The dynamic configured-hook fixture remains inconclusive; native no-moves/forced-exception, mutex exception recovery, full custom-plate GUI, modal/expiry/recreation/forced-race, other-platform and physical-printer coverage remain unqualified. Artemis's device label in the mixed import fixture did not establish full device-follow regression; Hephaestus/Vulcan and canonical process identities were observed. Existing malformed-owner CLI abort behavior is unchanged.

Source integration does not activate the export endpoint, change the installed runtime or launcher, edit live profiles, or configure a client. Commit, push, backed-up installation and client activation remain separate stages.


## Current navigation behavior and qualification — December 12, 2026

With export enabled, entering Preview reuses a completed MCP-owned result only while the full existing export-admission checks still accept that artifact. Three offline synthetic Prepare/Preview round trips passed on each of Artemis, Hephaestus and Vulcan without changing the owned context or printable G-code. Manual/imported/edited/otherwise unqualified results still follow native slicing; `already_sliced` never adopts an existing result. No ownership revision is restored or rolled back. With export disabled the existing native navigation path remains.

Preview timeline edits invalidate ownership before posting the deferred event and again before model mutation. Queued events, an active edit handler and a deferred native update refuse slice/export/process admission. The native update-flag ordering is preserved. A real PausePrint edit blocked export immediately; returning to Prepare did not recover the old artifact; a genuinely new owned slice and export succeeded. Clearing a transient flag never restores the previous ownership. Normalization that changes marker data may legitimately invalidate eligibility.

Independent R2 review passed the exact seven-file correction, including actual-body positive/negative controls and sanitizers. The separate full application build passed in 784.65 seconds. Native offline checks covered raw Artemis G-code and selected-plate Bambu sliced 3MF exports, independent credential scopes, unchanged printable bytes across navigation, and default-off imported raw G-code display. All four disposable sessions closed normally. Calculator connected after its private temporary-file read permission and remained displayed through a successful new owned slice; the screenshots round to identical totals, so a numerical refresh differential was not proven in this stage.

These are bounded Linux synthetic checks with native Bambu SDK disabled, not real-printer/reconnect qualification. Native UI coverage exercised PausePrint on one selected plate per profile; other marker types, nesting, dropped events and saturation have focused source-test coverage. Multi-plate navigation, every native event schedule, other platforms and hardware were not newly qualified. A posted edit that is never delivered conservatively leaves MCP actions refused until Plater recreation or application reopen; native UI remains available. Prior hook/exception/CLI/custom-plate/lifecycle qualifications and limitations remain unless explicitly superseded here.

Production/test bytes match the independent review and built source. Maintenance metadata records their hashes; source integration does not enable export or modify installed applications, launchers, clients, live profiles or companion services. Normal app configuration and one live filament preset changed during the qualification interval without a task write/restoration or proven attribution; no byte-identical live-state claim is made. Reconnect/session work remains on hold.

# Current maintenance source update — inspection-only MCP, December 9, 2026

This opt-in first stage exposes only app_state, plate_list, preset_list and settings_get through authenticated loopback MCP. It is off by default; a GUI launch must explicitly set ORCA_MCP_INSPECTION_PORT to a valid port. CLI mode does not start it. The separate private mcp-inspection namespace has bounded credentials and no takeover path. Timer-owned independent snapshots are read on network threads without GUI pointers; age/sequence and expiry are explicit. Generic actions, scripts/replay, plugins, edits, slicing, export/upload, printer control and sensitive/full-config reads are absent. See docs/HLSD/mcp-inspection.md for arguments, limits and activation.

The reviewed 27-file R4 patch 726458aa0dd80d4c383278cd3f3022fb6f62dec18c24836d3890090f4e7a319c is integrated on fd7725c2122830b334cde4715d589f25a48bbf90. Independent review found and closed maxItems enforcement and concurrent token-publication issues. Subsequent independently reviewed guards tolerate an unpublished MainFrame in the viewer-mode lookup and final login-panel visibility update; normal authentication/logout and slicing logic remain intact. An installed-baseline crash was reproduced with MCP disabled. The final isolated application passes that startup, enabled inspection and cold reopening, all with exit0. The 23-case/221-assertion core suite tests transport/dispatch; actual GUI runs qualify those startup guards.

Qualified application 833fa07e33c8ebb10a8e10f5e3cc1ae9f6cf54b2e63e580083e385f2c7ad77c7 was fully linked from an isolated private qualified cache, including affected header consumers. Original cache unchanged. Six application CLI fixtures preserve expected legacy/identity rejection behavior. Offline private-X11 synthetic GUI verifies all four reads, wrong-auth/action/secret/17-key denial, modal invalidation/recovery, three printer switches, independent same-name process IDs/settings, custom-only plate menus and recipes, saved 3MF reopening, stable restart token and calculator updates after slicing on all three profiles. Discovery is removed at normal shutdown. Integration removes exactly one extra final LF from each of 12 imported C++ files so the standard whitespace check passes. Every preceding byte, all GUI code and the frozen reviewed candidate remain unchanged. These mechanical EOF changes are recorded separately; no integrated-tree application rebuild or install is implied.

Limits: Linux software-rendered/offline fixtures only; Windows/macOS, physical printer/first-layer behavior and in-process language-change GUI recreation remain unqualified. Artemis fixture retains its baseline model-derived Generic Klipper Printer device label; no physical-device identity claim. Calculator startup/temp-Gcode read prompts required bounded approval in the disposable hidden-home namespace. Existing malformed-owner/variant CLI SIGABRT limitation and earlier maintenance limitations remain documented. Full upstream MCP actions are outside scope. No installed endpoint is activated by source integration.

The policy refresh binds these reviewed source/test identities and qualification only. Unrelated pins, root/branch/ancestry, tools/dependencies/cache, packaging/rollback and real clean-commit safeguards remain unchanged. The real gate must reject staged/uncommitted source; positive real verification belongs after commit creation. This stage prepares a commit without creating, pushing or installing it, restarting the companion or modifying live profiles.

---

# Current maintenance source update — custom-only plate menu, December 8, 2026

The main printer-block plate dropdown now lists only the configured plate types for a Klipper printer with a valid, nonempty custom table. This gives Artemis its own plate list while leaving Hephaestus/Vulcan's Bambu lists unchanged. The rule follows the selected printer's configuration, not a hardcoded display name. Other Klipper profiles with their own custom tables behave the same. Empty/non-Klipper defaults, vendor stock exclusions and missing-ID recovery remain available. Advanced local built-in fallback UI remains for legacy project compatibility.

Drawing or synchronizing the menu does not silently select the first custom plate for an old built-in project. Existing local built-in overrides are not erased because the main menu hides those entries. Stable IDs, material temperatures, Z adjustments and slicing behavior are unchanged. Loading a project now refreshes the custom menu only after final printer/project settings exist, restoring the loading flag first and synchronizing the selected ID without a user-change notification. The first candidate exposed a cold Bambu-start-to-Klipper-project stale-menu bug; the reviewed R2 corrects it.

Exact two-file patch SHA256: `3e014aa17eab2af483e5479bf813e5543f4ca952ee3ed043391e0c48df5ab73d`, integrated on `68fb857fab691f2c67c22d0b4455da52a518f003`. Independent R2 review passed with zero must-fix findings and independently compiled actual-body UI/config doubles plus the real parser:24 cases/46 assertions pass, baseline fails13 and exact R1 fails the one completion regression. A fresh whole Plater translation unit, GUI archive and application link passed using qualified unchanged core/GUI/PCH consumers in a private build copy; no headers/layouts changed. Existing TBB/parentheses warnings were preserved, not modified. Native offline synthetic GUI checked the two-entry custom list, six Bambu stock rows, correct second ID, project reload and exact cold Bambu startup-to-Klipper project opening; both R2 runs closed normally with exit0. Reopened export retained60/55C and first model Z0.19. Qualified binary SHA256: `6a24ce07be571049d9b1417b76ab5562a7d63088ca30b87cf7bc35ccfb78df55`.

Limits: focused UI/config doubles and inspected synthetic Linux GUI evidence; no independent native GUI rerun, real Artemis profile migration, hardware or other-platform qualification. Earlier R1 cold-menu failure and requested shutdown outer143/no supervisor record remain preserved; R2 normal exits passed. Initial harness compilation lacked the initialized nlohmann include root, then passed with the explicit existing dependency source. Existing physical/macro/online LAN/calculator/CLI limitations and the historical unattributed Artemis preset discrepancy remain documented below. No live profile is changed by this source integration.

The policy refresh changes only reviewed source/test identities, this documentation and their qualification record. Unrelated pins, ancestry/root/branch/clean-commit, tool/dependency/cache, packaging and rollback guards remain unchanged. Exact qualified source bytes are reused at integration rather than rebuilding/relaunching the application. The real updater source gate must reject staged/uncommitted source; positive real verification follows commit creation. No commit, push, runtime installation, service restart or printer action occurs during commit preparation.

---

# Current maintenance source update — custom Klipper plates, December 8, 2026

This update adds user-entered named plates for Klipper printers, with first/later-layer bed temperatures and a slicer Z adjustment per actual material type. Stable plate IDs and the printer-owned material table survive preset/project saving; each plate can inherit the project choice, select its own custom type or explicitly use a built-in type. Missing material mappings and conflicting bed-contacting Z adjustments reject export. Existing stock/empty/non-Klipper behavior and first/highest bed-temperature policy are retained. The adjustment composes with slicer Z, not probe calibration or an additional SET_GCODE_OFFSET command. Existing material MPC macro cleanup/reload was separate work; this source change does not edit firmware files.

The exact reviewed 26-file R4 source is integrated on `5c7abd32ec16ee34ca330de11502f262cb4c3dec`. Independent R3/R4 review passed after corrections for local plate ownership, inheritance clearing, unused first material metadata and two selector visibility paths. R4 patch SHA256: `fed786c0e3f9005ce56796278a9f08e4d157be8596ac4ef06c3e12c69bb00b05`. A fresh 849-step affected core/GUI/PCH application build passed. R4 changed only Plater.cpp after that build and rebuilt it, the GUI archive and application in a separate verified build copy. Native tests passed 27 cases / 157 assertions; the R4 visibility regression passed six cases / 17 assertions and rejected the old layout. Offline disposable native GUI creation/save, printer visibility switches, custom/built-in/inherit/reset transitions, actual 3MF persistence, cold reopen, reslicing and G-code export passed. A CLI roundtrip of a GUI-saved project passed. Qualified binary SHA256: `9b2b48ab0c2b986aea2c8335f910fd447758489fb2bfedfb647e0d61d3da178e`.

Limits: Linux/offline qualification only; arbitrary user-authored start/purge macro coordinates and physical first-layer/thermal/probe acceptance remain separate. Same-count native rename was not exercised. Prior live LAN/calculator and filament-column limitations remain as documented below. The earlier R4 GUI requested close had outer status143 with no supervisor exit record; the independent cold run exported correctly and closed normally with exit0. One existing Artemis printer preset differed from its private before-inventory during qualification; attribution is unresolved and it was left untouched. Full live-profile equality is not claimed. Integration does not write profiles, firmware, installed runtime or updater and does not restart services.

This refresh pins only reviewed source/test identities, this documentation and their qualification record. Existing ancestry/root/branch/clean-commit, tool/dependency, packaging, identity and rollback guards remain intact. Native binary qualification is reused through exact source-hash equality, not presented as a new integrated-tree build. The updater must reject staged/uncommitted source; positive real clean-commit verification follows commit creation. Source integration and commit preparation do not create a commit, push or install.

---

# Current maintenance source update — LAN printer switching, December 8, 2026

The reviewed R2 source is integrated for commit preparation from `8060d1a2a924b36bf2a78db58ee932628d3f597b`. A queued LAN result for an old printer can no longer query that printer, clear the new selection, disconnect the new client or post obsolete UI results. Suppression clears the old object's pending flag so it does not stay unavailable in later printer choosers. R1 independent review found that cleanup regression; R2 corrected it before qualification. Reselecting an already connected LAN printer retains its connection after the success callback clears the transient pending flag. Current-device handling, cloud handling, shutdown guards, saved-device/preset identity rules and disconnected retry policy are preserved.

Focused actual-body adapter checks pass 20 cases / 78 assertions; baseline and each single-fix removal fail as expected. The independent R2 regression passes 23 cases / 73 assertions and an extended suite passes 27 / 105. Prior device-selection checks pass 18 / 42. Both actual affected GUI translation units compiled without stale PCH; a private GUI archive replacement and complete application relink used 129 pinned qualified unchanged inputs. No header/layout changed, and dependencies were not rebuilt. Separate offline copied-profile GUI checks passed Hephaestus→Vulcan→Hephaestus, native slicing and matching calculator state, cold restart and saved toy-project reopening. Both runs closed normally with exit 0. Those GUI checks were not independently replayed.

The calculator requested read permission for generated temporary G-code. A pending request timed out while waiting; allowing that file and one Refresh restored the result. A new path after restart needed permission and one Refresh again; Hephaestus reslicing within the first run updated without Refresh. No unattended calculator acceptance is claimed.

Limits: the captured vendor SDK SIGSEGV and the owner's online blank calculator are not proven fixed; calculator bootstrap is unchanged. The selected-device guard uses IDs, not connection-generation tokens, so A→B→A and SDK lifetime/threading remain unqualified. Existing connection health uses a recent-update heuristic, not proof of a healthy socket. Offline GUI uses sanitized private copies without real links and cannot qualify LAN reconnects, printing or other platforms. The prior filament-column CLI limitation remains documented below. No live profiles, device links, quotes, installed runtime, updater, services or printer state are changed by source integration.

Run the focused offline source fixture with `python3 -B scripts/test_lan_connection_callbacks.py`; it extracts the actual callback/selection bodies and compiles synthetic C++17 wx/SDK adapters. No credentials or hardware are used. Exact reviewed patch SHA-256: `112c3519c1cf2e8495ebe870bd183ac1160969d7bfa80dc15368a39abfd212b2`. This metadata refresh preserves unrelated pins and every clean-commit/tool/dependency/rollback guard. The real updater source gate must continue to reject uncommitted work; positive clean-commit verification belongs after commit creation.

---

# Current maintenance source update — legacy filament columns, December 8, 2026

The independently reviewed five-file compatibility candidate is integrated on maintenance commit `1b6cf384eb0228b39dd13ae53bd38e7039875d46`. Reviewed patch SHA-256: `91ee4f71dc723df3d237a3e365abd013d2e42c7ab1dd93ce8d97c4c55fdfeec9`. The CLI fills missing Direct Drive Standard columns only for a nonempty short Standard table with explicit sequential owners 1..N and a known filament count of at least two. Complete/multi-variant tables and explicit High Flow, Bowden, unknown or mixed variants are untouched. Existing ownership validation, raw-owner caching and physical-extruder resolver remain unchanged.

Focused native checks passed 596 assertions in 23 cases, with the old CLI-boundary control reproducing the failure. The actual CLI was then freshly compiled and linked with the qualified candidate core and unchanged current GUI/dependency objects. Across 22 baseline/candidate runs, the ordinary saved-project path now imports/slices/exports short legacy columns; the baseline rejects them. Eleven successful G-code outputs preserve separate 20/2 mm³/s limits and the second placeholder 2. Full exported settings match for already complete, explicitly resolved and multi-variant controls; the repaired saved-project export equals the complete baseline export. Independent source and CLI evidence review found no actionable findings.

Known limitation: `--uptodate` with missing custom presets and a short legacy variant table still rejects filament 2 compatibility in both baseline and candidate (CLI return -100 / process exit 156). This candidate does not establish full upstream parity or weaken the resolver. The pre-existing CLI update producer also rebuilds some invalid/short owner arrays before consumer validation in both versions; universal rejection of malformed imports is not claimed. Headless thumbnail warnings, GUI rendering, Windows/macOS and physical printer behavior remain outside this qualification.

The maintenance policy refresh binds only the reviewed source/test identities, this documentation and their qualification record. All unrelated pins, required paths, ancestry/root/branch/clean-commit, dependency/tool, packaging and rollback controls remain intact. Exact-source evidence is reused at integration; this stage does not rebuild or install an application. The actual clean-source gate must reject staged/uncommitted work; a positive real check belongs after commit creation. No commit, push, installed runtime/updater/profile/quote change, companion restart or printer action is included in commit preparation. Historical stage notes follow unchanged.

---

# Current maintenance source update — non-Bambu Calibration tab, December 7, 2026

The exact independently reviewed two-file candidate is integrated on top of `84cd875947061ecca67246a7ed60692d46b4aa90`. Patch SHA256: `70d89a394d8393907a2087911c7639961de46e355afdf2d65500e888ffc06e02`. Switching to the web Device view now retains the shared Calibration tab, and switching back to a native Bambu view does not insert it twice. The tab stays after Project and before plugin pages. Contour Compensation and XY Shrinkage / Skew remain available to non-Bambu FFF profiles. Existing device wizards, capability/disconnection checks, Device routing, multi-device behavior and plugin relayout are unchanged. A selected non-Bambu preset is not a device-permission boundary; the existing panel can restore selected-device metadata when shown.

The focused independent review found no must-fix issues. It verified exact source/evidence/build bindings and independently replayed private copies of the actual-function fixture: 512 scenarios / 2,560 transitions pass; unchanged baseline produces 640 expected failures. A fresh MainFrame compilation without an old PCH and relink against the verified combined infill/100×2 runtime passed. This is a targeted compile/relink, not a full dependency rebuild. Athena's separate disposable offline stock-Prusa GUI checks observed both general panels, the actual 100×2 model loader, Prusa→Bambu→Prusa tab retention, and the XY menu shortcut; the application exited 0. Recorded screenshots were reviewed, without independent GUI replay. Real printer-agents-enabled/multi-device GUI/backend, connected-device effects, cross-platform rendering, Apply actions and physical printing remain unqualified. See `tests/manual_calibration_tab_visibility.md` for the full checklist.

`policy.json` adds only the two reviewed file pins/tracking and their review/GUI provenance. All previous pins, ancestry/root/branch/clean-commit, dependency/tool, packaging and rollback controls remain. The actual clean-source gate must reject this staged/uncommitted preparation; its positive check belongs to the later commit stage. Reviewed native/GUI evidence is reused for byte-identical source. The prior combined infill/100×2 runtime was separately built, installed and owner-confirmed; those completed stages supersede the older pending descriptions below. This new visibility fix is not installed by source integration.

No commit, push, new build, runtime/updater/profile/quote change, companion restart or printer action is part of this stage. Historical notes below retain the facts and limits of their original stages.

---

# Current maintenance source update — sparse infill strategy, December 7, 2026

The reviewed 17-file sparse-infill candidate is integrated on top of Calistar commit `9de1f8b4683341a2171d328f4e5027609da8b0e1`. Its exact patch SHA256 is `8f2ba79de8e668fe15db9f53e58cf95483797d175a1f973143c440a0aa44a2eb`, originally qualified at `d23fbe8cbb407272eeeed1378db946cf221a15b3`. All 17 integrated files retain the tested/reviewed bytes; intervening Calistar files are disjoint and preserved.

The Advanced Strength > Infill selector adds Default, Crossing and Non-crossing for Grid, Triangles, Tri-hexagon, Cubic, Quarter Cubic, Adaptive Cubic and Support Cubic. Default retains this fork's old execution paths, including missing-key behavior. Explicit strategies affect only supported sparse internal infill; region grouping, object/part overrides, normal and anchoring paths, and infill-preparation invalidation follow the tested implementation. The existing contained Coincident connector and TPMS/Gyroid implementations remain unchanged. See `docs/HLSD/sparse-infill-strategy.md` for mode and smoothing behavior.

Independent focused source/native review found no must-fix findings: 27 native cases / 24,123 assertions pass, both omitted-key and explicit-Default results match 84 baseline combinations each, and the ignored-selector control produces 14 expected failures. A separate full isolated infill application build compiled 417 fresh GUI consumers of the changed native layouts. Athena's disposable Linux GUI checks observed visibility/options, native project persistence, actual reslicing and automatic calculator updates. Application/GUI evidence was not independently replayed/reviewed. Tests are bounded Linux samples, not exhaustive geometry, physical clearance/strength or cross-platform qualification.

The first isolated GUI launch exited SIGSEGV while a permission dialog was open, before selector checks; no backtrace establishes its cause. That startup limitation remains unresolved. Successful calculator qualification used late activation after main-frame startup. This source integration does not claim cold-start repair. Earlier Calistar saved-export/wrapper limitations also remain documented.

`policy.json` refreshes two prior reviewed hashes, adds 15 other reviewed identities/required tracking, and appends review/GUI provenance. All previous pins, tracking, feature history, ancestry/root/branch/clean-commit, dependency/tool, packaging and rollback guards remain intact. Integration checks include the combined calibration-panel headers; prior exact native/GUI evidence is reused. The isolated infill binary predates Calistar, so no combined runtime/package is claimed. A later combined build must rebuild affected consumers before installation.

The actual updater gate must reject this staged/uncommitted preparation; a positive real clean-commit check follows commit creation. No commit, push, installed runtime/updater change, profile/quote/service or printer action is included. Historical notes below retain earlier stage descriptions.

---

# Prior maintenance source update — Calistar 100x2, December 7, 2026

The independently reviewed Calistar model change is integrated on `maintenance/calculator-startup-integration`, starting at `d23fbe8cbb407272eeeed1378db946cf221a15b3`. The eight source/test/resource files match the isolated tested candidate byte-for-byte: patch SHA256 `7eeaaff17cfdf10602f2e1677c491af146f5ea5b1dee179ae1767134f39d1b94`. The shared XY Shrinkage / Skew page loads the unmodified pinned upstream `calistar_100x2.stl`, shows two axis positions (100/50 mm) and one diagonal pair (100 mm), and uses the matching two-position measurement guide. The frame envelope is 108×108×4 mm; 100x2 denotes nominal width and measurement count. Existing generic mathematics, two-decimal shrinkage result/apply behavior and confirmation/preset guards remain unchanged. Legacy 120x3 assets remain inactive but available.

Focused independent source/build/evidence review approved this exact patch with no must-fix findings. Nine actual selected header-only calibration cases / 81 assertions pass; restoring stale 120/80 mm nominal constants gives 11 expected failures. The sole production consumer was freshly compiled with candidate headers and the application relinked against hash-verified matching unchanged baseline objects. This is not a fresh full release/dependency build or full CMake test-suite run. Separate disposable Linux observations show the correct loader/model/diagram, 100/50 and single-diagonal fields, 99.00% synthetic contraction, and confirmation-gated zero-skew command preview. No owner measurements, Apply/Copy operation, physical print or independent GUI replay was performed.

Saved-project export did not complete and remains NOT QUALIFIED. The native save-dialog backtrace is consistent with an AT-SPI/DBus wait, but no baseline control establishes causality. A second launch with accessibility automation disabled completed the scoped checks. Supervisor-observed application exit 0 and outer wrapper exit 143 remain distinct; wrapper cleanliness, persistence and broad GUI stability are not claimed passed. The reviewer judged these limits non-blocking for this bounded source integration, which changes no serialization path.

`policy.json` refreshes the two existing reviewed source identities, adds the other six reviewed file pins/required tracking, and appends exact review/GUI provenance. All earlier pins, ancestry/root/branch/clean-commit rules, dependency/tool identities, packaging and rollback guards remain in force. The actual source gate must reject this uncommitted integration; a positive clean-commit check belongs to the later commit stage. Exact-source native/GUI evidence is reused, without another build or cache relocation.

This source integration changes no installed runtime, deployed updater, normal profile/quote, companion service or printer. No commit, push or installation is included. The separate sparse-infill candidate remains outside this integration. Historical notes below retain their earlier stage descriptions.

---

# Prior maintenance source update — Moonraker saved identity, December 6, 2026

The independently reviewed Moonraker saved-identity fix is integrated for commit preparation on `maintenance/calculator-startup-integration`, starting at `67da98701759ea6e572dee63c76c990aabb36caa`. The four source/test files match the isolated tested candidate byte-for-byte: patch SHA256 `e7a9083c52e71c1ff5a709570f6d171b8a3a9b1ea6584bc33d18b085f4aa8d43`, adapted from upstream [#17969](https://github.com/OrcaSlicer/OrcaSlicer/pull/17969), commit `f11840579d474fb5d91eb7569a08459fbdcb67b5`. A matching saved device/agent supplies model identity; absent or other-agent records retain the edited-preset fallback. Connection signatures, URL/TLS/credentials, threads and saved data schema stay intact. The separate startup migration patch is inapplicable to this baseline and excluded.

Focused independent source/native review approved this exact candidate with zero must-fix findings. Four real Catch2 cases/179 reported assertions pass; restoring the old preset-only behavior produces13 expected model-identity failures while the fallback case remains green. Changed implementation/test/control objects were compiled with candidate headers and positive/control tests plus the application were relinked against verified matching unchanged base inputs. This is not a full fresh release build or newly exercised CMake test discovery. Separate disposable Linux GUI checks preserve identity across a mismatched preset and restart, show the expected mismatch warning, and sync simulated PLA/PETG with the matching preset. No real printer was contacted; those GUI observations are separate from independent source/native review.

`policy.json` adds the four reviewed source/test identities and required tracking plus review/GUI provenance. All previous pins, root/branch/clean-commit/ancestry and dependency/tool/package guards are preserved. CMake registers the focused `[PrinterIdentity]` tests in the existing slic3rutils target. Actual source-gate success requires a clean commit; this staged preparation must be rejected. Exact-source native/GUI evidence is reused without another native build or relocated cache.

The installed runtime remains the accepted calculator startup fix. This preparation changes no deployed updater, calculator wheel, normal profile, companion service or printer. Commit creation/push and backed-up installation are separate stages. Historical notes below retain earlier states and do not supersede this update.

---

# Prior maintenance source update — calculator startup, December 6, 2026

The independently reviewed calculator startup fix is integrated for commit preparation on `maintenance/calculator-startup-integration`, starting at `7e31480bb520a7c5f0f9246dd2f4a9d81a42e7fa`. The production change and two fixture files match the isolated candidate byte-for-byte: patch SHA256 `24e2ca531cd5b92c9ab25b4f4b60f10f2c67e0ff749d35ff9e6f065bbee33c8e`. Plugin-page event handlers and scripts are attached before explicit bootstrap navigation; only the intended bootstrap document releases the readiness gate. Existing registration, once-only loading and lifetime fences remain unchanged.

Focused independent source/evidence review approved this candidate with no must-fix findings. Both assertion-enabled fixture programs pass, and the old production constructor fails the same early-completion regression as expected. The changed production implementation was compiled and relinked using verified matching unchanged base objects. Three disposable warm-profile Linux starts and an automatic synthetic slice-to-calculator update passed. This is not a fresh full maintained-path build; no cache was copied or relocated. The owner's exact failing sequence was not captured, other platforms/unusual installation URLs remain unqualified, and the separate fresh permission-modal startup crash remains open.

`policy.json` refreshes only the three reviewed identities and adds review provenance. All existing source/root/branch/clean-commit/ancestry, dependency, tool and package guards remain in force. The actual source gate must reject this uncommitted state; a positive committed-state check follows commit creation.

The installed runtime remains correctness batch 2. This preparation changes no installed binary, deployed updater, calculator wheel, normal profile, companion service or printer. Commit creation/push and backed-up installation remain separate stages. Historical notes below retain earlier states and do not supersede this update.

---

# Prior maintenance source update — correctness batch 2, December 6, 2026

The reviewed Bambu smooth-arc timing and Python import-diagnostics ports are integrated for commit preparation on `maintenance/calculator-startup-integration`, starting at `6d8db34c57a02c4e1aa1fa4b0cf6ba737012cab8`. The five source/test files match the isolated tested candidate byte-for-byte: patch SHA256 `01b9e4b07939aca987fbe06fd95633837e9f0d2e0ce8ffbb2400a71cdfd4f517`. Upstream merge commits are `bb22a2416ff17f3311c1e90ee9675bfd41126e95` (#17591) and `b91017a63a03ffad7824956281992a58726f6dfa` (#18091).

Focused independent source/native review approved this exact candidate with no must-fix findings. The fresh isolated Release build and 26 targeted native cases pass with zero skips; separate disposable GUI checks show the original synthetic import RuntimeError/traceback and matching 1m46s CW/CCW planar arc previews. These checks are Linux-only and do not claim physical timing accuracy or exhaustive helical, malformed, full-circle, restrictive-limit, junction-deviation or concurrent-plugin qualification.

`policy.json` adds the five reviewed identities and provenance while preserving all prior pins, clean committed-descendant/root/branch guards, dependency/tool identities and ancestry base. The real source gate must reject staged/uncommitted changes; a positive committed-state check follows commit creation. This integration reuses exact tested source identities and does not claim a second native build from the maintained path or relocate a native cache.

The installed runtime remains the accepted first batch. This source preparation changes no deployed updater, calculator wheel, normal profile, companion service or printer. Commit creation/push and backed-up installation remain separate stages. Earlier preparation notes below are historical and do not supersede this state.

---

# Prior maintenance source update — December 6, 2026

The three adapted upstream ports, calibration review fixes and two-decimal final XY shrinkage result are integrated as the next staged commit on `maintenance/calculator-startup-integration`, starting from `4352de8e0064bebaab14b45adcf9fd4858eb906b`. The source matches the already installed and tested isolated candidate. Source integration changes no installed runtime, profiles, calculator wheels, companion service or deployed updater.

`policy.json` retains the clean committed-descendant, branch/root, dependency and tool gates and refreshes accepted identities for all 17 changed source/test files. The ancestry base remains unchanged. The source gate must reject the staged/uncommitted state; its positive real committed-source check follows commit creation. No dirty-state bypass is added.

Validation evidence for this revision: 26 passing native cases in the exact isolated source; temperature calibration generated/sliced with conflicting project/plate mappings; XY native GUI calculation/apply round-up/down and saved-value checks; owner screenshots confirm both normal calculators connect and show current slice data after backed-up installation. Platform and generator coverage remains limited as recorded in the focused reviews. This source integration reuses those exact native source hashes; it does not claim a second native build from the maintained path.

The historical preparation notes below describe earlier stages. Their pending/deployed-path wording is retained as history. Current source integration and a prepared commit do not themselves perform another build/deploy or source push.

---

# 3le maintenance integration candidate

Prepared 2026-11-18. Uncommitted source preparation only. Installed runtime, updater and desktop entry are unchanged. Do not install or invoke build/deploy from this candidate until independent review, commit approval and a separately approved owner-run build/activation phase.

## Source policy

The dedicated branch is `maintenance/calculator-startup-integration` in `/home/elemental/Applications/OrcaCustom/worktrees/calculator-startup-integration`, rooted at 6f05ad94cc4c89caacc3f0e83f8272025670ad2c. Native changes are exactly the reviewed production R3 plus permanent startup correction. The two held checkouts are not migration inputs.

`check_source.py` is read-only. It requires the exact repository root/branch, base ancestry, a clean index/worktree (including untracked files), committed maintenance artifacts, and exact reviewed native/package/fixture hashes from `policy.json`. Consequently this uncommitted candidate MUST fail its real gate. After review and owner-approved commit it can pass; HEAD is not hardcoded forever to the base commit. New upstream merges or adaptations require review, tests and explicit pinned-identity/dependency-policy refresh. Branch and hashes are maintenance consistency controls, not signatures or authorization to deploy arbitrary future commits.

Dependency hashes are retained from the preserved successful owner-run environment. The explicit prefix is the existing `work/dual-nozzle-reliability/deps/build/OrcaSlicer_dep/usr/local`, used read-only. The first native build in this new worktree must be fresh. Existing build caches are rejected unless source root, compiler, Ninja Multi-Config generator, dependency prefix, Python root and disconnected-fetch policy match. No old native build directory is copied or relocated. No `-d`, `-u` or arbitrary build flags are accepted by the candidate updater. Changing compiler/ABI/dependencies requires a newly reviewed configuration/cache plan.

## Versioned calculator

`orca-print-calculator/baseline` is the original 0.6.2 wheel-derived source. `source` is the exact production 0.6.2+3le.connect.r3 tree, with Python and embedded generated HTML/JS. This is not the missing upstream frontend project; no rewrite is claimed. `plugin.patch`, `PROVENANCE.json` and `reproduce.py` retain the deterministic transformation. `orca_print_calculator_any.whl` is the exact existing production artifact (SHA-256 70209977be3719782beab5a6bc8e0b083fe597f35d84dc7cad42f8a6f2edac1b).

File-only reconstruction, with a NEW output directory, is:

```
python3 -B tools/3le-maintenance/orca-print-calculator/reproduce.py /absolute/new/output
```

It checks pinned inputs, reconstructs the source, builds RECORD and writes the fixed-order/timestamp wheel. It does not install or access user data. The updater validates this package but does not replace installed wheels. Upstream marketplace replacement is separate from native updates and could discard these customizations; no user update settings were changed.

## Candidate updater

`orca-custom-update.original` is the exact installed updater at preparation time. The candidate `orca-custom-update` points explicitly to this worktree; its old deployed copy still points at the held worktree. Merely committing here does not change the desktop shortcut.

For build/deploy, the candidate gates source BEFORE log-directory creation, window closure, compilation or service operations. It fixes the dependency/Python/local-uv paths through `ORCA_EXTRA_BUILD_ARGS`, disables fetching, and uses a network-isolated bubblewrap build with a cleared environment, compiler cache disabled, and host files read-only except this new worktree. Dependencies outside it remain read-only. The default is one compiler job (explicit 1–4 accepted). Unavailable tooling, packaging/network requirements or tracked-source writes fail closed; no download/install fallback or dirty-file whitelist is supplied.

It keeps the existing cloud/height and TravelOptimization tests and adds the maintenance Python contracts, exact calculator reconstruction, and the two actual readiness C++ fixtures with Debug assertions (`-UNDEBUG` plus forced assertion header). Those native fixtures were previously owner-qualified with synthetic GUI boundaries; this new maintenance test wiring has NOT been compiled or executed. Their historical copied README's unexecuted label describes initial fixture preparation. Real wx/backend/platform lifecycle qualification is still separate.

Source/cache checks run again after building and before deployment. `build.json` retains the real committed HEAD and status through the original provenance code. The required maintenance files are committed and policy-checked; the full revision identifies their policy. The original package checks, backup/swap recovery, process closure, companion-job confirmation, stop/start and rollback logic are unchanged. `rollback` remains available independently of the clean source gate; it never rebuilds. No updater pulls/fetches or switches a source branch automatically.

## Checks and remaining owner steps

Run only non-native preparation tests now:

```
python3 -B -m unittest discover -s tools/3le-maintenance/tests -p 'test_*.py'
bash -n tools/3le-maintenance/orca-custom-update
```

Synthetic Git-query adapter tests exercise committed/dirty/untracked/staged/wrong-branch/wrong-root/wrong-ancestry/missing-file states without making commits. File/cache tests reject altered accepted code and incompatible caches. A real read-only gate run must reject this current uncommitted state. Positive real committed-source and native build/packaging behavior remain unexecuted until approved.

Next: independent review of packaging, source policy, updater sandbox/dependency mapping and test wiring; owner-approved commit in this branch only (no held work); then separately approved owner-run build and package verification. If build_linux.sh generates tracked translation/source changes, stop for review rather than weaken the clean gate. This updater requests directory-runtime packaging only, omitting optional AppImage creation. No AppImage download/helper path is requested. A pre-existing build/package is refused: preserve/archive that generated directory explicitly before a later approved run, rather than silently reusing stale outputs. Required launcher/binary/profile outputs and exact executable resources/tools/uv/uv must exist, even in build-only mode. Failed packaging or missing output stops the run. The existing 4-job desktop script remains deployed and unchanged.

Only after those gates should a separate owner activation replace the deployed updater script (retaining its old copy), then the ordinary desktop entry can use this source path. No updater installation command is issued in this source candidate. There is no need to replace the accepted production runtime now. Commit/push, native builds and updater/runtime activation have not occurred.


## R3 review corrections (2026-11-20)

SI-01: directory runtime is the sole artifact contract; no `-i` or AppImage fallback. A fresh output is required and the directory inventory is sealed after tests. The run refuses a pre-existing package directory; do not delete evidence automatically.

SI-02: after acquiring the updater lock, capture the clean committed starting HEAD, policy hash, all maintenance helper/package/fixture identities and external tools. Recheck the same run identity after build/tests. `build.json` is generated from that captured identity, never a fresh HEAD lookup. The sealed package and copied staged inventory are compared, including launcher/binary content and executable permissions. After companion job/results confirmation the final guard runs before stop, and again immediately before runtime swap. Rollback bypasses these source/build checks. Checks occur at boundaries rather than locking ordinary Git editors: keep the source unchanged throughout an owner-run build/deploy.

SI-03: policy pins the exact preserved external uv path/content; it must be a regular executable file before build. Capture verifies the actual supplied build path matches policy. Its bundled resources/tools/uv/uv must also have the approved content and be executable before package sealing/staging/activation. No uv invocation or replacement is part of these checks.

`tests/test_run_contract.py` exercises actual run-contract functions with synthetic files/Git-query responses for clean descendant changes during build and readiness wait, dirty/policy/helper drift, external/bundled uv failure cases and staged package/provenance integrity. `tests/test_packaging.sh` extracts only the relevant shell functions, replaces build/service interactions with stubs, and checks packaging success/failure/missing tooling/missing output, post-wait guard placement, and rollback bypass. It never sources the live updater entry point, invokes a compiler/uv or controls a service. Both are wired into future updater tests. The prior unexecuted native/build caveats still apply.


## R4 narrow review corrections (2026-11-20)

The bundled uv check follows the actual CMake producer, directory packager and runtime lookup: `resources/tools/uv/uv` is the regular executable, while `resources/tools/uv` is its directory. A flat executable at the directory path is not accepted. The pinned external tool/path and run identity rules remain unchanged.

Root `build.json` is reserved: the build-output inventory rejects any existing entry there, including regular files, directories, internal/external/dangling links or a link to the package root. The copied fresh stage is revalidated against the seal before provenance creation. Directory-relative `O_CREAT|O_EXCL|O_NOFOLLOW` creation refuses a pre-existing entry (including one inserted after validation) and never writes through it. Final validation uses explicit stage inventory mode, requires regular non-symlink provenance, reads it without following a symlink and compares it to the captured run identity. A generated provenance file is not allowed back into fresh build-output mode. The updater's provenance operation now receives the seal and stage directory, rather than an unrestricted output filename.

Synthetic regressions cover the actual nested uv layout, flat layout rejection, missing/changed/nonexecutable bundled tool, reserved entries and root-directory symlinks, outside/internal sentinel preservation, a simulated validation/open race, exclusive creation refusal and valid generated-stage provenance. No actual uv, native build or service operation is executed by these tests. SI-01/02 boundary/source/rollback contracts remain unchanged.

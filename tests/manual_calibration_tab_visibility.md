# Calibration tab visibility across printer profiles

Use a disposable local configuration without connected devices or owner data.

1. With printer agents disabled, start with a non-Bambu FFF preset (e.g. Prusa MK3S). Confirm Calibration remains after Project and before plugin tabs.
2. Open Contour Compensation and XY Shrinkage / Skew. Confirm both general tools render without a connected Bambu device; load the bundled 100×2 model. Do not Apply, send a calibration command or start a print.
3. Switch Bambu → non-Bambu → Bambu repeatedly. Confirm one Calibration tab throughout, usable after each switch, and no duplicate/lost Project or plugin tabs. Repeat starting with a non-Bambu preset.
4. Repeat with printer agents enabled, covering native Bambu and web non-Bambu device layouts, with multi-device mode disabled and enabled. Calibration must stay singular and accessible; existing Device and Device (Web) rules must be unchanged.
5. Confirm Bambu-only Pressure Advance / Flow Rate device wizards retain their existing disconnected/capability checks. The visibility fix grants no device capability or printer-control permission.
6. Confirm the top Calibration → XY Shrinkage / Skew menu opens the same panel for both preset families. Confirm the general contour menu still opens its existing model-generation tool.

The synthetic native fixture executes the actual show_device body against a tabbook/device-layout boundary; it establishes tab presence, uniqueness and ordering across transitions, not real wx rendering/backend behavior. Follow the disposable GUI checks above for that coverage.

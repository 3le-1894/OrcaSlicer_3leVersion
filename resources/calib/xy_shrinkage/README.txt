Calistar XY shrinkage calibration

Model: calistar_120x3.stl, unmodified upstream asset.
Author/project: dirtdigger/fleur_de_cali (now Calistar).
Source: https://github.com/dirtdigger/fleur_de_cali
Revision and SHA-256 hashes: PROVENANCE.json.
License: GPL-3.0; full upstream license in LICENSE.

Measurement positions, outermost first: 120, 80, 40 mm.
Each nominal applies to both the inside and outside reading.
Measurement guide: https://github.com/dirtdigger/fleur_de_cali/wiki/Measuring
Calculation reference: worksheet/docs/javascript/calibration.js,
setNominals() and updateShrinkage() at the pinned revision.

The local calculator uses the upstream sum-of-lengths shrinkage formula,
requires complete inside/outside pairs on each axis, and shows separate X/Y
results. It is a focused shrinkage tool, not the full Calistar worksheet:
no diagonal/skew calibration, motor adjustment or statistical uncertainty model.
The entered caliper accuracy provides a conservative axis difference bound.

Loading creates a normal project and prompts about unsaved work. It applies
zero contour/hole compensation and disables automatic circle compensation
to the test object only. Print using one filament, unscaled and unrotated;
cool and remove from the bed before measuring. Preserve normal flow/cooling.

The apply action edits filament_shrink in the current edited filament,
across all its existing nozzle variants. It does not save the preset to disk.
It refuses pending results after a target name/shrinkage change, and blocks
unequal axes outside the accuracy bound, oversized prints or apparent
shrinkage above 5%. Save a user filament preset and reprint to verify.

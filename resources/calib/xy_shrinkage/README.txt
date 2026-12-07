Calistar XY shrinkage calibration

Model: calistar_100x2.stl, unmodified upstream asset.
100x2 means 100 mm nominal width and two measurement positions per axis;
the supplied STL remains 4 mm tall. It is not a scaled 120x3 model.
The previous calistar_120x3.stl is retained as an inactive legacy asset.
Author/project: dirtdigger/fleur_de_cali (now Calistar).
Source: https://github.com/dirtdigger/fleur_de_cali
Revision and SHA-256 hashes: PROVENANCE.json.
License: GPL-3.0; full upstream license in LICENSE.

Measurement positions, outermost first: 100 and 50 mm.
Each nominal applies to both the inside and outside reading.
The built-in diagram labels these positions x1/y1 (100 mm) and x2/y2 (50 mm).
Blue arrows show outside contacts; red arrows show inside contacts. Use the large caliper jaws for outside,
and the small jaws from above for inside, resting on the provided ledges.
Keep the part top-side up and the center notch at the upper right.
Reseat and repeat each reading three times; enter the average.

measurement_guide_100x2.svg is the unmodified upstream meas_pts_2.svg.
The UI uses its full-viewport 575x575 PNG rendering; source and derived
hashes/renderer are recorded in PROVENANCE.json. The original three-position
measurement_guide.png is retained as an inactive legacy asset. D/d diagonal
labels are used only for XY skew, not shrinkage.
Measurement guide: https://github.com/dirtdigger/fleur_de_cali/wiki/Measuring
Calculation reference: worksheet/docs/javascript/calibration.js,
setNominals() and updateShrinkage() at the pinned revision.

The local calculator uses the upstream sum-of-lengths shrinkage formula,
requires complete inside/outside pairs on each axis, and shows separate X/Y
results. It includes XY shrinkage and a separate XY skew calculator. It does not
include XZ/YZ skew, motor adjustment or a statistical uncertainty model.
Separate outside and inside jaw accuracy limits provide a conservative axis
difference bound. The defaults are +/-0.02 mm outside and +/-0.04 mm inside
for the owner's Mitutoyo CD-6 inch ASX. Use accuracy limits, not display
resolution. Each measurement pair contributes one of each limit; repeated
readings do not reduce these systematic error bounds. Accuracy affects the
axis-agreement check, not the calculated shrinkage percentage.
Reference: https://www.mitutoyo.com.br/paquimetro-digital-aos-cd-6-asx.html

Loading creates a normal project and prompts about unsaved work. It applies
zero contour/hole compensation and disables automatic circle compensation
to the test object only. Print using one filament, unscaled and unrotated;
cool and remove from the bed before measuring. Preserve normal flow/cooling.

The apply action edits filament_shrink in the current edited filament,
across all its existing nozzle variants. It does not save the preset to disk.
It refuses pending results after a target name/shrinkage change, and blocks
unequal axes outside the accuracy bound, oversized prints or apparent
shrinkage above 5%. Save a user filament preset and reprint to verify.

XY skew uses normalized outside X/Y readings and paired D/d readings.
D1/d1 nominal: 100 mm. This model has no D2/d2 measurement pair.
D runs bottom-left to top-right, d top-left to bottom-right with the notch
at upper right.
The calculation follows calculateSkew() in the pinned upstream worksheet.
The correction angle is 90 degrees minus the measured inter-axis angle;
its tangent is the Kalico/Klipper skew factor. Equivalent reference lengths
are exported with locale-independent decimal points, as in the upstream
worksheet. These are not the raw Calistar distances.

Export requires explicit confirmation that XY correction was disabled
during the print (including start macros). Otherwise only residual skew
is shown. The result does not combine existing correction iteratively.
No commands are sent to the printer. Firmware profile save/load and a
corrected verification print remain manual owner actions.
Reference: https://docs.kalico.gg/Skew_Correction.html

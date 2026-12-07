# Sparse infill strategy in 3le's OrcaSlicer

The Advanced Strength > Infill selector applies to Grid, Triangles, Tri-hexagon,
Cubic, Quarter Cubic, Adaptive Cubic and Support Cubic. It only affects sparse
internal infill. Other patterns and solid/bridge/surface fill ignore the value.

- **Default** preserves this fork's original behavior, including its older
  multiline outline construction and pattern-specific smoothing eligibility.
  It does not mean the newer upstream Default mapping. A missing key uses Default.
- **Crossing** builds straight parallel copies of each line, independently clipped
  to the fill boundary. At intersections, the walls overlap. Above three lines,
  validation warns about the large overlap and possible nozzle scraping.
- **Non-crossing** builds paths that turn at intersections. It works with one or
  multiple lines. Grid, Triangles, Tri-hexagon, Cubic and Quarter Cubic support
  corner smoothing in this mode. Adaptive/Support Cubic do not expose smoothing.

The implementation adapts upstream #17645, the non-crossing Cubic/Adaptive
engine from #15887, Quarter Cubic from #17343, straight crossing copies from
#17547, and clipped-outline recovery described by #17341. It deliberately does
not apply their broader changes to existing Default paths or unrelated patterns.

Default remains a distinct fill-group key. Resolving it unconditionally to
Crossing/Non-crossing would change geometry for legacy projects. The explicit
strategy is propagated through both extrusion generation and sparse anchoring
geometry; a change invalidates infill preparation as well, because internal bridge
placement consumes the anchoring geometry. Per-object/part overrides use
the existing region configuration and project/preset serialization mechanisms.

Clipped multiline recovery uses this fork's existing region-aware Coincident
joining mode. It must never remove the region requirement or create a connector
through a hole. The existing TPMS/Gyroid continuity implementation is untouched.

Changing strategy can change printing time and material use. The existing print
calculator receives those new estimates after slicing. Neither choice guarantees
higher strength or faster printing for every model and material.

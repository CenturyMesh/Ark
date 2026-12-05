# Measured scan references — 089E

**E.02 — Parcial; E.01/D.02/B.01 — Parcial.** A document can embed a measured
triangle scan with its photo colour as a `scan_mesh` feature. Studio opens such
a document directly and offers **Polish model with ARK** or **Open as scanned**.
The scan is reference evidence: it has no B-rep, never selects production
geometry, is excluded from the BOM and cannot enter mesh operations.

## Package contract `ark-scan-mesh` version 1

A producer writes an ordinary `.ark` JSON document of version **61** whose
feature has `type:"scan_mesh"`, no inputs, no `p`, and a `scan` object:

| Field | Meaning |
|---|---|
| `format`, `version` | `"ark-scan-mesh"`, `1` |
| `generator` | optional producer name and version, 1..128 characters |
| `vertices`, `triangles` | counts of the measured mesh: 3..2097152 and 1..4194304 |
| `positions_f32le_base64` | 12 bytes per vertex: little-endian f32 x, y, z in millimetres, document frame, +Z up |
| `indices_u32le_base64` | 12 bytes per triangle: little-endian u32, counter-clockwise seen from outside |
| `color_levels` | optional 0..3, default 0 |
| `colors_rgb8_base64` | optional sRGB bytes, three per vertex of the mesh after `color_levels` subdivisions |
| `payload_sha256` | lowercase SHA-256 of positions ‖ indices ‖ colors decoded bytes |
| `measured` | optional object of producer evidence (fits, envelope, report), at most 1 MiB serialized |

Base64 is strict RFC 4648: padded, no whitespace, canonical trailing bits.
Unknown fields, wrong channel lengths, indices outside the vertex range,
non-finite coordinates or coordinates beyond 1e6 mm, a digest mismatch,
colours for another subdivision level and a version below 61 reject the whole
load with a named reason. Triangles that repeat an index are accepted and
counted in the report (`repeated_index_triangles`), because measured meshes
can contain them; nothing is welded, healed or dropped.

### Colour subdivision

Colours are given for the vertices of the measured mesh after `color_levels`
flat midpoint subdivisions, so a producer ships the measured surface once
instead of the denser display mesh. `scanMeshSubdivide` defines the vertex
order every producer must reproduce: the existing vertices keep their order;
then one vertex per undirected edge, numbered in the order the triangles
reach it (edges a–b, b–c, c–a of each triangle in turn); each triangle
`(a,b,c)` becomes `(a,ab,ca)`, `(ab,b,bc)`, `(ca,bc,c)`, `(ab,bc,ca)`. New
positions are edge midpoints, so subdivision never moves the measured surface.
The display mesh is limited to 2097152 vertices and 4194304 triangles.

## Evaluation and agent reads

The evaluated body is the subdivided display mesh with an sRGB vertex-colour
channel (`Mesh::rgb`). Its report states `geometric_authority:
measured_reference`, `exact_geometry:false`, measured and displayed counts,
`bounds_mm`, closure, `payload_sha256` and `generator`. The evaluation cache
keys the immutable payload by its declared digest and channel sizes; the
evaluation itself recomputes the digest from the decoded bytes.

- `feature.add{type:"scan_mesh",scan}` accepts a package in `doc_apply`; MCP
  requests are bounded to 4 MiB, so large scans arrive as documents through
  `doc_load`.
- `feature.edit` may rename, suppress or restyle a scan; its payload, `p`,
  inputs and native fields reject as immutable reference data.
- `doc_get` summarizes payload channels by byte counts instead of returning
  base64.
- `mesh_inspect{id}` on a scan adds a `scan` object with provenance, the
  package summary and the producer's `measured` evidence
  (`include_measured:false` omits it). With `compare_id` (optional
  `max_samples` 100..200000, default 20000) it measures unsigned
  nearest-triangle distances from stride-sampled measured scan vertices to the
  candidate's display triangles and from candidate vertices to the scan:
  mean, rms, p50, p90, p95, max and fractions within 0.5/1/2/5 mm. Both
  features are compared in their own local frames. This is sampled evidence,
  not a Hausdorff bound, exact equivalence or manufacturing qualification.
  These are arguments of the existing read-only tool: the discovered catalogue
  stays at 125 tools, within the 128-function team provider limit.
- `mesh_raycast` and `snapshot` read the display mesh; the software snapshot
  draws each scan triangle with the mean of its vertex colours.

## Opening in Studio

A document is a **raw scan** when every feature is an active `scan_mesh` and no
sketch, datum, assembly node or mate exists. Opening one through Open ARK, the
`--load` command line or dropping one `.ark`/`.arkjson` on the window shows the
native choice **Open this scan**: *Open as scanned* (the default) or *Polish
model with ARK*. The document is loaded and unchanged in both cases; Cancel
keeps it open as scanned.

*Polish model with ARK* stages a reconstruction brief in the Assistant, as
Arkitfy does for STEP/IGES. An idle, configured connector receives it;
otherwise it stays in the Assistant input with a status naming why. The brief
asks for datums, named parameters, driven sketches and native features beside
the scan, revision-checked previews and atomic writes, `mesh_inspect`
`compare_id` deviation evidence in both directions, explicit hypotheses for unmeasured
regions, no drawings, and never editing or deleting the scan. Choosing it is
the user's authorization; Focused remains the default and no turn or token
budget is added. Tools > CAD exchange > *Polish scan with ARK* stages the same
brief later. A document with authored geometry beside the scan opens directly.

Studio draws the scan's measured sRGB colour through a separate per-vertex
colour buffer (four bytes per vertex) in the solid shader; selection, section
caps and every uncoloured mesh keep their earlier appearance. The colour is
display authority only.

## Verification

See [089E](iterations/089E.md) for the executed tests, measurements and limits.

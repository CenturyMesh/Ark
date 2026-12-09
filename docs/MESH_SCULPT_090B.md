# 090B — Mesh sculpting and deformation

Roadmap **B.03 — Parcial**. Seven operations join `mesh_edit` as values of
`native.op`. They add no tool and no feature type: the catalogue stays at 125
tools. A document that uses one of them is written as format **62**; every
other document keeps the format it had.

All seven share the rules of the existing mesh edits:

- one input, a mesh of at most 262144 triangles (earlier mesh operations keep
  their 12000-triangle input limit; `mesh_body` payloads stay at 4096);
- `native.source_topology` must equal `mesh_inspect.topology_fingerprint` of
  the input, so an edit made against an older mesh is refused;
- a native (B-rep) input needs the explicit `p.sample=1`; the result is a mesh
  and is reported as one, never as exact geometry;
- the input must be finite and manifold, with single vertex fans and no
  self-crossing; the result is checked the same way and a result that crosses
  itself is **refused, not repaired**;
- a closed input stays closed and keeps the sign of its volume, or the edit is
  refused; for operations that keep the topology (sculpt, deform, relax,
  noise) this holds for every closed shell on its own, so one shell of several
  cannot turn inside out unnoticed; `native.require_closed:true` asks for a
  closed result explicitly;
- the same input and recipe give the same result on a given build;
- unknown fields and parameters, and parameters the chosen mode does not use,
  are refused by name; on/off parameters take exactly 0 or 1.

Lengths are millimetres and angles are degrees. Parameters under `p` accept
expressions; fields under `native` are literal.

## `sculpt` — brush strokes

`native.strokes` holds 1 to 64 strokes, applied in order. A stroke is

```json
{"brush":"draw","center":[x,y,z],"radius":r,"strength":s,
 "direction":[x,y,z],"falloff":"smooth","iterations":1}
```

A stroke acts on the vertices inside the sphere of `radius` about `center`,
weighted by the falloff of their distance `t` (0 at the centre, 1 at the rim):
`smooth` (default) `(1-t²)²`, `linear` `1-t`, `sharp` `(1-t)²`, `constant` `1`.
A stroke that touches no vertex is refused and names its index.

| Brush | `strength` | Effect |
| --- | --- | --- |
| `grab` | 0..1 | moves by `direction` (a displacement in mm, required) times strength |
| `draw` | mm, signed | moves along `direction`, or the mean normal under the brush when omitted |
| `inflate` | mm, signed | moves each vertex along its own normal |
| `smooth` | 0..1 | moves towards the mean of the neighbours; `iterations` 1..16 |
| `flatten` | 0..1 | moves towards the plane through the brush's mean point and normal |
| `pinch` | 0..1 | moves towards `center` |
| `crease` | mm, signed | positive cuts a groove, negative raises a ridge, along the brush normal; both draw the sides together |
| `twist` | degrees, signed | turns about `direction` (or the brush normal) through `center` |

`native.symmetry` (`x`, `y` or `z`) with `p.symmetry_origin` mirrors every
stroke across that plane. The stroke and its mirror image are computed from the
same positions and blended by their falloff weights: a vertex reached by one
sphere gets that sphere's full effect, and where the two spheres overlap near
the plane their effects are averaged, not added. The result is symmetric when
the input is. A stroke centred on the plane is its own mirror image, so a
motion across the plane (a grab along the plane's axis) cancels out.

The report gives `affected_vertices_per_stroke`,
`maximum_vertex_displacement_mm` (measured after rounding to single
precision; strokes that move nothing at that precision are refused) and
`topology_preserved:true`. The topology
fingerprint of the result equals that of the input, so several sculpt edits can
follow one another against the same fingerprint.

A sculpt moves existing vertices only. To add detail first, use `subdivide`.

## `subdivide`

`native.scheme`: `midpoint` (default) splits every triangle in four, keeps
every original vertex and puts the new ones at edge midpoints (rounded to
single precision), so the surface stays where it was; `loop` also smooths (Loop's rules, with
boundary curves kept on the boundary). `p.levels` is 1 to 3. The result may not
exceed 262144 triangles or 262144 vertices; the edit is refused beforehand
otherwise. The report states `shape_preserved`.

## `deform`

`native.mode` about `native.axis` (`x`, `y`, `z`), between `p.from` and `p.to`
along that axis (by default the extent of the mesh):

- `twist` — `p.angle` at `to`, none at `from`, linear between;
- `taper` — the section is scaled by `p.factor` at `to` and by 1 at `from`;
- `bend` — the span is carried round an arc of `p.angle` towards
  `native.toward`, an axis perpendicular to `native.axis`; the report gives
  `bend_radius_mm`, and a bend whose radius is smaller than the section is
  refused;
- `stretch` — scales along the axis by `p.factor` about `p.from`, which may
  be anywhere along the axis; `p.preserve_volume=1` thins the section by
  `1/√factor`.

Each mode takes only its own arguments: twist `angle, from, to`; taper
`factor, from, to`; stretch `factor, from, preserve_volume`; bend
`angle, from, to` and `native.toward`.

## `mirror`

`native.plane` (`x`, `y`, `z`) at `p.origin`. The source must lie wholly on one
side (`native.side`: `positive` by default). Vertices within
`p.weld_tolerance` of the plane are shared by both halves, so an open half
whose boundary lies on the plane becomes one connected surface. A triangle
lying in the plane is refused.

## `relax`

`p.iterations` (1..32) of tangential smoothing at `p.strength` (0..1]: each
vertex slides towards the mean of its neighbours in its tangent plane, without
moving along its normal. Boundary vertices do not move, and neither do
vertices where two of their faces meet at more than `p.feature_angle`
(default 30°), so sharp edges and corners keep their place; the report counts
them as `pinned_vertices`. It evens out triangle shapes. On curved regions
the tangent-plane step changes the form slightly.

## `noise`

Displaces along the vertex normals by a deterministic value noise:
`p.amplitude` (largest displacement), `p.scale` (feature size), `p.seed`,
`p.octaves` (1..4). `p.pin_boundary` (default 1) leaves boundary vertices where
they are.

## `solidify`

`p.thickness` (nonzero, signed) offsets a copy of the mesh along the vertex
normals and joins the two. An open sheet becomes a closed solid, with walls
along its boundary; a closed mesh becomes a hollow shell of two components.
The thickness is measured along angle-weighted vertex normals, so it is exact
on flat regions and approximate on curved ones; the report says so
(`thickness_is_along_vertex_normals`). A closed input must be wound outward
(positive volume). A vertex that no triangle uses is copied unchanged.

## Limits

- These are mesh operations. They do not create or edit B-rep geometry, and a
  sculpted mesh is not a manufacturing-qualified solid.
- A brush acts on vertices, so its resolution is the resolution of the mesh.
- `solidify` and `inflate` move along vertex normals and do not resolve
  self-crossings. A `solidify` thickness larger than the local radius of
  curvature is refused rather than trimmed: an offset triangle that turns over,
  an inner shell of a closed input that does not lie inside it, or a result
  that crosses itself.
- Strokes authored by a person in Studio follow the same contract; see
  [Studio sculpt mode](#studio-sculpt-mode).

## Studio sculpt mode

**Model → Edit → Sculpt** sculpts the selected mesh body in the viewport: a
result of `mesh_body`, `mesh_edit` or another mesh operation, as a part
definition (a placed assembly occurrence is refused). A measured `scan_mesh` is
refused; it is reference evidence. An exact B-rep body asks first, and only an
explicit confirmation samples it: the first edit then carries `p.sample=1`.

- **Panel.** The eight brushes of the contract; radius; strength in the
  brush's own unit (mm for draw, inflate and crease, degrees for twist, a share
  0..1 for the others); falloff; mirror symmetry (axis, and the plane origin in
  mesh coordinates, set with *Values*; it starts at the centre of the mesh's
  bounds); *Subdivide*, which adds one `mesh_edit` subdivide (`midpoint`,
  one level) to give the brushes more vertices.
- **Cursor.** The brush sphere is drawn where the pointer ray hits the mesh,
  with the mirrored sphere when symmetry is on; it is hidden when the ray
  misses.
- **Drag.** The press makes the first stroke at the hit point; along the drag
  a stroke follows every third of the radius, each placed on the surface under
  the line of sight. A grab is one stroke centred on the pressed point whose
  `direction` is the pointer's displacement in the view plane through that
  point. Ctrl inverts draw, inflate and crease (an inverted crease raises a
  ridge instead of cutting a groove); Shift smooths while it is held; Esc
  cancels the drag, and Esc between drags leaves the mode. A drag that starts off the mesh orbits the
  view.
- **Preview.** A worker thread applies the drag's strokes with
  `sculptPreviewStrokes` to a private copy of the mesh, and the display shows
  that copy. Only the triangles the brush spheres reach (and their mirror
  images) are passed, which gives the positions a call on the whole mesh gives.
  A stroke the preview refuses (one that touches no vertex, or a value outside
  its range) is left out and its message shown. Nothing is written to the
  document during the drag.
- **Release.** The drag's accepted strokes are published through `doc_apply`
  at the revision observed at the press, as one `mesh_edit` sculpt whose input
  is the sculpted body and whose `source_topology` is that body's fingerprint;
  it is one Undo. More than 64 strokes become chained sculpt edits in the same
  atomic batch, each with the same fingerprint; a drag stops adding strokes at
  256. When the evaluation refuses the edit (a self-crossing, a shell turned
  inside out, a vertex out of range) or the drawing changed, the display is
  restored, nothing is published and the status shows the operation's message.
- **Undo and Redo** move the mode to the displayed body of the same sculpt
  lineage: down through the document's sculpt and subdivide edits of the
  target, or up through the sources this session recorded, each checked by its
  feature identity (a feature id freed by Undo and reused is not the target).
  An exact body is only ever sculpted after its own sampling confirmation.
  Replacing the document (New, Open, restoring an iteration) closes the mode,
  and a drag in progress publishes nothing.

The preview is display only; the published edit is evaluated again from its
input and is the authority. Preview batches are rounded to single precision
between batches, so a published mesh can differ from the last preview by a few
units in the last place (3.8e-6 mm in the self-test).

Measured locally on one Windows workstation (Release build, CTest
`studio-sculpt-mode-ui-090b`, single run, not a benchmark): on a closed mesh of
248832 triangles, a drag of 24 draw strokes of radius 5.54 mm took 1.5 ms of
worker time per preview batch (4.7 ms at most, about 2800 triangles per patch)
and 2.6 ms on the UI thread to upload the preview and refit its picking
hierarchy; one `sculptPreviewStrokes` call on the whole mesh for one of those
strokes took 50 ms. Publishing the 24 strokes, which evaluates them with the
self-crossing check, took 2.1 s.

Limits of the mode: one part definition at a time, outside assemblies; the
brush acts on the vertices the mesh has. A sampled exact body enters as its
display tessellation, and in the self-test the tessellation of an exact box
was refused by the evaluation (non-adjacent triangle contact along its
unwelded edges). *Sample mesh* makes a welded `mesh_weld` copy to sculpt
instead; that route is not part of the self-test.

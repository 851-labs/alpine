# Checking skin weights before preview

Run `atelier inspect parts 0` on a directory of parts. Use
`atelier compose model.json parts rig` when the skeleton lives in a second
directory. Both commands validate before producing output. On failure, read
the JSON `error` field on stderr. Vertex indices start at zero.

A message like `cloth.part.json: explicit weights need version 2 at sleeve vertex 0`
means the file defining `sleeve` needs `"version": 2`. Another part declaring
version 2 cannot upgrade this file. Use `kind: "triangles"` for explicit
weights. Omit `second`, keep `blend` at zero and give every vertex one to four
distinct joints with positive weights totaling one within 0.000001.

For `cloth.part.json: missing joint hand at sleeve vertex 2`, check the
third vertex's `weights` list and include the part defining joint `hand`.
A mount cannot serve as a skin joint. Joint definitions may load after the mesh.

In Blood, `asset_part` checks weight values locally. `assemble` also resolves
weighted joint references after collecting all parts. Call `Asset.validate`
on the complete model before binding, including after in-memory edits.
In-memory validation has no source filenames.

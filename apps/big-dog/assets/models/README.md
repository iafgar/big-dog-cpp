# Model test assets

Low-poly GLB props used by the 3D demo. Both are glTF 2.0 binary with one
vertex-colored triangle mesh, no textures and no external extensions.

- `tree.glb` — static blossom tree (1,074 triangles, `COLOR_0` linear vertex
  colors, no rig/animation). Source: `../stuff/tree/` (README there documents
  the procedural build).
- `elephant.glb` — cartoony elephant (1,514 triangles, `COLOR_0` linear vertex
  colors, 28 nodes, 26-bone skin with inverse bind matrices, and a 1.0 s
  `Walk` animation with 78 linear TRS channels / 25 keys). The loader extracts
  nodes/skin/animation data; the 3D demo evaluates `Walk` and skins the mesh on
  the CPU into a dynamic vertex buffer (toggle "Animar elefante"). Source:
  `../stuff/elephant/`.

These are test fixtures only; they can be replaced or removed without touching
the framework.

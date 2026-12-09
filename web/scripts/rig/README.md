# The 2D rig on How it works

`public/media/rig/*.svg` is a flat drawing of the team's Fusion 360 model
(`public/media/robot.glb.gz`, the same model the 3D hero uses), seen from the
hero's three-quarter angle. It is three layers so the brush carriage can move:

- `rig-base.svg`: panel, frame and rails, reference plate, dock base
- `rig-carriage.svg`: the brush carriage, drawn at its CAD position
- `rig-cover.svg`: only the parts of the dock cover that are in front, so the
  carriage disappears inside the dock when it parks

How it is made:

1. `render.html` loads the model with three.js and draws every part with a flat
   ID colour: red channel = part, blue = material, green = one of four light
   levels. `render.cjs` opens it in headless Chromium (serve this folder plus
   `node_modules/three` on port 3200) and saves one PNG per layer.
2. `trace.py` (`pip install potracer numpy pillow`) traces each colour region
   with potrace and writes the SVG paths, in the site's palette.

The camera and the carriage travel used by `LayerStepper.tsx` (RAIL, GLASS,
TWIN) come from the same projection: camera direction (1, 0.9, 1.6), one model
metre along the rails = (493.7, 132.9) in the drawing.

# Hardware: CAD, electronics and analysis

Everything mechanical and electrical for the Nexify rig, from the team's Fusion 360 work
(`SolarRobotCAD_All`, version 8).

![Labelled component view](renders/SolarRobot_components.png)

## What's here

| Folder | Contents |
|---|---|
| [`cad/`](cad) | `SolarRobot_assembly.f3d` (Fusion 360) and `SolarRobot_assembly.step` (opens in any CAD tool, including FreeCAD and Onshape) |
| [`cad/fusion-script/`](cad/fusion-script) | `SolarRobotCAD_All.py`: one parametric script that builds the whole assembly. See `HOW_TO_RUN.txt` |
| [`electronics/`](electronics) | `SolarRobot_electronics.fsch` (Fusion Electronics schematic), sheet screenshots and the ERC result |
| [`analysis/`](analysis) | Fusion simulation report (open the `.html` in a browser), FEA stress and displacement plots, mass report, interference check, script run log, solver log |
| [`renders/`](renders) | Overall view, labelled component view, exploded carriage |
| [`media/`](media) | Assembly animation, exploded view, bench test video |
| [`bench-photos/`](bench-photos) | 33 photos of the parts and the bench build |

The wiring diagrams and purchase list that the bench rig and firmware follow are in
[`../docs/hardware/`](../docs/hardware).

## The design in numbers (prototype preset)

| | |
|---|---|
| Panel | 1 module, 1000 × 670 mm, tilted 18°, glass lower edge 400 mm above the roof |
| Rails | 2 × 2040 aluminium, 1595 mm long, 8 brackets (4 mm under the dock) |
| Carriage | 780 mm 2040 beam, two end blocks with drive wheels and V guide rollers, 200 mm wide |
| Brush | Ø 70 mm, 71 bristle discs, 2.5 mm bristle compression into the glass |
| Travel | X 85 to 1455 mm, checked every 125 mm: no clashes at any position |
| Carriage mass | 6.07 kg (5.80 kg modelled + 0.27 kg allowance), target ≤ 7.0 kg |
| Water | 0.47 L tank on the carriage, 5 L reservoir under the dock with refill pump, check valve, drip tray and 2 leak probes |
| Reference zone | 250 mm between the panel and the dock: exposed twin cell, protected cell under a servo flip lid (0–110°), dust coupon with optics |
| Sensor head | IP65 box, 200 × 120 × 75 mm, under the dock (tracer capacitors, resistor plate) |
| Control box | 250 × 60 × 180 mm wall unit, cut-out for a 7" display |

Change sizes in Fusion with **Modify → Change Parameters** (for example `panel_L` and `panel_W`)
and run the script again. `PROTOTYPE = False` in the script builds the production preset
(4 × 540 W-class modules, 2278 × 1134 mm).

## CAD design vs the bench rig the firmware runs

The CAD shows where the product is going. The bench rig the firmware is written for is simpler.

| | Bench rig (firmware today) | CAD design |
|---|---|---|
| Carriage power | Wired from the dock (drag chain), 4 BO motors via L9110S (HG7881) | Own 12.8 V 6 Ah LiFePO4, charged through dock contact springs |
| Carriage controller | None: the dock ESP32 drives the motors | Its own ESP32, PCB, 2 motor drivers, status display, LED bar |
| Water | Pump at the dock, hose to the nozzles | Pump and 0.47 L tank on the carriage, refilled at the dock |
| Clean reference cell | Kept clean by the robot's passes | Covered by a servo flip lid between readings |
| Leak protection | None | Drip tray with 2 leak probes that stop the pump |

These need firmware work before the CAD design can be built.

## Analysis notes

- **Interference:** no clashes over the full travel. The only overlaps are the intended
  bristle compression (11.8 cm³ measured vs 11.7 cm³ expected) and push-fits under 0.5 cm³
  (hose ends on barbs, a gasket under its lid). See `analysis/checks_report.txt`.
- **Stress (Study 1, linear static):** a 36 N wind load (50 m/s) on the reference plate gives a
  peak von Mises stress of 2.48 MPa at the cell edge and a maximum displacement of 0.007 mm.
  Against 6061-T6's 275 MPa yield, that's a safety factor of about 111 (target 2), as the
  Stage 2 deck reports. The adhesive bond around the cell carries the most load
  (0.359 MPa contact pressure), so test that on the real unit. The report's guided-results page
  still shows Fusion's generic "below target" warning, probably from the bonded glass cell.
  Check the per-body safety factor before quoting the result.
- **Mass:** bristle density (300 kg/m³) and the 2040 catalogue mass are assumptions. Weigh a
  real brush and beam. See `analysis/mass_report.csv`.
- **Leaks:** the 1 L drip tray can't hold a 5 L spill, so the leak probes must stop the pump
  early. Not modelled yet: a dust cap on the carriage port, a reservoir level sensor and a
  UV-stable tank.

## The website model

The 3D model on the website (`web/public/media/robot.glb.gz`) is built from this same
`SolarRobot_assembly.f3d` by `web/scripts/fusion/f3d_to_glb.py`. If you change the CAD,
re-run that script so the site matches.

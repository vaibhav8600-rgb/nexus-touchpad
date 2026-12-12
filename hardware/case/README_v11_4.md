# NEXUS v11.4 (final, print-direct): T-rails built into the Sofle case

There's no separate dock any more. Your Sofle case (reprinted) has 2 male T-rails on its inner wall and a counterweight pocket in its floor.
The touchpad case (same v10 slim body) drops straight down onto the rails and lifts straight off. It uses no magnets, no screws and no leg on the touchpad.

## Files
| File | What | Print |
|---|---|---|
| `sofle_left_v11_4_rails.stl` | Your left Sofle case with the rails and counterweight pocket added. It's made from the original `sofle - right.stl` you shared, mirrored, with none of the old magnet pockets. | Same as your original keyboard print. Rails are straight vertical walls, so no new supports |
| `sofle_right_v11_4_rails.stl` | The same changes on the right half | Same |
| `nexus_touchpad_case_v11_4.stl / .step` | Touchpad case: original 64.7 mm outline, 4 hidden channels open only underneath, side recess facing the keyboard window | Flat bottom down, no supports |
| `AUDIT_v11_4.md`, `audit_v11_4_raw.txt` | Full audit | |
| `nexus_v11_4_parts.png` | Renders of the exported parts | |

## Print settings (PLA), no test print needed
This version is made to fit first time without a test print:
- **Clearance:** 0.30 mm per side.
- **Rail base relief:** the bottom 0.6 mm of each rail is set back 0.3 mm.
- **Channel lead-in:** the channel openings have a 0.6 mm lead-in.

The last two absorb the squashed first layers (elephant's foot), so the rails and channels don't bind at the bottom.

- **Keyboard cases:** your usual Sofle settings, 4 walls, 215 °C. Calibrate flow/extrusion multiplier as usual and don't over-extrude.
- **Touchpad case:** 0.2 mm layers, 4 walls, 20–30% gyroid infill. The channel ceilings are 11.5 mm bridges.
- **Elephant-foot compensation:** if your slicer has it, set it to 0.1–0.2 mm.
- **Order:** print the keyboard half you'll use first, then the touchpad case, and check the fit before printing the other half.
- **If it's tight:** a few strokes of 240-grit sandpaper or a needle file on the rail *heads* frees it.
- **If it's loose:** add one layer of Kapton or PVC tape on the rail head faces.

## Counterweight (recommended if you tent)
The pocket is in the solid floor on the outer side of each keyboard case. It's about 37 × 75 mm and 4.5 mm deep, open to the inside, with 2 screw-boss islands left standing. It holds about 10 cm³.
1. Fill it flush (nothing above the floor surface) with whatever is handy:
   - steel washers or flat steel offcuts (about 60–75 g),
   - fishing lead sinkers, flattened (about 90–110 g),
   - or coins.
2. Fix them in with hot glue or epoxy so nothing rattles.
3. See the audit for how much this helps when tented.

## Assembly
1. Move your PCB, plate, switches, battery and everything else from the old case to the new case, exactly as before. The screws and tenting-leg pockets are unchanged.
2. Glue in the counterweight.
3. Build the touchpad as in v7.4.1, without magnets. Route the two side wire bundles flat between the small channel pockets and the battery.
4. Lower the touchpad onto the rails. Lift straight up to remove it.

## Root fillets (v11.4)
- **On the rails:** each inside corner where the head meets the stem is rounded with a 0.4 mm fillet.
- **In the touchpad case:** the matching corners where each lip joins the channel are rounded 0.4 mm. The outer corners of the rail heads are rounded 0.3 mm.
- **Fit:** unchanged; all of these sit inside the existing clearance. A 0.4 mm nozzle will round them slightly anyway, which is fine.

## Power switch and reset button
The power-switch opening is 1 mm bigger than in v7.4.1:
- **Lever slot:** 6.6 × 4.0 mm (was 5.6 × 3.0).
- **Switch bay:** 0.5 mm more room on each side and behind the switch.

**Reset (v11.3):** built for your 4-pin 6×6×8 tactile button, which you press with a fingernail.
- The plunger hole is 4.2 mm (0.35 mm around the 3.5 mm plunger), and the plunger tip sits 0.6 mm inside the end face.
- The side guides leave 0.3 mm on each side of the 6 mm body, and a back post takes the press force.

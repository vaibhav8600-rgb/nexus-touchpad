# NEXUS Touchpad v7.2 — taller case for the KP-603048 battery

Battery: KP Original KP-603048 (Amazon), seller-measured 48.4 x 29.8 x 7.4 mm, "2000 mAh" (realistically ~1100-1300 mAh).

Changes from v7.1 (touchpad case only):
- Case height 15.1 -> 17.6 mm (+2.5). Glass, display and bosses move up; everything else stays put.
- Battery bay ribs re-sized for 48.4 x 29.8. Gap above the battery to the display's lowest part: 0.5 mm.
- Screws are now M2.5 x 8 (was x 6). Counterbore 2.3 mm deep so ~3 mm of thread engages the standoff
  and the tip stops ~1 mm short of the display PCB. Do NOT use M2.5 x 10.
- Relief opposite the keyboard's power/reset window extended up to the new height.

Unchanged: magnets (14 + 7 + 7 = 28 x 6x2 mm N52), their positions, the Sofle v7 magnet STLs,
slide switch, reset (6x6x6 or 6x6x8 variant), USB-C opening.

Checks run on the models: no interference between case, display, battery, nice!nano and USB-C (both reset
variants); touchpad vs keyboard is flat face contact only, right and left; 0.8 mm magnet skins identical to v7.1;
corner clearance to the thumb flare still ~0.95 mm. The touchpad top sits 3.7 mm below the keyboard rim.

Before soldering: measure the battery. It must be 7.5 mm or thinner. Hold it with thin tape (<= 0.2 mm), not foam.

microSD (v7.2 update): the display has a TF card slot on its back, at the edge that faces the y-max long wall.
A hidden 1.5 mm recess is cut into the INSIDE of that wall so a latched card (sticking out up to ~2.3 mm)
can't hit the case. No hole outside, magnets untouched. The card stays inside: to change it, remove the
4 screws and lift the display out. Wire the display's SD_CS pin to a spare nice!nano pin now if you want it later.

Final audit vs Waveshare drawing (2 Dec): lens 92.44 x 61.00 R6, PCB 83.45 x 55.17, glass 1.1, glass->PCB back 6.3,
standoffs 4.0 (10.3 total), vertical hole spacing 45.6 all match the STEP. The drawing's horizontal hole
dims (5 / 73.9) differ from the STEP (4.80 / 73.84) by up to 0.26 mm, so the screw holes are now 3.1 mm
clearance: an M2.5 screw clears even with a 0.3 mm offset.

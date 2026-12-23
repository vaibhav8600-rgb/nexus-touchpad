# NEXUS v11.4: final design audit (print-direct, filleted)

**Scope:**
- Both keyboard cases (rails + counterweight pocket), and the touchpad case (bigger power-switch opening, reset mount for your 6×6×8 button, clearances set for printing without a test piece, 0.4 mm root fillets).
- Every check was run on the exported STL files, on both halves. The keyboard is checked against your original `sofle - right.stl` and its mirror; the touchpad internals against the full v7.4.1 assembly.
- Raw output: `audit_v11_4_raw.txt`.

## Verdict
| Area | Result |
|---|---|
| Fit and locking | ✅ Passes on both halves |
| Inside the touchpad | ✅ No new interference; power switch and 6×6×8 reset both have clearance |
| Openings and access | ✅ Keyboard unchanged except the rails and counterweight pocket |
| Printability | ✅ No supports; no new overhangs on the keyboard |
| Strength | ✅ ~56× at normal weight including corner effects, ≥3.8× for a 1 kg hard push, ~1.1× at 50× (calculated) |
| Stability | ✅ Flat; ⚠️ tented needs the counterweight (see 7) |
| Visual | ✅ Reads as one piece; plain touchpad top |
| Open risks | Tight wire routing, gravity-only retention, estimated masses |

## 1. Functional: fit and locking
| Check | Left | Right |
|---|---|---|
| Touchpad × keyboard at rest | 0 mm³ | 0 mm³ |
| Drop-in path, 0.2 to 20 mm above | clear | clear |
| Pull away / push toward keyboard / slide fore-aft | blocked | blocked |
| Twist 0.5° | blocked | blocked |
| Tip outward | blocked after 2.25–2.5° | blocked after 2.25–2.5° |
| Lift straight up | free (intended release) | free |

- **Heights:** the touchpad top is flush with the keyboard rim at 14.7, and its bottom is level with the keyboard bottom.
- **Load path:** flat on the desk, the touchpad rests on the desk. Tented, it drops 0.1 mm onto the rail tops, and the closed 2 mm caps over the channels carry it.
- **Both halves:** one touchpad case fits either half by turning it 180°.

## 2. Functional: inside the touchpad
- **New interference:** none for any part (display, battery, nice!nano, USB-C, switch, reset, plug, screws, all wires). The only tiny contacts left are the same ones v7.4.1 had: the battery and the wires resting on the low locating rib.
- **Power switch (the v11.1 change):**

| Item | v7.4.1 | v11.1 |
|---|---|---|
| Lever slot (width × height) | 5.6 × 3.0 mm | **6.6 × 4.0 mm** |
| Switch bay | body-tight | **+0.5 mm on each side and behind** |
| Body top clearance | – | 0.5 mm |
| Lever ON position, nearest wall | – | 1.1 mm |

  The body still sits against the inside of the end wall, as intended, so the lever reaches out.
- **Reset button (4-pin 6×6×8 tactile, v11.3):**

| Item | Before | v11.3 |
|---|---|---|
| Plunger hole | 3.8 mm | **4.2 mm** (0.35 mm around the 3.5 mm plunger) |
| Body side guides | 0.1 mm per side | **0.3 mm per side** |
| Plunger tip | – | 0.6 mm inside the end face (fingernail press; pressing it in 0.3 mm stays clear) |

  The body rests on the floor and against its back post, which takes the press force. There's no interference with anything else.
- **Side wires:** they pass between the channel pockets and the battery with about 0.5 mm of room.

## 3. Functional: keyboard changes and openings
- **Side window:** identical to your original. The front rail ends at z 1.8, under the window, which starts at 2.1.
- **Touchpad face:** sits 0.25 mm in front of the window, with a 1.2 mm recess facing it on both halves. Lift the touchpad off to plug a cable into the keyboard.
- **Unchanged on the keyboard:** screws, tenting-leg pockets, rubber-foot seats, outline and height.
- **Counterweight pocket:** removes 10.4 cm³ of the solid floor (−9.9 cm³ net after the rails). It keeps a 1.2 mm bottom skin and ≥1.5 mm to the outside, screw bosses and foot seats, and sits only in the flat floor area.
- **Touchpad end walls:** USB unchanged; the switch slot and the reset hole are enlarged as above.

## 4. Performance and feel
| Item | Value |
|---|---|
| Clip on / off | Straight down / straight up, about 1 s, no tools |
| Clearance | 0.30 mm per side; bottom 0.6 mm of each rail set back 0.3 mm; 0.6 mm lead-in on the channels |
| Play before it locks | ≈ 2.5° outward tip; < 0.5° twist (slightly looser than v11.1, by choice, so it can't print too tight) |
| Rails | 2 T-rails, 8.4 mm tall, 54 mm apart. Head 11 × 2 mm, stem 5 mm. Rooted 1 mm into the wall and floor slab. |
| Retention | Gravity only. Stays on tented and when the keyboard is lifted; comes off if turned upside down. |
| Electronics | No change to the battery, display or antenna. No metal near the nice!nano antenna (the counterweight is on the far, outer side). |

## 5. Strength (calculated, not a load test)
Assumes a 150 g touchpad with its weight 29 mm out from the rails. PLA is about 45 MPa along layers.

| Load | Case lip | Rail flange | Rail stem pull | Channel cap | Weakest-link factor |
|---|---|---|---|---|---|
| 1× (0.15 kg) | 0.5 MPa | 0.5 | 0.1 | 0.4 | ~88× |
| 10× (1.5 kg) | 5.1 | 5.1 | 0.9 | 3.5 | ~9× |
| **50× (7.5 kg)** | 25.6 | 25.6 | 4.6 | 17.6 | **~1.8×** |

**Corner effects (v11.4).** The table above is *nominal* stress. Real peaks occur at the inside corners where the rail flanges and case lips start. v11.4 rounds those corners at 0.4 mm. Estimated effect:

| Load | Sharp 90° corner (Kt ≈ 2.5) | v11.4 with 0.4 mm fillet (Kt ≈ 1.6) |
|---|---|---|
| 1× | 1.2 MPa → 36× | 0.8 MPa → **56×** |
| 10× (1.5 kg) | 12.8 MPa → 3.5× | 8.2 MPa → **5.5×** |
| 1 kg hard push, far edge, tented | 18.5 MPa → 2.4× | 11.8 MPa → **3.8×** |
| 500 g palm, far edge, tented | 9.8 MPa → 4.6× | 6.2 MPa → **7.2×** |
| 50× (7.5 kg) | 64 MPa → 0.7× (would crack) | 41 MPa → **1.1×** (holds, just) |

- **Honest correction:** the earlier "~1.8× at 50×" figure ignored corner effects. With the fillets it holds 50× on paper, with little to spare.
- **Everyday use:** taps, swipes, resting fingers or a hard push keep the margin at 3.8× or more.
- **Long term:** the fillets also slow fatigue cracking at those corners over thousands of taps.
- **First to give if badly overloaded:** the case lips and the rail flanges, at the filleted corners.
- **Rail root:** the rails are part of the keyboard wall and solid floor slab, so there's no layer seam at the root.
- **Creep:** stress under 0.5 MPa in normal use, so no long-term creep.
- **Heat:** PLA softens at about 55 °C; keep it out of hot cars and direct sun.

## 6. Printability
- **Supports:** none needed on any part.
- **Keyboard:** down-facing (bridge) area 2160 mm² vs your original 2145 mm². The +15 mm² is the 0.3 mm step at each rail base, which prints fine.
- **Touchpad case:** only short bridges:
  - 11.5 mm channel ceilings
  - 6.6 mm switch-slot top
  - 4.2 mm round reset hole
  - 0.6 mm lead-in lips

  Everything else is the same as v7.4.1.
- **Fillets:** 0.4 mm corner fillets print as slightly rounded corners on a 0.4 mm nozzle. Down-facing area is unchanged by them.
- **Thin walls:** the share under 0.8 mm is the same as v7.4.1 (the existing nice!nano guides and battery ribs). The new features are at least 0.9 mm: pocket back walls 0.9, lips 2.0, caps 2.0.
- **Sizes:** keyboard 153 × 125 × 21 mm (same as your original), touchpad case 65 × 96 × 21 mm.
- **Mass:** the touchpad case is about 33 g solid. The keyboard is about the same as your original, about 12 g less with an empty pocket.

## 7. Stability (keyboard half 330 g; leg feet modelled ~14 mm inboard of the inner edge)
| Setup | Press on the far edge of the screen that tips the half |
|---|---|
| Flat on the desk | can't tip (the touchpad rests on the desk) ✅ |
| Tented 22°, empty pocket | ~105 g ⚠️ |
| Tented 22°, ~60 g steel washers | ~180 g |
| Tented 22°, ~100 g lead | ~240 g ✅ |

## 8. Visual
- **Look:** a 0.25 mm seam with flush rims. The keyboard and touchpad read as one piece, and nothing sticks out past either outline.
- **Touchpad case:**
  - Original 64.7 × 96.2 × 21.3 mm body with a plain top.
  - Each long side has 2 slots (5.5 × 8.5 mm, open at the bottom) and a shallow recess.
  - The switch slot is slightly larger.
- **Keyboard:** 2 small rails low on the inner wall, visible only when the touchpad is off.

## 9. Capability
- One touchpad works on either half; turn it 180°. The display rotation is set in firmware.
- Works flat and tented; the counterweight is recommended when tented.
- Quick-release for charging and flashing: the keyboard window and the touchpad's USB stay reachable.
- The NEXUS dongle and firmware are unaffected; this is purely mechanical.

## 10. Bill of materials
The printed parts. The whole list, electronics and screws included, is in the [README](../../README.md#parts).

| Item | Qty | Notes |
|---|---|---|
| Keyboard case left/right v11.4 | 1 each | reprint |
| Touchpad case v11.4 | 1 | |
| Counterweight | 60–110 g per half | steel washers, flattened lead sinkers or coins + hot glue/epoxy |
| PLA | about 250–300 g total | both keyboard cases + touchpad case |

## 11. Acceptance tests after printing
1. **Drop on / lift off:** smooth, with no scraping at the bottom.
   - Tight: sand or file the rail heads lightly.
   - Loose: one layer of tape on the rail heads.
2. **Pull sideways, push, twist:** no movement beyond slight play.
3. **Power switch:** the lever moves fully ON/OFF without rubbing. The body sits flat against the end wall.
4. **Reset:** the button drops between its guides; a fingernail press clicks it, and it springs back freely.
5. **Tented test:** tap the far edge of the screen firmly. If it rocks, add more counterweight.
6. **Lift by the keyboard:** the touchpad comes with it.
7. **USB/charging:** with the touchpad off, the keyboard window and the touchpad's USB are both reachable.

## 12. Risk register
| Risk | Likelihood | Effect | Mitigation |
|---|---|---|---|
| Printer tolerance, no test print | Low–medium | Stiff or slightly loose fit | 0.30 mm clearance + elephant-foot relief; sand the rail heads if tight, tape if loose |
| Tipping when tented | Medium without weight | Half rocks on a hard far-edge tap | Counterweight pocket; tent less |
| Wire bundle too stiff | Low–medium | Hard to close the case | Use thin silicone wire; route flat by the battery |
| Gravity-only retention | Low | Falls off if inverted | Printed click detent can be added later |
| Heat above 55 °C | Low | PLA warps | Keep out of hot cars; PETG option |
| Estimated masses off | Low | Stability numbers shift a little | Weigh the parts; ask for the numbers to be rerun |

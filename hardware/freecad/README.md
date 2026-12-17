# FreeCAD model

`build_enclosure.py` is the geometry. `lora_node_enclosure.FCStd` is what that script last wrote. The spreadsheet `Params` in the document mirrors the sizes; editing the spreadsheet does not rebuild the solid. Change `P` in the script and run it again.

```bash
freecadcmd hardware/freecad/build_enclosure.py
xvfb-run -a freecad hardware/freecad/render_views.py
```

The script refuses to save if a module, the cell, a contact plate, the SMA barrel, or a screw intersects the shell. Printed objects are `FrontBody`, `BackCover`, and `BatteryDoor`. Objects named `Ref_*` are fit models: the boards, the cell, the two fixed end contact plates, the module SMA, the whip, and the two back screws. STL export skips them and writes `front_body.stl`, `back_cover.stl`, and `battery_door.stl`. STEP export writes both `lora_node_printable.step` and `lora_node_assembly.step`.

`freecadcmd` cannot store viewport colors. `render_views.py` paints every solid, saves that into the FCStd, then writes the PNGs under `hardware/preview/`. Exploded placements happen only after the save and are never written back.

Colors, so the assembly is readable when the file is opened:

| Object | Color | What it is |
| --- | --- | --- |
| FrontBody | dark green | monolithic front shell, OLED bezel, exact ports, 18650 cradle |
| BackCover | yellow-green | removable back cover over electronics bay (2 back screws) |
| BatteryDoor | orange | tool-less sliding dovetail battery hatch |
| Ref_ESP32 | blue | LOLIN32 Lite USB-C |
| Ref_USBC | silver | USB-C receptacle inside bottom stadium shroud |
| Ref_JST | white | battery plug on the ESP32 |
| Ref_E22 | red | radio module (shield toward front, pins toward back) |
| Ref_E22Pins | gold | header tails |
| Ref_ModuleSMA | brass | module barrel through exact Ø6.6 mm top hole |
| Ref_Antenna | black | external whip, not printed |
| Ref_OLED | cyan | display in upper-center bezel directly below antenna |
| Ref_Cell | blue | 18650 (65 mm nominal, bay accepts up to 70 mm) |
| Ref_PlateBot | nickel | fixed flat dimpled positive contact at bottom of cradle |
| Ref_PlateTop | brass | fixed leaf-spring negative contact at top of cradle |
| Ref_Screw_BL, Ref_Screw_TR | silver | the two M3×10 screws on the back face |

## Print

All three parts print without support material:

- `FrontBody`: **front face (+Y) down on the bed**. The OLED window prints crisp on the bed; cavity, bosses, PCB rails, battery cradle, and 45° dovetail rails build upward. The Ø6.6 mm SMA hole and recessed USB-C stadium bridge cleanly without supports.
- `BackCover`: **outer back face (-Y) down on the bed**.
- `BatteryDoor`: **outer face (-Y) down on the bed** (the 1.0 mm 45° dovetail flare builds cleanly upward, and the snap-detent nub builds on top).

Print settings and hardware:

- ASA for sun, PETG otherwise. Not PLA.
- 0.20 mm layers, 4 perimeters, 5 top and bottom layers, 35% gyroid.
- Press two M3×5 mm brass heat-sets into the Ø4.0 mm pilots in `FrontBody` from the back opening.
- Close `BackCover` with two stainless **M3×10** socket heads from the back face.
- Lay 1.8 mm silicone cord in the `BackCover` perimeter groove around the electronics bay.
- Seat the bottom nickel contact plate and top brass leaf-spring plate into the ends of the battery cradle, routing their solder tabs through the divider slots to the ESP32 battery leads.

The first print should verify four fits before gluing or laying the cord: the `BatteryDoor` sliding smoothly on the dovetail rails and clicking into the bottom detent, an 18650 dropping laterally into the cradle between the fixed plates, a standard USB-C cable seating cleanly into the recessed bottom stadium shroud, and the E22 SMA barrel passing cleanly through the Ø6.6 mm top hole.

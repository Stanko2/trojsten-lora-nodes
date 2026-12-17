# Hardware

Outdoor shell for one USB-C LOLIN32 Lite, one EBYTE E22-900T30D, one 0.96" I2C OLED, and one 18650. The antenna screws onto the module's own SMA, which sticks out through the top wall.

| Path | What it is |
| --- | --- |
| `enclosure_plan.md` | Why the shell is shaped this way |
| `pinout_and_fit.md` | Dimensions from the photos, fit, fasteners, wiring limits |
| `freecad/build_enclosure.py` | Rebuilds the FreeCAD document and the mesh exports |
| `freecad/lora_node_enclosure.FCStd` | The model, including the modules as reference solids |
| `exports/` | `front_body.stl`, `back_cover.stl`, `battery_door.stl`, and STEP |
| `preview/` | Renders of the closed and exploded assembly |
| `*.avif` | The module drawings the sizes were taken from |

Rebuild after any geometry change:

```bash
freecadcmd hardware/freecad/build_enclosure.py
xvfb-run -a freecad hardware/freecad/render_views.py
```

The second command stores part colors in the FCStd and refreshes `preview/`. `freecadcmd` has no viewport, so a headless rebuild leaves the file uncolored until that GUI pass runs.

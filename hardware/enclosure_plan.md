# Enclosure plan

Compact outdoor enclosure for the modules in the `hardware/*.avif` drawings. The model is rebuilt by `freecad/build_enclosure.py`. Dimensions below are the ones that script uses.

## Requirements

- Printable in PETG or ASA without support material.
- Modules from the photos live inside: USB-C LOLIN32 Lite, E22-900T30D, 0.96" OLED. One 18650 powers the node.
- Display sits in the **upper center** of the front face, directly below the antenna, with a clean screw-free front face.
- The antenna screws onto the E22's own SMA barrel, passing through an **exact Ø6.6 mm circular hole** in the top wall. No pigtail and no panel bulkhead.
- Only **two M3 screws**, entering from the **back face** (`BackCover`), never visible from the front.
- **Tool-less toy/radio-style sliding battery door** on the back face: slide off without removing screws, drop an 18650 in or out laterally between **two fixed end metal plate spring contacts** without bending contacts out of the way.
- **Exact recessed stadium USB-C port** on the bottom wall: the ESP32 is pushed inside so the connector sits 4.7 mm deep inside a protective stadium shroud while still accepting standard USB-C plugs.
- Silicone cord perimeter seal around the electronics bay.
- Compact footprint: **85.2 × 26.0 × 80.0 mm** (down from 132.2 × 44.4 × 104.0 mm in v1 and 89.8 × 36.8 × 86.2 mm in v2).

## Dimensions taken from the photos

`S445e055ea7ce4425979904eba8a26be3W.avif` — LOLIN32 Lite, Type-C variant:

- Board 49.20 mm by 25.50 mm.
- USB-C and the white JST battery plug are on one short edge; the PCB antenna is on the other.
- Measured from the photo: JST center is ~4.4 mm from the JST-side edge; **USB-C center is ~18.5 mm from the JST-side edge** (7.0 mm from the opposite edge — not centered on the board).

`S5f9a22bdfe0442b0a0560599289d51b6L.avif` — E22-900T30D:

- PCB 24.0 ± 0.1 mm by 43.0 ± 0.1 mm.
- PCB + RF shield height 4.20 ± 0.1 mm. Total thickness from pin tips to shield face 12.8 ± 0.1 mm (pin tails ~8.6 mm behind PCB).
- SMA-K barrel diameter 6.20 mm, protrusion 12.5 mm, external thread 11.0 mm.
- The 19.0 mm callout runs from the far PCB edge to the **center** of the Ø6.20 mm barrel (5.0 mm from the near edge).
- Header is 1×7 at 2.54 mm (M0, M1, RXD, TXD, AUX, VCC, GND). Pads 8–11 are fixing holes.

`S69ad8c78d8a64ceda21655681909014f5.avif` — 0.96" OLED, 4-pin:

- PCB 24.7 ± 0.20 mm by 27 ± 0.2 mm, PCB thickness 1.2 mm.
- Panel 24.74 ± 0.20 mm by 16.90 ± 0.20 mm. Cover glass height 13.86 mm.
- Viewing area 22.74 mm by 11.86 mm. Active area 21.74 mm by 10.86 mm, centered 1.5 mm toward the pin edge from the PCB geometric center.
- Pins, 2.54 mm: GND, VDD, SCK, SDA.

The 18650 is not in the photos. The cradle is 19.6 × 19.6 mm in cross-section and accepts Ø18.6 mm cells from 65 mm unprotected up to 70 mm protected between the two fixed contact plates.

## Layout

Numbers are millimetres. Origin is the back-left-bottom outer corner. `+Y` is toward the front display face (`Y = 26.0`), `-Y` is the back face (`Y = 0.0`), `+Z` is up toward the antenna (`Z = 80.0`).

The shell has three printed parts:

- **`FrontBody` (dark green)**: Monolithic front housing containing the front display bezel, all four outer walls, the internal divider wall, the 18650 battery cradle with 45° dovetail rails, the PCB edge rails, the recessed bottom USB-C shroud, the exact top SMA hole, and the two heat-set screw bosses. Because `FrontBody` owns all exterior walls and both ports, neither port is ever split across a case seam.
- **`BackCover` (yellow-green)**: Covers the electronics bay (`x = 25.0..85.2, Y = 0..3.6`). Held by two M3×10 socket-head screws entering from the back face (`BL` and `TR`), with a continuous inner locating lip, a perimeter silicone cord groove, and gentle PCB hold-down posts that keep the E22 and ESP32 from shifting when an antenna or USB cable is attached.
- **`BatteryDoor` (orange)**: Slides flush into the back of the 18650 bay (`x = 3.2..22.8, Y = 0..3.4`) on full-length 45° dovetail rails built into `FrontBody`. Thumb-grip ridges and a bottom cantilever snap-detent latch hold it shut outdoors. Slide it down and off to expose the full 18650 cradle.

Internal component arrangement:

- **Left column**: Isolated 18650 cradle. Fixed dimpled flat nickel positive plate at the bottom (`z = 3.5`) and fixed folded leaf-spring brass negative plate at the top (`z = 75.8`). Their solder tabs pass through small slots in the divider wall into the electronics bay. To replace a battery, slide `BatteryDoor` off, nudge the cell slightly upward against the top leaf spring, and lift it straight out — zero screws, zero contact bending.
- **Upper middle**: E22-900T30D standing shield-toward-front (`+Y`), pin tails toward back (`-Y`), SMA pointing straight up. Its SMA center lands at `x = 47.4 mm, y = 13.8 mm` (centered in depth on the 26 mm top wall, just 4.8 mm from the X midpoint of the 85.2 mm case), protruding **9.2 mm** past the outer top face through an exact Ø6.6 mm circular hole.
- **Upper center front**: 0.96" OLED snapped into `FrontBody`'s front bezel directly beneath the SMA antenna (`x = 47.4 mm`, window centered at `z = 63.6 mm`, 10.8 mm below the top edge), with 4.2 mm of clear air and wiring space behind it in front of the E22 RF shield.
- **Lower right**: LOLIN32 Lite USB-C pushed inside (`esp_z0 = 5.5 mm`, USB-C mouth at `z = 4.7 mm`), with its JST plug facing the battery divider wall for short power leads, its PCB antenna pointing up into 22.3 mm of open plastic, and its USB-C port enclosed inside a two-step exact stadium shroud (`12.4 × 6.8 mm` outer boot recess stepping to a `9.6 × 3.9 mm` metal-shell collar).

## Print and outdoor choices

- Material: ASA if it will see sun, otherwise PETG. PLA will not hold up outside.
- Support-free printing: `FrontBody` prints front-face (`+Y`) down; `BackCover` and `BatteryDoor` print outer-back-face (`-Y`) down. 0.20 mm layers, 4 perimeters, 5 top/bottom layers, 35% gyroid.
- Inserts & fasteners: two M3×5 mm brass heat-sets (Ø4.0 mm pilots in `FrontBody`), two stainless **M3×10** socket-head screws from the back face.
- Seal: 1.8 mm silicone cord in the `BackCover` perimeter groove (`1.45 × 1.10 mm`) sealing the entire electronics bay independently of the battery compartment.
- Radio safety: Do not transmit until a matched external antenna is screwed onto the module SMA. Stay on the EU 868 MHz plan.

## As built

`freecad/build_enclosure.py` produced valid `FrontBody`, `BackCover`, and `BatteryDoor` solids at **85.2 × 26.0 × 80.0 mm**. The boolean clearance gate reported **0.0 mm³** overlap between all three printed shells and every reference solid (ESP32, USB-C, JST, E22, pin tails, SMA barrel, whip, OLED, 18650 cell, both fixed contact plates, and both back screws).

Colored previews are in `preview/`:
- `closed_front_iso.png` — clean screw-free front face with upper-center OLED directly under the SMA antenna.
- `closed_back_iso.png` — flush back face showing the orange sliding battery door and the two recessed back screws on `BackCover`.
- `closed_top.png` & `closed_bottom.png` — exact circular SMA hole and exact recessed stadium USB-C port.
- `exploded_back.png` & `exploded_iso.png` — full assembly layout with `BatteryDoor` and `BackCover` removed.

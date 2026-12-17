# AGENTS.md — Custom LoRa Mesh Node (Hardware + Firmware + Python API)

## Project Overview

This repository contains the design files, embedded firmware, and host control library for a custom Meshtastic-style wireless mesh node. Each node pairs a **LOLIN32 Lite** (ESP32, USB-C, 49.20 × 25.50 mm on the drawing in `hardware/`) with an **EBYTE E22-900T30D** (SX1262-based, 30 dBm / 1 W output) transceiver module and a **0.96" I2C OLED** display, powered from a single 18650. The project name still says LOLIN D32 in older notes; the mechanical board is the USB-C Lite in the photo.

The repository spans three main areas:
- `hardware/` — FreeCAD parametric models, enclosures, antenna/PCB mounts, and exported STL/STEP files.
- `firmware/` — ESP32 firmware managing mesh routing, E220 UART/AUX/M0/M1 radio control, OLED UI, and Serial/Bluetooth transport.
- `python/` — Python API and CLI/client tooling for communicating with nodes over USB Serial or Bluetooth (BLE / Classic Serial, depending on firmware transport) from a laptop or phone.

---

## Core Principles for Agents

1. **Respect hardware limits and radio safety:**
   - The **E22-900T30D** is a high-power (up to **30 dBm / 1 W**) module. Never suggest or enable configurations that transmit without a properly matched external antenna attached.
   - Never configure the hardware on non-EU frequency.
   - Check voltage levels and pin strapping on the **LOLIN D32** before proposing wiring or GPIO changes. Keep UART, I2C, and E220 mode/AUX control pins documented in a single source of truth.
2. **Keep cross-layer contracts aligned:**
   - Any change to message framing, packet fields, command/telemetry schemas, or BLE/Serial characteristics in `firmware/` must be reflected in `python/` (and vice versa).
   - Any change to PCB dimensions, standoff locations, OLED cutout, USB/battery port clearance, or the SMA opening in `hardware/` must stay consistent with physical assembly notes.
3. **Prefer deterministic, inspectable changes:**
   - Keep FreeCAD designs parametric where possible (spreadsheets/aliases/variables) and note when `.FCStd` geometry changes require re-exporting `.STEP`/`.STL`.
   - Keep firmware state machines (radio mode transitions via `M0`/`M1`, `AUX` busy/ready handling, packet deduplication/hop limits, OLED refresh throttling) clear, non-blocking, and well-tested.

---

## Enclosure

The printable shell lives in `hardware/freecad/`. Read `hardware/enclosure_plan.md` and `hardware/pinout_and_fit.md` before changing it.

- Mechanical sizes come from the drawings in `hardware/*.avif`, not from a generic board listing. The photographed controller is the USB-C LOLIN32 Lite, **49.20 × 25.50 mm** (USB-C center 18.5 mm from the JST-side edge). Do not substitute the 57 × 25.4 mm micro-USB LOLIN D32 outline.
- Rebuild with `freecadcmd hardware/freecad/build_enclosure.py`, then color and render previews with `xvfb-run -a freecad hardware/freecad/render_views.py`. The build script is the source of the geometry. It rewrites `hardware/freecad/lora_node_enclosure.FCStd` and the STEP/STL files (`front_body.stl`, `back_cover.stl`, `battery_door.stl`) in `hardware/exports/`. If the script's fit checks fail, do not export.
- The antenna screws onto the E22 module's own SMA, which passes through an exact Ø6.6 mm circular hole in the top wall and stands 9.2 mm outside the case, directly above the upper-center OLED display. Do not add a pigtail, a bulkhead, or an internal antenna, and do not describe a transmit configuration that leaves this connector empty.
- The USB-C port is recessed 4.7 mm inside an exact stadium shroud on the bottom wall for weather protection while remaining accessible to standard USB-C plugs.
- The 18650 sits in an isolated back-opening cradle closed by a tool-less sliding dovetail `BatteryDoor` (like a toy/radio hatch). Both metal plate spring contacts are fixed at the cradle ends so cells drop in and out laterally without removing screws or bending contacts.
- Case screws are two stainless M3×10 socket heads entering from the **back face** through `BackCover` into M3 heat-set inserts in `FrontBody`, at the bottom-left and top-right of the electronics bay. Keep the front display face screw-free and keep both bosses clear of the boards, the USB shroud, the OLED bezel, and the SMA hole.
- Outdoor prints are ASA or PETG (support-free), with 1.8 mm silicone cord in the `BackCover` electronics perimeter groove. PLA is not an outdoor material for this shell.
- E22 UART is 3.3 V TTL. `M0` and `M1` must not be left floating. The ESP32 GPIO map is not assigned yet; when firmware picks it, record it in `hardware/pinout_and_fit.md` and keep the firmware pins identical.

---

## Suggested Repository Layout

Adapt to actual paths if the repository uses slightly different names:

```text
.
├── AGENTS.md
├── hardware/
│   ├── freecad/          # Source .FCStd files and parametric spreadsheets
│   ├── exports/          # Exported .STEP and .STL files for printing/reference
│   └── pinout_and_fit.md # Physical clearances, connector cutouts, and wiring notes
├── firmware/
│   ├── src/              # ESP32 source files (radio, mesh, display, transports)
│   ├── include/          # Pin definitions, protocol structs/constants, config
│   └── platformio.ini    # Or Arduino/ESP-IDF project files
└── python/
    ├── src/              # Python package (serial & Bluetooth client, mesh API)
    ├── examples/         # Scripts for sending messages, telemetry, config
    └── tests/            # Unit & protocol tests (mocking serial/BLE transports)

# Pinout and fit

Sizes below are from the three drawings in this folder, plus the 18650 envelope the case holds. Enclosure positions are what `freecad/build_enclosure.py` builds. Origin of the model is the back-left-bottom outer corner: `+X` is right, `+Y` is toward the front display face (`Y = 26.0 mm`), `-Y` is the back face (`Y = 0.0 mm`), `+Z` is up toward the antenna (`Z = 80.0 mm`).

## Modules

### LOLIN32 Lite, USB-C (`S445e055ea7ce4425979904eba8a26be3W.avif`)

- Board 49.20 × 25.50 mm.
- USB-C and the white JST battery plug are on one short edge. The PCB antenna is on the other short edge.
- Measured from the photo: JST center is ~4.4 mm from the JST-side edge; **USB-C center is ~18.5 mm from the JST-side edge** (7.0 mm from the USB-side edge).
- This is the board in the photo. It is not the 57 × 25.4 mm micro-USB LOLIN D32.

In the shell the USB edge points down and is recessed inside the case for weather protection. The board occupies `x 55.4–80.9 mm`, `z 5.5–54.7 mm`, and `y 11.4–13.0 mm` with components facing the front (`+Y`). The JST plug sits at `x = 59.8 mm`, right beside the battery divider wall for short power leads. The PCB antenna end has 22.3 mm of clear plastic above it.

The USB-C port is centered at `(x = 73.9 mm, y = 14.7 mm)` with its metal receptacle mouth recessed to `z = 4.7 mm`. An internal shroud forms an exact two-step **stadium (rounded-rectangle)** opening: a `12.4 × 6.8 mm` outer pocket (`z = 0.0..4.55 mm`) for standard USB-C cable boots stepping down to a tight `9.6 × 3.9 mm` collar around the `9.0 × 3.3 mm` metal shell.

### E22-900T30D (`S5f9a22bdfe0442b0a0560599289d51b6L.avif`)

| Callout on the drawing | Value |
| --- | --- |
| PCB | 24.0 ± 0.1 × 43.0 ± 0.1 mm |
| PCB + shield height | 4.20 ± 0.1 mm |
| Total thickness (pin tip to shield) | 12.8 ± 0.1 mm (pin tails ~8.6 mm behind PCB) |
| SMA barrel | Ø6.20 mm, sticks out 12.5 mm, external thread 11.0 mm |
| Barrel position | 19.0 mm from the far PCB edge to the **center** of the barrel (5.0 mm from the near edge) |

The module stands shield-toward-front (`+Y`) and pin-tails-toward-back (`-Y`) at `x 28.4–52.4 mm`, `z 33.7–76.7 mm` (`y 13.0–14.6 mm` PCB, `14.6–17.2 mm` shield, `4.4–13.0 mm` pin tails). That places the SMA barrel center at `(x = 47.4 mm, y = 13.8 mm)` — centered in depth on the 26.0 mm top wall and directly above the OLED display.

There is no coax pigtail and no bulkhead. The module's own SMA barrel exits straight through an **exact Ø6.60 mm circular hole** in the 3.0 mm top wall, leaving **9.2 mm** of barrel (~8.2 mm of thread) exposed outside the case for the external antenna. Two hold-down posts on `BackCover` back up the E22 PCB so tightening the antenna does not move the board.

Header, as numbered on the drawing:

| Pin | Name | Note from the drawing |
| --- | --- | --- |
| 1 | M0 | Input, must not float. Ground it if unused. |
| 2 | M1 | Input, must not float. Ground it if unused. |
| 3 | RXD | TTL input from the MCU TX. |
| 4 | TXD | TTL output to the MCU RX. |
| 5 | AUX | Status output. May float. |
| 6 | VCC | 3.0–5.5 V. Full 30 dBm wants the high end of that range. |
| 7 | GND | |
| 8–11 | Fixing holes | Tied to ground on the module. |

UART is 3.3 V TTL. Do not drive RXD from a 5 V pin. Do not transmit without a matched external antenna on the module SMA. Stay on the EU 868 MHz plan.

### ESP32 wiring and radio defaults

The controller is the LOLIN32 Lite. `firmware/include/pins.h` is the same map: `kPinE22Tx` 17, `kPinE22Rx` 16, `kPinM0` 32, `kPinM1` 33, `kPinAux` 34, `kPinSda` 19, `kPinScl` 23, `kPinBatt` 35.

E22 UART is UART2 on its default pins, 3.3 V TTL:

| E22 pin | ESP32 | Macro |
| --- | --- | --- |
| 3 RXD | GPIO17 UART2 TX | `kPinE22Tx` |
| 4 TXD | GPIO16 UART2 RX | `kPinE22Rx` |
| 1 M0 | GPIO32 output | `kPinM0` |
| 2 M1 | GPIO33 output | `kPinM1` |
| 5 AUX | GPIO34 input-only | `kPinAux` |

Firmware drives M0 and M1. The module's weak pull-ups hold both high (deep sleep) until those outputs are driven. Configuration mode is M1 high and M0 low, and the config UART is 9600 8N1. Transparent mode is both pins low, at the saved data baud. Wait for AUX high before a mode change and before writing a packet. GPIO34 has no internal pull-up; leave it as an input and do not pull AUX down.

E22 VCC comes from the 18650 positive, with a common ground to the ESP32. Put 100 µF and 100 nF at the module. Do not power the radio from the ESP32 3.3 V pin: transmit current is about 650 mA. On one cell the supply stays inside the module's 3.3–5.5 V range, and it is below the voltage the module wants for a full 30 dBm.

OLED is an SSD1306 128×64 at I2C `0x3C`: GND, 3.3 V from the ESP32 3.3 V rail, SDA GPIO19 (`kPinSda`), SCL GPIO23 (`kPinScl`).

Battery sense: the Lite has no onboard divider. 100 kΩ from BAT+ to GPIO35 (`kPinBatt`), and 100 kΩ from GPIO35 to GND. GPIO35 is ADC1, so the reading stays valid while BLE is on. 4.2 V at the cell is 2.1 V at the pin. Use 11 dB ADC attenuation so 2.1 V is inside the range.

Leave these pins unused:

- UART0 GPIO1 and GPIO3 stay on the USB-serial chip.
- GPIO0, GPIO2, GPIO5, GPIO12, and GPIO15 stay free. They are strapping pins.
- GPIO22 stays free. It is the onboard LED.

Radio defaults are stored in NVS and written to the module at boot. First boot uses the values below. Do not transmit until the external antenna is on the module SMA.

| Setting | Default |
| --- | --- |
| Frequency | 868.125 MHz, channel `0x12` |
| Air rate | 9.6 kbps |
| UART | 115200 8N1 in transparent mode |
| Packet length | 240 bytes |
| Packet RSSI byte | on |
| Module repeater | off |
| Module cipher | off |
| LBT | on |
| Power | 21 dBm |

900 MHz frequency is `850.125 + channel` MHz. Channel `0x12` is 868.125 MHz. A later radio-settings command may move the channel only inside 863–870 MHz, which is E22 channels 13–19 (863.125–869.125 MHz). Power steps are only 21, 24, 27, and 30 dBm. The hop limit is a firmware setting, default 3, clamped to 1–7. Channel and air rate have to match on every node that should hear the others. Power and the hop limit may differ per node.

Registers, written in configuration mode with `C0 00 09` and the nine bytes below. Ambient-noise reads need REG1 bit 5 set; the read is `C0 C1 C2 C3 00 01`, and the module answers `C1 00 01` plus one RSSI byte (`dBm = raw − 256`, and a raw byte of 0 means a saturated 0 dBm).

| Address | Name | Default | Meaning |
| --- | --- | --- | --- |
| 00h | ADDH | `0x00` | Address high |
| 01h | ADDL | `0x00` | Address low |
| 02h | NETID | `0x00` | Network id |
| 03h | REG0 | `0xE4` | 115200, 8N1, air 9.6 kbps (bits 2–0 = `100`) |
| 04h | REG1 | `0x23` | 240-byte packet, ambient RSSI on, 21 dBm (bits 1–0 = `11`) |
| 05h | REG2 | `0x12` | Channel |
| 06h | REG3 | `0x90` | Packet RSSI on, transparent, repeater off, LBT on |
| 07h–08h | CRYPT | `0x00 0x00` | Module cipher off |

Air-rate field of REG0, for this 900 MHz module, with the UART field held at 115200 8N1: `010` 2.4 kbps (`0xE2`), `011` 4.8 (`0xE3`), `100` 9.6 (`0xE4`), `101` 19.2 (`0xE5`), `110` 38.4 (`0xE6`), `111` 62.5 (`0xE7`). Power field of REG1, with the 240-byte and ambient-RSSI bits held: `00` 30 dBm, `01` 27, `10` 24, `11` 21.

### 0.96" OLED, 4-pin (`S69ad8c78d8a64ceda21655681909014f5.avif`)

| Callout | Value |
| --- | --- |
| PCB | 24.7 ± 0.20 × 27 ± 0.2 mm, 1.2 mm thick |
| Panel | 24.74 ± 0.20 × 16.90 ± 0.20 mm |
| Cover glass | 13.86 mm on the short side |
| Viewing area | 22.74 × 11.86 mm |
| Active area | 21.74 × 10.86 mm (centered 1.5 mm toward pin edge from PCB center) |

Pins at 2.54 mm: 1 GND, 2 VDD, 3 SCK, 4 SDA. VDD on this module is 3.3–5 V, so the ESP32 3.3 V rail is enough. The panel is an SSD1306 128×64 at I2C `0x3C`, SDA on GPIO19 and SCL on GPIO23.

The display snaps into `FrontBody`'s front bezel in the **upper center**, directly below the antenna: PCB centered at `(x = 47.4 mm, z = 62.1 mm)` (`y = 21.4–24.4 mm`, 4.2 mm clear of the E22 RF shield behind it). The `22.2 × 11.2 mm` bezel window is centered at `(x = 47.4 mm, z = 63.6 mm)` to match the active area offset, behind a 1.6 mm front skin with a top pin-wire exit notch and side snap lips.

### 18650 Battery Cradle & Sliding Door

Not in the photos. The left-column battery cradle (`x 3.2–22.8 mm`, `y 3.6–23.2 mm`, `z 2.8–77.0 mm`, cell center `x = 13.0, y = 13.4`) is completely isolated from the electronics bay by a solid divider wall (except two small wire slots for the contact plate tabs).

The back opening is closed by **`BatteryDoor`** (orange), a tool-less toy/radio-style sliding hatch riding on full-length **45° dovetail rails** built into `FrontBody` (`1.0 mm` flare per side, `0.22 mm` sliding clearance), with thumb-grip grooves and an integral bottom cantilever snap-detent latch. Slide the door down and off to expose the entire cell — no screws are removed.

Contacts are two fixed metal plates mounted permanently at the two ends of the cradle:

- **Bottom positive plate (`Ref_PlateBot`, nickel)**: `13 × 13 × 0.5 mm` flat plate with central dimple at `z = 3.5 mm`, solder tab passing into the electronics bay.
- **Top negative plate (`Ref_PlateTop`, brass)**: `13 × 13 × 0.5 mm` base at `z = 75.8 mm` with a folded leaf-spring tongue pressing down on the cell (`z = 69.7 mm` for a 65 mm unprotected cell, compressing cleanly to `74.6 mm` for a 70 mm protected cell).

Because both plates stay permanently seated at the cradle ends, you replace the cell laterally (nudge slightly against the top leaf spring and lift out) without ever bending contacts or twisting wires. The LOLIN32 Lite's own JST and 500 mA charger are the charge path; do not add a second charger.

The pack voltage is sensed on GPIO35 through 100 kΩ / 100 kΩ to ground, so 4.2 V reads as 2.1 V. The radio's VCC is this same positive terminal, not the ESP32 3.3 V pin.

## Shell

| Item | Value |
| --- | --- |
| Outer size | 85.2 × 26.0 × 80.0 mm |
| Walls | 2.8 mm right/bottom, 3.0 mm top, 3.2 mm left, 3.6 mm back cover |
| Front display face | `y = 26.0 mm` (clean, no screws) |
| Back face | `y = 0.0 mm` (`BatteryDoor` left, `BackCover` right, flush) |
| Screws | 2× stainless **M3×10** socket head, entering from the **back face** |
| Inserts | 2× M3×5 mm brass heat-set in `FrontBody`, Ø4.0 mm pilot |
| Counterbore | Ø6.2 × 2.2 mm on `BackCover` |
| Cord groove | 1.45 mm wide × 1.10 mm deep on `BackCover`, for 1.8 mm silicone cord |
| SMA opening | Exact **Ø6.60 mm** circular hole through 3.0 mm top wall (9.2 mm barrel exposed) |
| USB-C opening | Exact recessed **stadium** shroud: `12.4 × 6.8 mm` boot pocket (`4.55 mm` deep) + `9.6 × 3.9 mm` shell collar |

Screw axes on `BackCover`, at `(x, z)` pointing along `+Y` from the back face into `FrontBody`:

| | x | z |
| --- | --- | --- |
| Bottom-left (`BL`) | 34.6 | 10.3 |
| Top-right (`TR`) | 75.4 | 69.5 |

Both bosses clear the E22, ESP32, OLED bezel, USB-C shroud, and SMA hole with `0.0 mm³` interference across the entire assembly. Part colors saved in the FCStd are documented in `freecad/README.md`.

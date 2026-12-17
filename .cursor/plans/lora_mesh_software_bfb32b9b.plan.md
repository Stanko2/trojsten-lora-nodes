---
name: LoRa mesh software
overview: "Firmware for the LOLIN32 Lite + E22-900T30D node: node ids 1-64, cleartext direct and broadcast plus encrypted groups, managed flooding for broadcasts, and BLE that speaks the MeshCore companion protocol. The Python library comes later."
todos:
  - id: pinout
    content: Write the GPIO, power, and EU-868 radio defaults into hardware/pinout_and_fit.md
    status: pending
  - id: protocol
    content: Define the on-air header, direct and broadcast cleartext, management group, and host commands in protocol.md
    status: pending
  - id: firmware
    content: PlatformIO firmware with E22 link, NVS groups, managed broadcast flood, OLED, USB frames, and MeshCore BLE
    status: pending
isProject: false
---

# LoRa mesh software

The shell and modules already exist. There is no firmware yet, and the ESP32 GPIO map is still unassigned ([hardware/pinout_and_fit.md](hardware/pinout_and_fit.md)). This pass is firmware plus the wire protocol it speaks. The Python library that drives a laptop or phone is a later pass; it will use this same protocol over USB serial or BLE.

At most 64 nodes. Node numbers are 1–64, compiled in with `-D NODE_ID=`, and shown on the OLED so they can be checked against the digits on the case. The mesh floods every packet. It does not route toward a node. Who may open a packet is one of three audiences: a single device, a group, or everyone.

Cleartext needs no group. A direct packet names one device (1–64) and is unencrypted; only that node hands it to its connected device. Device 0 is broadcast, also unencrypted, and every node hands it over. Group traffic stays encrypted. The connected device is told which of the three a message was.

```mermaid
flowchart LR
  link[USB or BLE]
  esp[ESP32]
  mgmt[Hardcoded management key]
  nvs[User groups in NVS]
  oled[OLED]
  radio[E22]
  air[EU 868 flood]
  link --> esp
  mgmt --> esp
  nvs --> esp
  esp --> oled
  esp --> radio --> air
  air --> radio --> esp
```

## Wiring

Record this map in [hardware/pinout_and_fit.md](hardware/pinout_and_fit.md) and use the same macros in firmware. UART0 (GPIO1/3) stays on the USB chip. GPIO0, 2, 5, 12, and 15 stay free because they are strapping pins. GPIO22 stays free because it is the onboard LED.

- E22 RXD ← GPIO17 (UART2 TX). E22 TXD → GPIO16 (UART2 RX). 3.3 V TTL only.
- E22 M0 ← GPIO32, M1 ← GPIO33. Firmware drives both; the module’s weak pull-ups hold it in sleep until then.
- E22 AUX → GPIO34 (input-only). Wait for AUX high before mode changes and before writing a packet.
- E22 VCC from the 18650 positive, common ground with the ESP32. A 100 µF and 100 nF pair at the module. Do not power the radio from the ESP32 3.3 V pin: transmit current is about 650 mA. On one cell the supply is inside the module’s 3.3–5.5 V range and below the voltage it wants for a full 30 dBm.
- OLED SSD1306 128×64 at 0x3C: GND, 3.3 V, SDA GPIO19, SCL GPIO23.
- Battery sense: the Lite has no onboard divider. 100 kΩ from BAT+ to GPIO35, 100 kΩ from GPIO35 to GND (ADC1, fine while BLE is on). 4.2 V becomes 2.1 V at the pin.

Radio defaults, applied at boot from NVS (or these values on first boot). Configuration mode is M1 high, M0 low; then both low for transparent mode.

- 868.125 MHz, channel `0x12`. A later radio-settings command may move the channel only inside 863–870 MHz.
- Air rate 9.6 kbps, UART 115200 8N1, 240-byte packets, RSSI byte on.
- Module repeater off and module cipher off. Hopping and group crypto are in the firmware.
- Power step 21 dBm. The module only offers 21, 24, 27, and 30 dBm. Default stays 21. Do not transmit until the external antenna is on the SMA.

Channel and air rate have to match on every node that should hear each other. Power and the hop limit may differ per node. Saved radio settings survive reboot and power loss. The hop limit is 3 bits, so it is clamped to 1–7. Default is 3.

## On-air header

One UART frame is one flood packet, at most 200 bytes so the module does not split it. The E22 appends one RSSI byte after each packet. There is no path list. Every node relays the same bytes; `to` only selects who may deliver or paint.

Five bytes, then the body:

- `src` uint8, 1–64. The originator. Never 0.
- `to` uint8. `0` is broadcast. `1–64` is that device, in the clear, with no group. Ignored for group and management packets.
- `seq` uint8, incremented by that node. A broadcast retry reuses the same `seq`.
- `hops` uint8, but only 6 bits are used. Bits 0–2 are hops remaining (0–7). Bits 3–5 are `hop_start`, the value at origination. A retry is a copy whose remaining hops equal `hop_start`.
- `flags` uint8. Audience is broadcast, direct, group, or management. A display bit selects the OLED user area instead of data. Management ignores the display bit.

Broadcast and direct are plaintext. No group id, no nonce, no tag. Direct is how a connected device sends to one node without joining a group.

Group data and group display add one byte, `group` (1–254), then a 12-byte nonce, the ciphertext, and a 16-byte AES-GCM tag. The key used is that group’s key from NVS. `to` is not a device in this case.

Management has no group byte. Every node decrypts it with the same compiled-in key. The management group is not a user group and is not device 0.

Loop control on every receive:

- For each `src` in 1–64, a 32-bit window of recent `seq` values. A sequence already seen from that node is not delivered again. Sixty-four nodes is the whole table.
- Drop `src` equal to this node, except that a broadcast originator treats any such copy as an implicit ack (below).
- Meshing off still sends this node’s own packets and still delivers locally, and does not relay.

## Managed flooding

Broadcasts use managed flooding. A node that hears a broadcast with hops remaining schedules a relay. It does not transmit immediately. Direct, group, and management relays use the same wait, channel check, and cancel rules so neighbors do not step on each other. Only a broadcast gets the implicit ack and the retries.

Roles live in NVS. The default is `CLIENT`. The connected device can set `ROUTER`, `REPEATER`, `ROUTER_LATE`, or `CLIENT_MUTE`. `CLIENT_MUTE` delivers and originates, and never relays.

Schedule, when meshing is on, hops remaining is at least 1, and the role relays:

- Signal weight. The E22 reports RSSI, not SNR. The firmware estimates SNR as RSSI minus the sampled noise floor and maps that from −20 dB to +10 dB onto a contention window of 3 to 8. A weaker signal draws the smaller window and the shorter delay, so a farther node talks first and the packet moves outward.
- `ROUTER` and `REPEATER` use the early window: a random count from `0` to `2 × CW` slots. They do not cancel.
- `CLIENT` waits out `2 × CWmax` slots first, then a random count from `0` to `2^CW` slots. If another node relays the same `(src, seq)` during the wait, this node cancels.
- `ROUTER_LATE` waits that client delay plus another `2 × CWmax` slots, and it transmits only when nobody else relayed.
- Slot time follows the air rate, with a floor of 20 ms.

Channel check before the scheduled transmit. The E22 does not expose the SX1262 CAD pin. Firmware turns on the module’s listen-before-talk bit and reads ambient RSSI with `C0 C1 C2 C3`. If that floor is above −100 dBm, the relay waits one more slot, up to four times, then sends. The relay goes out with hops remaining decremented by one. At 0 it is delivered, when this node is in the audience, and not relayed.

Implicit ack, broadcasts only. Hearing any relay of this node’s own `(src, seq)` counts. If the originator hears none before the longest role delay has passed, it sends the same `seq` again with hops restored to `hop_start`, up to three retries. A node that already saw the sequence still forwards that retry, because remaining hops equal `hop_start`, so the retry can cross the mesh.

A node that does not have a user group’s key still relays that packet when the frame CRC is good. A bad GCM tag on a group this node does hold is dropped and not relayed. Management packets fail the same way: a bad tag is not relayed. Broadcast and direct are checked by the frame CRC only.

Who delivers to the connected device, and who paints a display packet:

- Direct: only the node whose id equals `to`. Every other node relays and stays silent toward its own host and its own user area.
- Broadcast: every node.
- Group: only nodes that hold that group’s key.

## Groups, keys, and the management group

The management key is a 16-byte constant in [firmware/include/node_config.h](firmware/include/node_config.h), identical on every node. It is not written to NVS, and it cannot be replaced or deleted. Group keys are 16 bytes so a MeshCore channel secret is the AES-128-GCM key.

User groups are slots 1–7 in NVS: uint8 id plus a 16-byte key. They are loaded on every boot. A power loss does not clear them. Slot 0 is the clear broadcast, not a stored key.

Key bytes on the air exist only inside a management packet. Direct, broadcast, and user-group data or display never append a key. A management put-group command is the one payload that carries an id and a key, and it is AES-GCM under the hardcoded key.

Commands that change groups or radio settings are honored in two places only:

- The USB/BLE link, from the connected device.
- A management packet whose tag verifies.

The same bytes inside a user-group payload, a direct packet, or a broadcast are delivered or shown as ordinary content. They do not change keys, membership, channel, air rate, power, or hop limit.

Management commands are put-group, delete-group, and set-radio. Delete of the management group is rejected. Put-group writes NVS on every node that decrypts it. The sender stores it locally and transmits the management packet on the current channel before it applies a radio change of its own, so the other nodes still hear the command and then switch with it.

A management packet is not printed as a chat message. The key inside it is not forwarded to the connected device.

## What the link receives

`SEND` names the audience, then the plaintext:

- Direct: a node id 1–64. The packet goes out in the clear with `to` set to that id. No group and no encryption.
- Broadcast: `to` is 0, also in the clear.
- Group: a group id. The node encrypts with that key. An unknown group is an error on the link.

Every `RECV` the host sees carries an explicit scope so the three cases are not inferred:

- `direct` — this node is `to`. Includes `to`, which equals this node’s id.
- `group` — includes the group id.
- `broadcast` — `to` is 0.

The rest of the metadata is the same on all three: source node, seq, hops still on the packet, RSSI, the SNR estimate, and whether it was data or display. A node that is not the direct addressee, or that lacks the group key, relays when meshing is on and writes nothing to the link.

## Display

The top of the OLED is firmware-owned and always visible: node number, MESH on/off, battery volts and a bar, USB and BLE marks. USB is “up” when a host frame arrived in the last few seconds. BLE uses the GATT link state. The lines under that are the user area.

The user area updates from any of these, last write wins:

- A `DISPLAY` command on USB or BLE, this node only, with nothing put on the air.
- A direct display packet. Only the named node paints it, including one with nothing connected. Its host, if any, gets `scope = direct`.
- A group display packet. Any node that holds that group key paints the text. A connected member reports it with `scope = group`.
- A broadcast display packet. Every node paints it and a connected node reports it with `scope = broadcast`.

## Host link

USB serial at 115200 uses the frames below. BLE uses the MeshCore companion protocol on the Nordic UART service, so the MeshCore app can connect without a custom client. One companion frame per GATT write or notification. The service is `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`, RX (app to node) is `6E400002-B5A3-F393-E0A9-E50E24DCCA9E`, TX (node to app) is `6E400003-B5A3-F393-E0A9-E50E24DCCA9E`. The advertised name is `MeshCore-` plus the node number.

The app’s connect sequence is implemented: app start, device query, set time, list contacts, get each channel, then sync messages. Contacts are the 64 static node numbers. Their key prefix starts with that number, so a direct text from the app is a clear packet to that node. Channel 0 is the clear broadcast, and the app is shown MeshCore’s well-known public secret. Channels 1–7 are the encrypted groups. An incoming text is queued and returned on sync with the SNR estimate scaled by 4. Battery, radio frequency, transmit power, and custom variables for role, mesh on/off, and hop limit are answered. An unknown command returns an error. No phone app is written in this pass.

USB commands, for a later library and for anything the companion app does not express:

- `SEND` and `DISPLAY`, each with a scope of direct (node id), group (group id), or broadcast. `DISPLAY` can also be local-only. `MESH` on/off. `STATUS` (node id, mesh flag, role, battery millivolts, radio settings, link flags).
- `GROUP_PUT`, `GROUP_DEL`, `GROUP_LIST`. List is local only and is never answered over the air, so a key list does not go on the radio. `GROUP_PUT` and `GROUP_DEL` save to NVS and originate a management packet unless the command says local-only.
- `SET_RADIO`: power step, air rate, EU channel, hop limit 1–7. Saved in NVS. The management packet goes out on the old channel, then this node applies the change through configuration mode and returns to transparent mode.
- `SET_ROLE`.
- `RECV` toward the host: plaintext plus the metadata above.

The main loop does not block on AUX, I2C, or BLE. OLED refresh is throttled.

## Firmware layout

PlatformIO, Arduino-ESP32, board `lolin32_lite`. AES-GCM via mbedtls, which the ESP32 core already has.

- [firmware/include/pins.h](firmware/include/pins.h) and [firmware/include/node_config.h](firmware/include/node_config.h) (`NODE_ID` 1–64, `MGMT_KEY`)
- [protocol.md](protocol.md) for the host frames and the 5-byte on-air header
- `firmware/src/`: radio mode and AUX, NVS groups, flood mesh, OLED, USB parser, NimBLE, `main.cpp`

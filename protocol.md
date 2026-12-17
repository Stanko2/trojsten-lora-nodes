# LoRa mesh protocol

Wire format for the LOLIN32 Lite node. The mesh floods every packet. It does not route toward a node. Node ids are 1–64, compiled in as `NODE_ID` (`firmware/include/node_config.h`). USB uses the frames in this file. BLE uses the MeshCore companion protocol, one companion frame per GATT write or notification.

Multi-byte integers are little-endian. The CRC on USB and on the air is CRC-16 with polynomial `0xA001` and initial value `0xFFFF` (reflected, xorout 0). `crc16Ibm()` in `firmware/include/air_packet.h` is that function. Its check value on the bytes `123456789` is `0x4B37`.

## On-air frame

One UART write to the E22 is one flood packet. The encoded frame, including CRC, is at most 200 bytes (`kAirMax`), so the module's 240-byte packet setting does not split it. The cleartext or ciphertext inside the body is at most 160 bytes (`kPayMax`).

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 1 | Magic `0xA5` |
| 1 | 1 | `src`, 1–64. The originator. Never 0. |
| 2 | 1 | `to`. 0 is broadcast. 1–64 is that device, in the clear. Ignored for group and management. |
| 3 | 1 | `seq`. The originator increments it. A broadcast retry reuses the same `seq`. |
| 4 | 1 | Hops. Bits 0–2 are hops remaining (0–7). Bits 3–5 are `hop_start`, the value at origination. Bits 6–7 are 0. |
| 5 | 1 | Flags. Bits 0–1 are the audience. Bit 2 is display. Bits 3–7 are 0. |
| 6 | n | Body |
| 6+n | 2 | CRC16-IBM over every preceding byte, low byte first |

Audience in flag bits 0–1:

| Value | Name | Body |
| --- | --- | --- |
| 0 | Broadcast | Clear |
| 1 | Direct | Clear |
| 2 | Group | Encrypted, group id 1–7 |
| 3 | Management | Encrypted with `kMgmtKey` |

Bit 2 set asks the node to paint the user area of the OLED. Management ignores the display bit. `packHop()` and `airIsRetry()` live in `air_packet.h`. A retry is a copy with `hop_start > 0` and remaining hops equal to `hop_start`. The originator sets both fields to the hop limit (default 3, range 1–7).

`airEncode()` returns 0 when the input cannot be sent: `src` outside 1–64, hops above 7, broadcast with `to` other than 0, direct with `to` outside 1–64, group id outside 1–7, payload above 160 bytes, or a frame that would pass 200 bytes. `airDecode()` rejects a bad magic, a bad CRC, a length outside 8–200, and a body whose length byte does not fill the frame.

### Bodies

Clear broadcast and clear direct:

```text
len u8
payload[len]
```

Group:

```text
group u8          1–7
nonce[12]
len u8
ciphertext[len]
tag[16]
```

Management has no group byte:

```text
nonce[12]
len u8
ciphertext[len]
tag[16]
```

Group and management use AES-128-GCM. The key is 16 bytes: the NVS key for that group, or `kMgmtKey` for management. The 12-byte nonce is fresh for each packet under that key. The tag is 16 bytes. Associated data is five header bytes in frame order: magic, `src`, `to`, `seq`, flags. The hop byte is left out, so a relay can decrement hops and repair the CRC without breaking the tag.

A node that does not hold a user group's key still relays that packet when the frame CRC is good. A bad GCM tag on a group this node does hold is dropped and not relayed. Management is checked the same way: every node has the key, and a bad tag is not relayed. Broadcast and direct are checked by the frame CRC only.

### RSSI byte

The E22 appends one RSSI byte after the frame. That byte is outside the CRC. Strip it before `airDecode()`.

```text
dBm = raw - 256
```

A raw byte of 0 is the module's saturated reading and means 0 dBm (`rssiDbm()`).

The SNR estimate is that RSSI minus the sampled noise floor, in dB. Flooding then clamps the estimate to −20..+10.

### Who delivers, and who paints

- Direct: the node whose id equals `to`. Every other node relays and stays silent toward its host and its user area.
- Broadcast: every node.
- Group: nodes that hold that group's key.
- Management: a verified packet is acted on. It is not printed as chat, and the key inside it is not forwarded to the connected device.

`src` equal to this node is not delivered again. A broadcast originator still treats any heard copy of its own `(src, seq)` as the implicit ack below.

### Management plaintext

The ciphertext of a management packet is one command. The same bytes inside a user-group payload, a direct packet, or a broadcast are ordinary content.

| Cmd | Value | Tail |
| --- | --- | --- |
| Put group | `0x01` | group id u8 (1–7), key 16 |
| Delete group | `0x02` | group id u8 (1–7) |
| Set radio | `0x03` | power u8, air rate u32 LE, channel u8, hop limit u8 |

Put-group writes NVS on every node that decrypts it. The sender stores it locally and transmits the packet on the current channel. A radio change is transmitted on the old channel first, and this node applies it after that send. Delete of anything other than a user group 1–7 is rejected. The management key cannot be replaced or deleted.

## Seen set

For each `src` in 1–64, `SeenTable` keeps a 32-bit window of recent `seq` values. `observe(src, seq)` returns true when that seq is already in the window. A duplicate is not delivered again. Sixty-four nodes is the whole table.

A relay that already saw the seq still forwards a retry, because remaining hops equal `hop_start`. `observe()` reports the duplicate either way; the caller checks `airIsRetry()`.

## Managed flooding

Broadcasts use managed flooding. A node that hears a packet with hops remaining schedules a relay. It does not key the radio inside the receive handler. Direct, group, and management relays use the same wait, the same channel check, and the same cancel rule. Only a broadcast gets the implicit ack and the retries.

Roles live in NVS. The default is `Client`. The connected device can set `Router`, `Repeater`, `RouterLate`, or `ClientMute`. `ClientMute` delivers and originates, and never relays. Meshing off still sends this node's own packets and still delivers locally, and it does not relay.

`planRelay()` in `firmware/include/flood_logic.h` is the schedule. It returns no relay when meshing is off, when hops remaining is 0, or when the role is `ClientMute`.

Signal weight: SNR estimate mapped from −20 dB to +10 dB onto a contention window of 3 to 8 (`kSnrMin`, `kSnrMax`, `kCwMin`, `kCwMax`).

```text
CW = 3 + (snr - (-20)) * 5 / 30
```

with `snr` clamped to that range and the division done in integers. A weaker signal draws the smaller window and the shorter delay, so a farther node talks first.

`random(0, N)` is an integer in `[0, N)`, computed as `random_unit % N`. One `random_unit` is one draw.

| Role | Delay | Cancel if another relay of the same `(src, seq)` is heard |
| --- | --- | --- |
| `Router`, `Repeater` | `random(0, 2 × CW)` slots | No |
| `Client` | `2 × CWmax` slots, then `random(0, 2^CW)` slots | Yes |
| `RouterLate` | the client delay, plus another `2 × CWmax` slots | Yes. Transmit only when nobody else relayed. |
| `ClientMute` | none | Never relays |

`CWmax` is 8. Slot time is `slotTimeMs(air_bps)`: the time to send 24 bytes at the air rate, rounded up, and at least 20 ms. At 9.6 kbps that is 20 ms.

The relay goes out with hops remaining decremented by one (`airSetHops`). `hop_start` stays. At 0 the packet is delivered when this node is in the audience, and it is not relayed.

### Listen before talk

The E22 has no SX1262 CAD pin. The module LBT bit is on. Before a scheduled transmit the firmware also reads ambient RSSI with `C0 C1 C2 C3 00 01`. The module returns `C1 00 01` and one RSSI byte. If that noise is above −100 dBm, the relay waits one more slot, up to 4 times, then sends. A reading of −100 dBm is quiet enough to send.

### Broadcast implicit ack

Any heard copy of this node's own `(src, seq)` counts, including a copy whose hops were decremented. If none arrives before the longest role delay, the originator sends the same `seq` again with hops restored to `hop_start`, up to 3 retries.

The longest role delay is `broadcastAckWaitMs(slot_ms)`: `RouterLate` at CW 8 and the largest random draw, which is `(2 × 8) + (2^8 − 1) + (2 × 8) = 287` slots. Receivers compute CW from their own SNR, so the originator waits for the longest window rather than for its own SNR.

## USB frames

USB serial is 115200 8N1. One frame:

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 1 | Magic `0xC3` |
| 1 | 1 | Type |
| 2 | 2 | Payload length, u16 LE |
| 4 | len | Payload |
| 4+len | 2 | CRC16-IBM over magic through the payload, low byte first |

Payload length is at most 192. Scope values on `SEND`, `DISPLAY`, and `RECV`:

| Value | Meaning |
| --- | --- |
| 0 | Broadcast |
| 1 | Direct |
| 2 | Group |
| 3 | Local only. Host commands. Never an on-air audience. |

| Type | Value | Direction | Payload |
| --- | --- | --- | --- |
| `SEND` | `0x01` | host → node | scope u8, to u8, group u8, text |
| `DISPLAY` | `0x02` | host → node | scope u8, to u8, group u8, text |
| `MESH` | `0x03` | host → node | on u8 (0 or 1) |
| `STATUS` | `0x04` | both | host sends length 0. Node replies with the block below. |
| `GROUP_PUT` | `0x05` | host → node | group u8, local_only u8, key 16 |
| `GROUP_DEL` | `0x06` | host → node | group u8, local_only u8 |
| `GROUP_LIST` | `0x07` | both | host sends length 0. Node replies with count u8, then `count` pairs of group u8 and key 16. |
| `SET_RADIO` | `0x08` | host → node | power u8, air rate u32 LE, channel u8, hop limit u8 |
| `SET_ROLE` | `0x09` | host → node | role u8 |
| `RECV` | `0x0A` | node → host | scope, to, group, src, seq, hops, rssi, snr, display, text |
| `ERR` | `0x0B` | node → host | code u8, cmd u8 |

`SEND` text is the plaintext, 0–160 bytes. Direct uses `to` 1–64 and group 0, and goes out in the clear. Broadcast uses `to` 0 and group 0, also in the clear. Group uses group 1–7, and an unknown group is `ERR`. `DISPLAY` with scope 3 updates this node's OLED and puts nothing on the air. Scope 0–2 is a display packet on the air.

`STATUS` reply, 16 bytes: node id u8, mesh u8, role u8, battery millivolts u16 LE, channel u8, air rate u32 LE, power dBm u8, hop limit u8, USB-up u8, BLE-up u8, AUX-high u8, module-ok u8. USB-up means a host frame arrived in the last few seconds. BLE-up is the GATT link. AUX-high is the E22 AUX pin at the moment of the reply. Module-ok means the last configuration write was echoed with the registers that were sent.

`GROUP_LIST` is answered on the link only. It is never sent on the air. `local_only` 0 on put or delete also originates the matching management packet. `local_only` 1 writes NVS only.

`SET_RADIO` power is 21, 24, 27, or 30. Air rate is 2400, 4800, 9600, 19200, 38400, or 62500. Channel is 13–19. Hop limit is 1–7. The management packet goes out on the old channel, then this node programs the module. `SET_ROLE` uses `NodeRole`: 0 client, 1 router, 2 repeater, 3 router late, 4 client mute.

`RECV` is plaintext plus metadata, in this order:

| Field | Type |
| --- | --- |
| scope | u8, 0 broadcast, 1 direct, 2 group |
| to | u8 |
| group | u8, 0 when the scope is not group |
| src | u8 |
| seq | u8 |
| hops | u8, the on-air hop byte (bits 0–2 remaining, bits 3–5 `hop_start`) |
| rssi | i16 LE, dBm |
| snr | i8, the SNR estimate in dB |
| display | u8, 0 data, 1 display |
| text | the remaining bytes |

A node that is not the direct addressee, or that lacks the group key, relays when meshing is on and writes nothing to the link.

`ERR` codes: 1 bad frame, 2 bad argument, 3 unknown group, 4 rejected. `cmd` is the type that failed. Valid commands with no data reply (`SEND`, `DISPLAY`, `MESH`, `GROUP_PUT`, `GROUP_DEL`, `SET_RADIO`, `SET_ROLE`) get no success frame.

## BLE

BLE is the MeshCore companion protocol on the Nordic UART service. The bytes are companion frames, not USB frames. One companion frame per GATT write or notification.

| UUID | Role |
| --- | --- |
| `6E400001-B5A3-F393-E0A9-E50E24DCCA9E` | Nordic UART service |
| `6E400002-B5A3-F393-E0A9-E50E24DCCA9E` | RX, app writes, node reads |
| `6E400003-B5A3-F393-E0A9-E50E24DCCA9E` | TX, node notifies the app |

The advertised name is `MeshCore-` plus the node id as two decimal digits, `MeshCore-01` through `MeshCore-64`.

The app connect sequence is app start, device query, set time, list contacts, get each channel, then sync messages. An unknown command returns a companion error. Incoming text is queued and returned on sync. The SNR byte in that path is the estimate scaled by 4, clamped to an int8. Battery, radio frequency, transmit power, and custom variables `role`, `mesh`, and `hop_limit` are answered.

Contacts are the 64 node numbers. Each contact's 32-byte public key starts with that node id and the other 31 bytes are 0. A direct text to that contact is a clear on-air packet with `to` set to the node id.

Channels:

| Index | On air | Secret shown to the app |
| --- | --- | --- |
| 0 | Clear broadcast (`to` 0). The firmware sends and delivers plaintext. | `kPublicSecret`, `8b3387e9c5cdea6ac9e5edbaa115cd72` |
| 1–7 | AES-128-GCM group. The 16-byte secret is the key. | That group's NVS key |

Empty group slots are omitted. Channel 0 is always present. There is no phone app in this firmware; the node speaks the companion protocol so the MeshCore app can connect.

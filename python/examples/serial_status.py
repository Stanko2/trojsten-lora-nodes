#!/usr/bin/env python3
"""Ask the node for STATUS over USB and print the 14-byte reply.

Frame: magic 0xC3, type, length u16 LE, payload, CRC-16/IBM.
STATUS (0x04) with an empty payload is the query. The node answers
with the same type.
"""

import sys
import time

import serial

PORT = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyUSB0"
MAGIC = 0xC3
STATUS = 0x04
ROLES = ("client", "router", "repeater", "router_late", "client_mute")


def crc16_ibm(data: bytes) -> int:
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc & 0xFFFF


def frame(type_: int, payload: bytes = b"") -> bytes:
    head = bytes((MAGIC, type_, len(payload) & 0xFF, len(payload) >> 8)) + payload
    crc = crc16_ibm(head)
    return head + bytes((crc & 0xFF, crc >> 8))


def read_frame(port: serial.Serial, deadline: float) -> tuple[int, bytes] | None:
    buf = bytearray()
    while time.monotonic() < deadline:
        chunk = port.read(64)
        if not chunk:
            continue
        buf.extend(chunk)
        while True:
            try:
                start = buf.index(MAGIC)
            except ValueError:
                buf.clear()
                break
            if start:
                del buf[:start]
            if len(buf) < 4:
                break
            length = buf[2] | (buf[3] << 8)
            total = 4 + length + 2
            if length > 192 or total > 256:
                del buf[0]
                continue
            if len(buf) < total:
                break
            raw = bytes(buf[:total])
            del buf[:total]
            got = raw[-2] | (raw[-1] << 8)
            if crc16_ibm(raw[:-2]) != got:
                print(f"bad crc on type 0x{raw[1]:02x}: {raw.hex()}")
                continue
            return raw[1], raw[4:-2]
    return None


def main() -> None:
    query = frame(STATUS)
    print(f"TX {query.hex()}")
    with serial.Serial(PORT, 115200, timeout=0.2) as port:
        # Opening the port resets the board. Radio setup can take ~2 s.
        time.sleep(3.0)
        port.reset_input_buffer()
        port.write(query)
        port.flush()
        reply = read_frame(port, time.monotonic() + 2.0)
    if reply is None:
        print("no frame")
        sys.exit(1)
    type_, payload = reply
    print(f"RX type 0x{type_:02x} ({len(payload)} bytes) {payload.hex()}")
    if type_ != STATUS or len(payload) < 14:
        sys.exit(1)
    node, mesh, role = payload[0], payload[1], payload[2]
    mv = payload[3] | (payload[4] << 8)
    channel = payload[5]
    air = int.from_bytes(payload[6:10], "little")
    power, hops, usb, ble = payload[10], payload[11], payload[12], payload[13]
    role_name = ROLES[role] if role < len(ROLES) else str(role)
    mhz = 850.125 + channel
    print(
        f"node {node}  mesh {'on' if mesh else 'off'}  role {role_name}  "
        f"battery {mv / 1000:.2f} V"
    )
    print(
        f"channel {channel} ({mhz:.3f} MHz)  air {air} bps  "
        f"power {power} dBm  hops {hops}"
    )
    print(f"usb {'up' if usb else 'down'}  ble {'up' if ble else 'down'}")


if __name__ == "__main__":
    main()

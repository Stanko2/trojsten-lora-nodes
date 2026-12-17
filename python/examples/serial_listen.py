#!/usr/bin/env python3
"""Print whatever the node sends on USB serial after the port opens.

Opening the port resets a LOLIN32 Lite, so the first bytes are the ROM
boot log. The firmware itself does not print; host frames start with 0xC3.
"""

import sys
import time

import serial

PORT = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyUSB0"
SECONDS = float(sys.argv[2]) if len(sys.argv) > 2 else 4.0


def main() -> None:
    with serial.Serial(PORT, 115200, timeout=0.2) as port:
        port.dtr = False
        port.rts = False
        time.sleep(0.05)
        port.dtr = True  # pulse the auto-reset
        time.sleep(0.05)
        port.dtr = False
        end = time.monotonic() + SECONDS
        buf = bytearray()
        while time.monotonic() < end:
            chunk = port.read(256)
            if chunk:
                buf.extend(chunk)
                text = chunk.decode("utf-8", errors="replace")
                sys.stdout.write(text)
                sys.stdout.flush()
        print()
        print(f"--- {len(buf)} bytes ---")
        print(buf.hex())


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Ask one node for STATUS over USB and print the reply.

Opening the port resets the board. The script waits until STATUS answers.

    python3 python/examples/serial_status.py
    python3 python/examples/serial_status.py /dev/ttyUSB1
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from lora_usb import Link, ProtocolError, self_check


def main() -> int:
    self_check()
    port = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyUSB0"
    try:
        with Link(port) as link:
            status = link.wait_ready()
    except (TimeoutError, ProtocolError, OSError, ValueError) as exc:
        print(exc)
        return 1
    print(f"{port}  {status.describe()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

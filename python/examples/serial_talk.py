#!/usr/bin/env python3
"""Send one text from the first node to the second, then a direct reply.

Opening either port resets that board. The script waits until both answer
STATUS, then transmits on the channel and power they already use.

    python3 python/examples/serial_talk.py
    python3 python/examples/serial_talk.py "hello mesh"
    python3 python/examples/serial_talk.py /dev/ttyUSB0 /dev/ttyUSB1 "hello"
"""

from __future__ import annotations

import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from lora_usb import (
    ERR,
    RECV,
    SCOPE_BROADCAST,
    SCOPE_DIRECT,
    TEXT_MAX,
    Link,
    ProtocolError,
    Recv,
    self_check,
)


def parse_args(argv: list[str]) -> tuple[str, str, bytes]:
    ports = ["/dev/ttyUSB0", "/dev/ttyUSB1"]
    args = argv[1:]
    if args and args[0].startswith("/dev/"):
        ports[0] = args.pop(0)
    if args and args[0].startswith("/dev/"):
        ports[1] = args.pop(0)
    if args:
        text = " ".join(args).encode()
    else:
        text = f"ping {time.strftime('%H:%M:%S')}".encode()
    if len(text) > TEXT_MAX:
        raise SystemExit(f"text is {len(text)} bytes; max is {TEXT_MAX}")
    return ports[0], ports[1], text


def wait_text(receiver: Link, sender: Link, text: bytes, timeout: float) -> Recv:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        for link in (receiver, sender):
            frame = link.read(0.05)
            if frame is None:
                continue
            if frame.type == ERR:
                raise ProtocolError(frame, link.port)
            if frame.type != RECV:
                continue
            rec = Recv.from_payload(frame.payload)
            if rec.text != text:
                print(f"  {link.port} also heard {rec.describe()}")
                continue
            if link is sender:
                raise SystemExit(f"{sender.port} delivered its own transmit")
            return rec
    raise SystemExit(f"no RECV of {text!r} on {receiver.port} within {timeout:.0f}s")


def main() -> int:
    self_check()
    port_a, port_b, text = parse_args(sys.argv)
    reply = b"ack " + text
    if len(reply) > TEXT_MAX:
        reply = reply[:TEXT_MAX]

    print(f"opening {port_a} and {port_b} (each open resets that board)")
    with Link(port_a) as left, Link(port_b) as right:
        a = left.wait_ready()
        b = right.wait_ready()
        print(f"{port_a}  {a.describe()}")
        print(f"{port_b}  {b.describe()}")
        if a.node_id == b.node_id:
            raise SystemExit(f"both nodes are id {a.node_id}; a node drops its own id")
        if a.channel != b.channel or a.air_bps != b.air_bps:
            raise SystemExit("nodes are not on the same channel and air rate; not retuning")
        if not (13 <= a.channel <= 19):
            raise SystemExit(f"channel {a.channel} is outside 13–19; not transmitting")

        print(f"broadcast node {a.node_id} -> all: {text.decode()}")
        left.send_text(SCOPE_BROADCAST, 0, 0, text)
        heard = wait_text(right, left, text, 8.0)
        print(f"  {port_b}  {heard.describe()}")

        print(f"direct node {b.node_id} -> {a.node_id}: {reply.decode()}")
        right.send_text(SCOPE_DIRECT, a.node_id, 0, reply)
        heard = wait_text(left, right, reply, 8.0)
        print(f"  {port_a}  {heard.describe()}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (TimeoutError, ProtocolError, OSError) as exc:
        print(exc)
        raise SystemExit(1) from exc

#!/usr/bin/env python3
"""Console chat on the node at /dev/ttyUSB0.

A typed line is a clear broadcast. Incoming broadcasts are printed as they
arrive. Direct and group packets stay off this screen. Ctrl-D quits.

    python3 python/examples/serial_chat.py
"""

from __future__ import annotations

import sys
import threading
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from lora_usb import (
    CHANNEL_MAX,
    CHANNEL_MIN,
    ERR,
    RECV,
    SCOPE_BROADCAST,
    TEXT_MAX,
    Link,
    Recv,
    describe_err,
    self_check,
)

PORT = "/dev/ttyUSB0"


def listen(link: Link, node_id: int, stop: threading.Event, port_lock: threading.Lock) -> None:
    while not stop.is_set():
        with port_lock:
            frame = link.read(0.02)
        if frame is None:
            continue
        if frame.type == ERR:
            print(f"\n{describe_err(frame.payload)}", flush=True)
            continue
        if frame.type != RECV:
            continue
        try:
            rec = Recv.from_payload(frame.payload)
        except ValueError:
            continue
        if rec.scope != SCOPE_BROADCAST or rec.src == node_id:
            continue
        text = rec.text.decode("utf-8", "replace")
        kind = "display" if rec.display else "broadcast"
        print(f"\n{kind} from node {rec.src}: {text}  ({rec.rssi} dBm)", flush=True)


def main() -> int:
    self_check()
    if len(sys.argv) != 1:
        print(f"usage: serial_chat.py  (talks only to {PORT})", file=sys.stderr)
        return 2

    print(f"opening {PORT} (open resets the board)")
    with Link(PORT) as link:
        status = link.wait_ready()
        print(f"{PORT}  {status.describe()}")
        if not (CHANNEL_MIN <= status.channel <= CHANNEL_MAX):
            print(
                f"channel {status.channel} is outside {CHANNEL_MIN}–{CHANNEL_MAX}; not transmitting",
                file=sys.stderr,
            )
            return 1
        print(f"broadcast from node {status.node_id}. Ctrl-D quits.")

        stop = threading.Event()
        port_lock = threading.Lock()
        reader = threading.Thread(
            target=listen,
            args=(link, status.node_id, stop, port_lock),
            daemon=True,
        )
        reader.start()
        try:
            while True:
                try:
                    line = input("> ")
                except EOFError:
                    print()
                    break
                if not line:
                    continue
                raw = line.encode()
                if len(raw) > TEXT_MAX:
                    print(f"too long ({len(raw)} bytes, max {TEXT_MAX})")
                    continue
                with port_lock:
                    link.send_text(SCOPE_BROADCAST, 0, 0, raw)
                print("sent")
        finally:
            stop.set()
            reader.join(timeout=1.0)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (TimeoutError, OSError) as exc:
        print(exc, file=sys.stderr)
        raise SystemExit(1) from exc

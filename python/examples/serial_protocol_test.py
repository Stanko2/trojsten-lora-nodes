#!/usr/bin/env python3
"""Exercise the USB frame protocol against two nodes and check one air exchange.

The script transmits only when both nodes already share an EU channel (13–19)
and the same air rate. It does not retune, and it does not raise power.
SET_RADIO is sent only with the node's current settings, which the firmware
accepts without transmitting.

Role, mesh, and one free group slot are changed and then put back.
A group id that is already in use on either node is left alone.

    python3 python/examples/serial_protocol_test.py
    python3 python/examples/serial_protocol_test.py /dev/ttyUSB0 /dev/ttyUSB1
"""

from __future__ import annotations

import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from lora_usb import (
    CHANNEL_MAX,
    CHANNEL_MIN,
    DISPLAY,
    ERR,
    ERR_BAD_ARG,
    ERR_BAD_FRAME,
    ERR_REJECTED,
    ERR_UNKNOWN_GROUP,
    GROUP_DEL,
    GROUP_PUT,
    MESH,
    RECV,
    SCOPE_BROADCAST,
    SCOPE_DIRECT,
    SCOPE_GROUP,
    SCOPE_LOCAL,
    SEND,
    SET_RADIO,
    SET_ROLE,
    STATUS,
    Link,
    ProtocolError,
    Recv,
    Status,
    describe_err,
    encode,
    self_check,
)

AIR_TIMEOUT = 8.0
QUIET_TIMEOUT = 0.6
GROUP_KEY = b"lora-usb-test-01"  # 16 bytes


class Report:
    def __init__(self) -> None:
        self.passed = 0
        self.failed = 0

    def ok(self, name: str) -> None:
        self.passed += 1
        print(f"PASS  {name}")

    def fail(self, name: str, detail: str = "") -> None:
        self.failed += 1
        extra = f" — {detail}" if detail else ""
        print(f"FAIL  {name}{extra}")

    def check(self, name: str, ok: bool, detail: str = "") -> bool:
        if ok:
            self.ok(name)
        else:
            self.fail(name, detail)
        return ok


def ports_from_argv(argv: list[str]) -> tuple[str, str]:
    args = [a for a in argv[1:] if a != "--"]
    if len(args) > 2:
        raise SystemExit("usage: serial_protocol_test.py [/dev/ttyUSB0 /dev/ttyUSB1]")
    first = args[0] if args else "/dev/ttyUSB0"
    second = args[1] if len(args) > 1 else "/dev/ttyUSB1"
    return first, second


class Tokens:
    def __init__(self) -> None:
        self.n = 0
        self.stamp = int(time.time())

    def next(self, label: str) -> bytes:
        self.n += 1
        return f"{label}-{self.stamp}-{self.n}".encode()


def expect_err(report: Report, link: Link, name: str, type_: int, payload: bytes, code: int) -> None:
    link.write(type_, payload)
    frame = link.read_type({ERR}, QUIET_TIMEOUT, skip={RECV})
    if frame is None:
        report.fail(name, "no reply")
        return
    if frame.type != ERR or len(frame.payload) < 2:
        report.fail(name, str(frame))
        return
    got_code, got_cmd = frame.payload[0], frame.payload[1]
    report.check(
        name,
        got_code == code and got_cmd == type_,
        f"got {describe_err(frame.payload)}, want code {code} on the command",
    )


def expect_quiet(report: Report, link: Link, name: str, type_: int, payload: bytes) -> bool:
    link.write(type_, payload)
    frame = link.read_type({ERR}, QUIET_TIMEOUT, skip={RECV})
    if frame is None:
        report.ok(name)
        return True
    report.fail(name, str(frame) if frame.type != ERR else describe_err(frame.payload))
    return False


def radio_payload(status: Status) -> bytes:
    return bytes((status.power_dbm,)) + status.air_bps.to_bytes(4, "little") + bytes((status.channel, status.hops))


def wait_text(receiver: Link, sender: Link, text: bytes, timeout: float) -> tuple[Recv | None, str]:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        for link, is_sender in ((receiver, False), (sender, True)):
            frame = link.read(0.05)
            if frame is None:
                continue
            if frame.type == ERR:
                who = "sender" if is_sender else "receiver"
                return None, f"{who} {describe_err(frame.payload)}"
            if frame.type != RECV:
                continue
            try:
                rec = Recv.from_payload(frame.payload)
            except ValueError as exc:
                return None, str(exc)
            if rec.text != text:
                continue
            if is_sender:
                return None, "sender delivered its own packet"
            return rec, ""
    return None, f"no matching RECV in {timeout:.0f}s"


def wait_absent(links: list[Link], text: bytes, timeout: float) -> str:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        for link in links:
            frame = link.read(0.05)
            if frame is None:
                continue
            if frame.type == ERR:
                return f"{link.port} {describe_err(frame.payload)}"
            if frame.type != RECV:
                continue
            rec = Recv.from_payload(frame.payload)
            if rec.text == text:
                return f"{link.port} delivered {rec.describe()}"
    return ""


def wait_group(link: Link, group: int, key: bytes | None, timeout: float) -> str:
    """Poll GROUP_LIST until group is present with key, or absent when key is None."""
    deadline = time.monotonic() + timeout
    last = "no GROUP_LIST"
    while time.monotonic() < deadline:
        try:
            found = dict(link.groups())
        except (TimeoutError, ProtocolError, ValueError) as exc:
            last = str(exc)
            continue
        if key is None:
            if group not in found:
                return ""
            last = f"group {group} still present"
        elif found.get(group) == key:
            return ""
        else:
            last = f"group {group} is {found.get(group, b'').hex() if group in found else 'missing'}"
        time.sleep(0.2)
    return last


def check_recv(report: Report, name: str, rec: Recv | None, detail: str, status: Status, scope: int, to: int, group: int, src: int, display: int) -> None:
    if rec is None:
        report.fail(name, detail)
        return
    hop = status.hops & 7
    problems: list[str] = []
    if rec.scope != scope:
        problems.append(f"scope {rec.scope}")
    if rec.to != to:
        problems.append(f"to {rec.to}")
    if rec.group != group:
        problems.append(f"group {rec.group}")
    if rec.src != src:
        problems.append(f"src {rec.src}")
    if rec.display != display:
        problems.append(f"display {rec.display}")
    if rec.hop_start != hop or rec.hops_left != hop:
        problems.append(f"hops {rec.hops_left}/{rec.hop_start}, want {hop}/{hop}")
    if not -200 <= rec.rssi <= 0:
        problems.append(f"rssi {rec.rssi}")
    if problems:
        report.fail(name, ", ".join(problems) + f" ({rec.describe()})")
        return
    report.ok(f"{name}  {rec.rssi} dBm snr {rec.snr} seq {rec.seq}")


def error_matrix(report: Report, link: Link, free_group: int | None) -> None:
    label = link.port
    bad = bytearray(encode(STATUS))
    bad[-1] ^= 0xFF
    link.ser.write(bytes(bad))
    link.ser.flush()
    frame = link.read_type({ERR}, QUIET_TIMEOUT, skip={RECV})
    if frame is None or frame.type != ERR or frame.payload[:2] != bytes((ERR_BAD_FRAME, STATUS)):
        got = "no reply" if frame is None else str(frame)
        report.fail(f"{label} bad crc", got)
    else:
        report.ok(f"{label} bad crc -> ERR bad frame")

    expect_err(report, link, f"{label} unknown type", 0x7F, b"", ERR_BAD_FRAME)
    expect_err(report, link, f"{label} SEND shorter than 3", SEND, b"\x00\x00", ERR_BAD_ARG)
    expect_err(report, link, f"{label} broadcast with to set", SEND, bytes((0, 1, 0)) + b"x", ERR_BAD_ARG)
    expect_err(report, link, f"{label} broadcast with group set", SEND, bytes((0, 0, 1)) + b"x", ERR_BAD_ARG)
    expect_err(report, link, f"{label} direct to 0", SEND, bytes((1, 0, 0)) + b"x", ERR_BAD_ARG)
    expect_err(report, link, f"{label} direct to 65", SEND, bytes((1, 65, 0)) + b"x", ERR_BAD_ARG)
    expect_err(report, link, f"{label} direct with group set", SEND, bytes((1, 2, 1)) + b"x", ERR_BAD_ARG)
    expect_err(report, link, f"{label} SEND scope local", SEND, bytes((SCOPE_LOCAL, 0, 0)) + b"x", ERR_BAD_ARG)
    expect_err(report, link, f"{label} SEND scope 4", SEND, bytes((4, 0, 0)) + b"x", ERR_BAD_ARG)
    expect_err(report, link, f"{label} SEND 161 bytes", SEND, bytes((0, 0, 0)) + b"y" * 161, ERR_BAD_ARG)
    if free_group is not None:
        expect_err(
            report,
            link,
            f"{label} unknown group {free_group}",
            SEND,
            bytes((2, 0, free_group)) + b"x",
            ERR_UNKNOWN_GROUP,
        )
    expect_err(report, link, f"{label} MESH empty", MESH, b"", ERR_BAD_ARG)
    expect_err(report, link, f"{label} MESH 2", MESH, b"\x02", ERR_BAD_ARG)
    expect_err(report, link, f"{label} SET_ROLE empty", SET_ROLE, b"", ERR_BAD_ARG)
    expect_err(report, link, f"{label} SET_ROLE 5", SET_ROLE, b"\x05", ERR_BAD_ARG)
    expect_err(report, link, f"{label} SET_RADIO short", SET_RADIO, b"\x15", ERR_BAD_ARG)
    expect_err(report, link, f"{label} SET_RADIO power 20", SET_RADIO, radio_bytes(20, 9600, 18, 3), ERR_BAD_ARG)
    expect_err(report, link, f"{label} SET_RADIO channel 12", SET_RADIO, radio_bytes(21, 9600, 12, 3), ERR_BAD_ARG)
    expect_err(report, link, f"{label} SET_RADIO channel 20", SET_RADIO, radio_bytes(21, 9600, 20, 3), ERR_BAD_ARG)
    expect_err(report, link, f"{label} SET_RADIO air 1000", SET_RADIO, radio_bytes(21, 1000, 18, 3), ERR_BAD_ARG)
    expect_err(report, link, f"{label} SET_RADIO hops 0", SET_RADIO, radio_bytes(21, 9600, 18, 0), ERR_BAD_ARG)
    expect_err(report, link, f"{label} SET_RADIO hops 8", SET_RADIO, radio_bytes(21, 9600, 18, 8), ERR_BAD_ARG)
    expect_err(report, link, f"{label} GROUP_PUT short", GROUP_PUT, b"\x01", ERR_BAD_ARG)
    expect_err(report, link, f"{label} GROUP_PUT id 0", GROUP_PUT, bytes((0, 1)) + GROUP_KEY, ERR_BAD_ARG)
    expect_err(report, link, f"{label} GROUP_PUT id 8", GROUP_PUT, bytes((8, 1)) + GROUP_KEY, ERR_BAD_ARG)
    expect_err(report, link, f"{label} GROUP_DEL short", GROUP_DEL, b"\x01", ERR_BAD_ARG)
    expect_err(report, link, f"{label} GROUP_DEL id 0", GROUP_DEL, bytes((0, 1)), ERR_REJECTED)
    expect_err(report, link, f"{label} GROUP_DEL id 8", GROUP_DEL, bytes((8, 1)), ERR_REJECTED)

    # Length above 192 is dropped with no ERR. The next STATUS must still parse.
    link.ser.write(bytes((0xC3, STATUS, 0xC1, 0x00)))
    link.ser.flush()
    stray = link.read_type({ERR}, 0.3, skip={RECV})
    if stray is not None and stray.type == ERR:
        report.fail(f"{label} oversized length", describe_err(stray.payload))
    else:
        try:
            link.status()
            report.ok(f"{label} oversized length is ignored and STATUS still answers")
        except (TimeoutError, ProtocolError, ValueError) as exc:
            report.fail(f"{label} STATUS after oversized length", str(exc))


def radio_bytes(power: int, air_bps: int, channel: int, hops: int) -> bytes:
    return bytes((power,)) + air_bps.to_bytes(4, "little") + bytes((channel, hops))


def local_roundtrip(report: Report, link: Link, original: Status, free_group: int) -> None:
    label = link.port
    if not expect_quiet(report, link, f"{label} SET_RADIO current settings", SET_RADIO, radio_payload(original)):
        pass
    try:
        again = link.status()
    except (TimeoutError, ProtocolError, ValueError) as exc:
        report.fail(f"{label} STATUS after SET_RADIO", str(exc))
        return
    report.check(
        f"{label} radio unchanged",
        again.radio_tuple() == original.radio_tuple(),
        f"now {again.radio_tuple()}, was {original.radio_tuple()}",
    )

    expect_quiet(report, link, f"{label} DISPLAY local", DISPLAY, bytes((SCOPE_LOCAL, 0, 0)) + b"USB OK")

    other_role = 1 if original.role != 1 else 0
    if expect_quiet(report, link, f"{label} SET_ROLE {other_role}", SET_ROLE, bytes((other_role,))):
        try:
            changed = link.status()
            report.check(f"{label} role is {changed.role_name}", changed.role == other_role, changed.describe())
        except (TimeoutError, ProtocolError, ValueError) as exc:
            report.fail(f"{label} STATUS after SET_ROLE", str(exc))
    expect_quiet(report, link, f"{label} SET_ROLE restore", SET_ROLE, bytes((original.role,)))
    try:
        restored = link.status()
        report.check(f"{label} role restored", restored.role == original.role, restored.describe())
    except (TimeoutError, ProtocolError, ValueError) as exc:
        report.fail(f"{label} STATUS after role restore", str(exc))

    if expect_quiet(report, link, f"{label} GROUP_PUT {free_group} local", GROUP_PUT, bytes((free_group, 1)) + GROUP_KEY):
        try:
            found = dict(link.groups())
            report.check(f"{label} GROUP_LIST has {free_group}", found.get(free_group) == GROUP_KEY, str(found))
        except (TimeoutError, ProtocolError, ValueError) as exc:
            report.fail(f"{label} GROUP_LIST", str(exc))
    expect_quiet(report, link, f"{label} GROUP_DEL {free_group} local", GROUP_DEL, bytes((free_group, 1)))
    try:
        found = dict(link.groups())
        report.check(f"{label} group {free_group} removed", free_group not in found, str(sorted(found)))
    except (TimeoutError, ProtocolError, ValueError) as exc:
        report.fail(f"{label} GROUP_LIST after delete", str(exc))


def air_exchange(report: Report, left: Link, right: Link, a: Status, b: Status, free_group: int, tokens: Tokens) -> None:
    text = tokens.next("bc")
    print(f"broadcast node {a.node_id} -> node {b.node_id}")
    left.send_text(SCOPE_BROADCAST, 0, 0, text)
    rec, detail = wait_text(right, left, text, AIR_TIMEOUT)
    check_recv(report, f"broadcast {a.node_id}->{b.node_id}", rec, detail, a, SCOPE_BROADCAST, 0, 0, a.node_id, 0)
    if rec is None:
        print("stopping air tests; that send stayed on the origin queue and nothing arrived")
        return

    text = tokens.next("to")
    print(f"direct node {a.node_id} -> {b.node_id}")
    left.send_text(SCOPE_DIRECT, b.node_id, 0, text)
    rec, detail = wait_text(right, left, text, AIR_TIMEOUT)
    check_recv(report, f"direct {a.node_id}->{b.node_id}", rec, detail, a, SCOPE_DIRECT, b.node_id, 0, a.node_id, 0)

    text = tokens.next("back")
    print(f"direct node {b.node_id} -> {a.node_id}")
    right.send_text(SCOPE_DIRECT, a.node_id, 0, text)
    rec, detail = wait_text(left, right, text, AIR_TIMEOUT)
    check_recv(report, f"direct {b.node_id}->{a.node_id}", rec, detail, b, SCOPE_DIRECT, a.node_id, 0, b.node_id, 0)

    text = tokens.next("other")
    print("direct to node 63 (neither node should deliver it)")
    left.send_text(SCOPE_DIRECT, 63, 0, text)
    detail = wait_absent([left, right], text, 4.0)
    report.check("direct to 63 stays off the host links", detail == "", detail)

    text = tokens.next("oled")
    print(f"display broadcast node {a.node_id}")
    left.display(SCOPE_BROADCAST, 0, 0, text)
    rec, detail = wait_text(right, left, text, AIR_TIMEOUT)
    check_recv(report, f"display broadcast {a.node_id}->{b.node_id}", rec, detail, a, SCOPE_BROADCAST, 0, 0, a.node_id, 1)

    print(f"mesh off on node {a.node_id}; its own broadcast should still arrive")
    left.set_mesh(False)
    quiet = left.read_type({ERR}, QUIET_TIMEOUT, skip={RECV})
    if quiet is not None:
        report.fail("MESH off", describe_err(quiet.payload) if quiet.type == ERR else str(quiet))
    else:
        try:
            now = left.status()
            report.check("mesh reads off", now.mesh is False, now.describe())
        except (TimeoutError, ProtocolError, ValueError) as exc:
            report.fail("STATUS after MESH off", str(exc))
        text = tokens.next("moff")
        left.send_text(SCOPE_BROADCAST, 0, 0, text)
        rec, detail = wait_text(right, left, text, AIR_TIMEOUT)
        check_recv(report, "broadcast with sender mesh off", rec, detail, a, SCOPE_BROADCAST, 0, 0, a.node_id, 0)
    left.set_mesh(a.mesh)
    left.read_type({ERR}, QUIET_TIMEOUT, skip={RECV})

    print(f"group {free_group} over the air from node {a.node_id}")
    left.put_group(free_group, GROUP_KEY, local_only=False)
    err = left.read_type({ERR}, QUIET_TIMEOUT, skip={RECV})
    if err is not None:
        report.fail("GROUP_PUT on air", describe_err(err.payload) if err.type == ERR else str(err))
    else:
        report.ok("GROUP_PUT on air accepted")
        detail = wait_group(right, free_group, GROUP_KEY, AIR_TIMEOUT)
        learned = report.check(f"node {b.node_id} learned group {free_group}", detail == "", detail)
        if learned:
            text = tokens.next("grp")
            left.send_text(SCOPE_GROUP, 0, free_group, text)
            rec, detail = wait_text(right, left, text, AIR_TIMEOUT)
            check_recv(
                report,
                f"group {free_group} {a.node_id}->{b.node_id}",
                rec,
                detail,
                a,
                SCOPE_GROUP,
                0,
                free_group,
                a.node_id,
                0,
            )
        left.del_group(free_group, local_only=False)
        err = left.read_type({ERR}, QUIET_TIMEOUT, skip={RECV})
        if err is not None:
            report.fail("GROUP_DEL on air", describe_err(err.payload) if err.type == ERR else str(err))
        else:
            detail = wait_group(right, free_group, None, AIR_TIMEOUT)
            report.check(f"node {b.node_id} dropped group {free_group}", detail == "", detail)
            try:
                found = dict(left.groups())
                report.check(
                    f"node {a.node_id} dropped group {free_group}",
                    free_group not in found,
                    str(sorted(found)),
                )
            except (TimeoutError, ProtocolError, ValueError) as exc:
                report.fail("GROUP_LIST after air delete", str(exc))
            left.send_text(SCOPE_GROUP, 0, free_group, b"nope")
            frame = left.read_type({ERR}, QUIET_TIMEOUT, skip={RECV})
            if frame is None or frame.type != ERR or frame.payload[:2] != bytes((ERR_UNKNOWN_GROUP, SEND)):
                got = "no reply" if frame is None else str(frame)
                report.fail("group send after delete", got)
            else:
                report.ok("group send after delete -> unknown group")


def restore(left: Link, right: Link, a: Status, b: Status, free_group: int | None) -> None:
    try:
        left.set_mesh(a.mesh)
        left.set_role(a.role)
        right.set_mesh(b.mesh)
        right.set_role(b.role)
        if free_group is not None:
            left.del_group(free_group, local_only=True)
            right.del_group(free_group, local_only=True)
        left.read_type({ERR}, 0.3, skip={RECV})
        right.read_type({ERR}, 0.3, skip={RECV})
    except OSError as exc:
        print(f"restore failed: {exc}")


def finish_state(report: Report, link: Link, original: Status, free_group: int | None) -> None:
    try:
        now = link.status()
    except (TimeoutError, ProtocolError, ValueError) as exc:
        report.fail(f"{link.port} final STATUS", str(exc))
        return
    print(f"{link.port}  {now.describe()}")
    report.check(
        f"{link.port} radio still {original.channel}/{original.air_bps}/{original.power_dbm} dBm",
        now.radio_tuple() == original.radio_tuple(),
        now.describe(),
    )
    report.check(f"{link.port} role and mesh restored", now.role == original.role and now.mesh == original.mesh, now.describe())
    if free_group is None:
        return
    try:
        found = dict(link.groups())
    except (TimeoutError, ProtocolError, ValueError) as exc:
        report.fail(f"{link.port} final GROUP_LIST", str(exc))
        return
    report.check(f"{link.port} group {free_group} not left behind", free_group not in found, str(sorted(found)))


def main() -> int:
    self_check()
    port_a, port_b = ports_from_argv(sys.argv)
    report = Report()
    print(f"opening {port_a} and {port_b} (each open resets that board)")
    print("transmits only on the channel and power already programmed; no retune")

    with Link(port_a) as left, Link(port_b) as right:
        try:
            a = left.wait_ready()
            b = right.wait_ready()
        except (TimeoutError, ProtocolError, OSError, ValueError) as exc:
            print(exc)
            return 1
        print(f"{port_a}  {a.describe()}")
        print(f"{port_b}  {b.describe()}")
        original_a, original_b = a, b

        distinct = a.node_id != b.node_id
        report.check("distinct node ids", distinct, f"both are {a.node_id}")
        same_radio = a.channel == b.channel and a.air_bps == b.air_bps
        report.check(
            "same channel and air rate",
            same_radio,
            f"{a.channel}/{a.air_bps} vs {b.channel}/{b.air_bps}",
        )
        eu = CHANNEL_MIN <= a.channel <= CHANNEL_MAX and CHANNEL_MIN <= b.channel <= CHANNEL_MAX
        report.check("EU channels 13–19", eu, f"{a.channel}, {b.channel}")
        air_ok = distinct and same_radio and eu

        listed = True
        try:
            groups_a = {gid for gid, _ in left.groups()}
            groups_b = {gid for gid, _ in right.groups()}
        except (TimeoutError, ProtocolError, ValueError) as exc:
            report.fail("GROUP_LIST", str(exc))
            listed = False
            groups_a, groups_b = set(), set()
        free = (
            next((gid for gid in range(1, 8) if gid not in groups_a and gid not in groups_b), None)
            if listed
            else None
        )
        if not listed:
            print("skipping group tests; GROUP_LIST failed")
        elif free is None:
            report.fail("free group slot", "groups 1–7 are all in use; not deleting any")
        else:
            report.ok(f"free group slot {free}")

        try:
            for link in (left, right):
                error_matrix(report, link, free)
            if free is not None:
                local_roundtrip(report, left, a, free)
                local_roundtrip(report, right, b, free)

            if air_ok and free is not None:
                try:
                    a = left.status()
                    b = right.status()
                except (TimeoutError, ProtocolError, ValueError) as exc:
                    report.fail("STATUS before air", str(exc))
                    air_ok = False
            if air_ok and free is not None:
                try:
                    air_exchange(report, left, right, a, b, free, Tokens())
                except OSError as exc:
                    report.fail("air exchange", str(exc))
            elif not air_ok:
                print("skipping air exchange")
        finally:
            restore(left, right, original_a, original_b, free)
            finish_state(report, left, original_a, free)
            finish_state(report, right, original_b, free)
            # A send that never keys the radio stays in the origin queue until reset.
            left.reboot()
            right.reboot()

    print(f"{report.passed} passed, {report.failed} failed")
    return 0 if report.failed == 0 else 1


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except OSError as exc:
        print(exc)
        raise SystemExit(1) from exc

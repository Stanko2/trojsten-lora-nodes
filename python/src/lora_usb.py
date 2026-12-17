"""USB host link for a LoRa node.

Frames follow protocol.md: magic 0xC3, type, length u16 LE, payload, CRC-16/IBM.
Serial is 115200 8N1. Opening the port resets a LOLIN32 Lite; call wait_ready()
and let STATUS come back before sending anything else.

This module does not change the radio. Callers that transmit do so on the
channel and power the node already has programmed.
"""

from __future__ import annotations

import time
from dataclasses import dataclass

import serial

MAGIC = 0xC3
BAUD = 115200
MAX_PAYLOAD = 192
TEXT_MAX = 160

SEND = 0x01
DISPLAY = 0x02
MESH = 0x03
STATUS = 0x04
GROUP_PUT = 0x05
GROUP_DEL = 0x06
GROUP_LIST = 0x07
SET_RADIO = 0x08
SET_ROLE = 0x09
RECV = 0x0A
ERR = 0x0B

SCOPE_BROADCAST = 0
SCOPE_DIRECT = 1
SCOPE_GROUP = 2
SCOPE_LOCAL = 3

ERR_BAD_FRAME = 1
ERR_BAD_ARG = 2
ERR_UNKNOWN_GROUP = 3
ERR_REJECTED = 4

TYPE_NAMES = {
    SEND: "SEND",
    DISPLAY: "DISPLAY",
    MESH: "MESH",
    STATUS: "STATUS",
    GROUP_PUT: "GROUP_PUT",
    GROUP_DEL: "GROUP_DEL",
    GROUP_LIST: "GROUP_LIST",
    SET_RADIO: "SET_RADIO",
    SET_ROLE: "SET_ROLE",
    RECV: "RECV",
    ERR: "ERR",
}

SCOPE_NAMES = ("broadcast", "direct", "group", "local")
ROLE_NAMES = ("client", "router", "repeater", "router_late", "client_mute")
ERR_NAMES = {
    ERR_BAD_FRAME: "bad frame",
    ERR_BAD_ARG: "bad argument",
    ERR_UNKNOWN_GROUP: "unknown group",
    ERR_REJECTED: "rejected",
}

CHANNEL_MIN = 13  # 863.125 MHz
CHANNEL_MAX = 19  # 869.125 MHz


def crc16_ibm(data: bytes) -> int:
    """CRC-16, poly 0xA001, init 0xFFFF. crc16_ibm(b'123456789') == 0x4B37."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc & 0xFFFF


def encode(type_: int, payload: bytes = b"") -> bytes:
    if not 0 <= type_ <= 0xFF:
        raise ValueError(f"type {type_}")
    if len(payload) > MAX_PAYLOAD:
        raise ValueError(f"payload is {len(payload)} bytes; max is {MAX_PAYLOAD}")
    head = bytes((MAGIC, type_, len(payload) & 0xFF, (len(payload) >> 8) & 0xFF)) + payload
    crc = crc16_ibm(head)
    return head + bytes((crc & 0xFF, crc >> 8))


def type_name(type_: int) -> str:
    return TYPE_NAMES.get(type_, f"0x{type_:02x}")


def describe_err(payload: bytes) -> str:
    if len(payload) < 2:
        return f"short ERR {payload.hex()}"
    code, cmd = payload[0], payload[1]
    return f"{ERR_NAMES.get(code, 'code ' + str(code))} on {type_name(cmd)}"


@dataclass(frozen=True)
class Frame:
    type: int
    payload: bytes

    def __str__(self) -> str:
        return f"{type_name(self.type)} ({len(self.payload)} bytes) {self.payload.hex()}"


class Parser:
    """Resync on magic. Drop a bad CRC or an oversized length and keep scanning."""

    def __init__(self) -> None:
        self.buf = bytearray()

    def push(self, data: bytes) -> None:
        if data:
            self.buf.extend(data)

    def pop(self) -> Frame | None:
        while True:
            try:
                start = self.buf.index(MAGIC)
            except ValueError:
                self.buf.clear()
                return None
            if start:
                del self.buf[:start]
            if len(self.buf) < 4:
                return None
            length = self.buf[2] | (self.buf[3] << 8)
            if length > MAX_PAYLOAD:
                del self.buf[0]
                continue
            total = 6 + length
            if len(self.buf) < total:
                return None
            raw = bytes(self.buf[:total])
            got = raw[-2] | (raw[-1] << 8)
            if crc16_ibm(raw[:-2]) != got:
                del self.buf[0]
                continue
            del self.buf[:total]
            return Frame(raw[1], raw[4:-2])


@dataclass(frozen=True)
class Status:
    node_id: int
    mesh: bool
    role: int
    battery_mv: int
    channel: int
    air_bps: int
    power_dbm: int
    hops: int
    usb_up: bool
    ble_up: bool
    aux_high: bool = False
    radio_ready: bool = False
    has_radio: bool = False

    @classmethod
    def from_payload(cls, payload: bytes) -> Status:
        if len(payload) < 14:
            raise ValueError(f"STATUS payload is {len(payload)} bytes")
        return cls(
            node_id=payload[0],
            mesh=payload[1] != 0,
            role=payload[2],
            battery_mv=payload[3] | (payload[4] << 8),
            channel=payload[5],
            air_bps=int.from_bytes(payload[6:10], "little"),
            power_dbm=payload[10],
            hops=payload[11],
            usb_up=payload[12] != 0,
            ble_up=payload[13] != 0,
            aux_high=len(payload) >= 16 and payload[14] != 0,
            radio_ready=len(payload) >= 16 and payload[15] != 0,
            has_radio=len(payload) >= 16,
        )

    @property
    def role_name(self) -> str:
        if self.role < len(ROLE_NAMES):
            return ROLE_NAMES[self.role]
        return str(self.role)

    @property
    def freq_mhz(self) -> float:
        return 850.125 + self.channel

    def radio_tuple(self) -> tuple[int, int, int, int]:
        return (self.power_dbm, self.air_bps, self.channel, self.hops)

    def describe(self) -> str:
        mesh = "on" if self.mesh else "off"
        usb = "up" if self.usb_up else "down"
        ble = "up" if self.ble_up else "down"
        radio = ""
        if self.has_radio:
            radio = (
                f"  aux {'high' if self.aux_high else 'low'}"
                f"  module {'ok' if self.radio_ready else 'silent'}"
            )
        return (
            f"node {self.node_id}  mesh {mesh}  role {self.role_name}  "
            f"battery {self.battery_mv / 1000:.2f} V  "
            f"channel {self.channel} ({self.freq_mhz:.3f} MHz)  "
            f"air {self.air_bps} bps  power {self.power_dbm} dBm  hops {self.hops}  "
            f"usb {usb}  ble {ble}{radio}"
        )


@dataclass(frozen=True)
class Recv:
    scope: int
    to: int
    group: int
    src: int
    seq: int
    hop_byte: int
    rssi: int
    snr: int
    display: int
    text: bytes

    @classmethod
    def from_payload(cls, payload: bytes) -> Recv:
        if len(payload) < 10:
            raise ValueError(f"RECV payload is {len(payload)} bytes")
        return cls(
            scope=payload[0],
            to=payload[1],
            group=payload[2],
            src=payload[3],
            seq=payload[4],
            hop_byte=payload[5],
            rssi=int.from_bytes(payload[6:8], "little", signed=True),
            snr=int.from_bytes(payload[8:9], "little", signed=True),
            display=payload[9],
            text=bytes(payload[10:]),
        )

    @property
    def hops_left(self) -> int:
        return self.hop_byte & 7

    @property
    def hop_start(self) -> int:
        return (self.hop_byte >> 3) & 7

    @property
    def scope_name(self) -> str:
        if self.scope < len(SCOPE_NAMES):
            return SCOPE_NAMES[self.scope]
        return str(self.scope)

    def describe(self) -> str:
        shown = self.text.decode("utf-8", "replace")
        return (
            f"{self.scope_name} src {self.src} to {self.to} group {self.group} "
            f"seq {self.seq} hops {self.hops_left}/{self.hop_start} "
            f"rssi {self.rssi} dBm snr {self.snr} display {self.display} {shown!r}"
        )


def parse_group_list(payload: bytes) -> list[tuple[int, bytes]]:
    if not payload:
        raise ValueError("empty GROUP_LIST")
    count = payload[0]
    need = 1 + count * 17
    if len(payload) < need:
        raise ValueError(f"GROUP_LIST needs {need} bytes, got {len(payload)}")
    groups: list[tuple[int, bytes]] = []
    offset = 1
    for _ in range(count):
        group_id = payload[offset]
        key = bytes(payload[offset + 1 : offset + 17])
        offset += 17
        groups.append((group_id, key))
    return groups


class ProtocolError(Exception):
    def __init__(self, frame: Frame, port: str = ""):
        self.frame = frame
        self.port = port
        where = f"{port}: " if port else ""
        if frame.type == ERR:
            detail = describe_err(frame.payload)
        else:
            detail = str(frame)
        super().__init__(f"{where}{detail}")


class Link:
    def __init__(self, port: str):
        self.port = port
        self.ser = serial.Serial(port, BAUD, timeout=0.05, exclusive=True)
        self.parser = Parser()

    def reboot(self) -> None:
        """Pulse the LOLIN auto-reset into the application.

        EN follows RTS and GPIO0 follows DTR, both through inverters.
        RTS high holds the chip in reset while DTR stays low, so GPIO0
        stays high and the chip boots the app rather than the download ROM.
        Opening the port alone does not always pulse EN.
        """
        self.parser = Parser()
        self.ser.reset_input_buffer()
        self.ser.dtr = False
        self.ser.rts = True
        time.sleep(0.1)
        self.ser.rts = False
        time.sleep(0.05)
        self.ser.reset_input_buffer()

    def __enter__(self) -> Link:
        return self

    def __exit__(self, *exc: object) -> None:
        self.close()

    def close(self) -> None:
        self.ser.close()

    def write(self, type_: int, payload: bytes = b"") -> None:
        self.ser.write(encode(type_, payload))
        self.ser.flush()

    def read(self, timeout: float) -> Frame | None:
        deadline = time.monotonic() + max(0.0, timeout)
        while True:
            frame = self.parser.pop()
            if frame is not None:
                return frame
            remaining = deadline - time.monotonic()
            waiting = self.ser.in_waiting
            if remaining <= 0 and not waiting:
                return None
            self.ser.timeout = 0 if remaining <= 0 else min(0.1, remaining)
            chunk = self.ser.read(waiting or 1)
            if chunk:
                self.parser.push(chunk)

    def read_type(self, accepted: set[int], timeout: float, skip: set[int] | None = None) -> Frame | None:
        """Return the next frame whose type is in accepted. Frames in skip are ignored."""
        skipped = set() if skip is None else set(skip)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            frame = self.read(min(0.15, max(0.0, deadline - time.monotonic())))
            if frame is None:
                continue
            if frame.type in skipped and frame.type not in accepted:
                continue
            return frame
        return None

    def status(self, timeout: float = 1.0) -> Status:
        self.write(STATUS)
        frame = self.read_type({STATUS, ERR}, timeout, skip={RECV})
        if frame is None:
            raise TimeoutError(f"{self.port} STATUS timeout")
        if frame.type != STATUS:
            raise ProtocolError(frame, self.port)
        return Status.from_payload(frame.payload)

    def drain(self, quiet: float = 0.2, limit: float = 1.0) -> None:
        """Read until the port stays quiet. A late reply extends the window."""
        start = time.monotonic()
        deadline = start + quiet
        while time.monotonic() < deadline and time.monotonic() < start + limit:
            if self.read(min(0.05, max(0.0, deadline - time.monotonic()))) is not None:
                deadline = min(start + limit, time.monotonic() + quiet)

    def wait_ready(self, timeout: float = 8.0, *, reboot: bool = True) -> Status:
        """Retry STATUS until the board has finished resetting and radio setup."""
        if reboot:
            self.reboot()
        deadline = time.monotonic() + timeout
        last: Exception | None = None
        while time.monotonic() < deadline:
            try:
                found = self.status(timeout=0.4)
            except (TimeoutError, ProtocolError, ValueError, serial.SerialException) as exc:
                last = exc
                continue
            # A STATUS sent while the ROM was still printing can be answered
            # after the retry, so two replies sit in the buffer.
            self.drain()
            return found
        raise TimeoutError(f"{self.port} did not answer STATUS ({last})")

    def groups(self, timeout: float = 1.0) -> list[tuple[int, bytes]]:
        self.write(GROUP_LIST)
        frame = self.read_type({GROUP_LIST, ERR}, timeout, skip={RECV, STATUS})
        if frame is None:
            raise TimeoutError(f"{self.port} GROUP_LIST timeout")
        if frame.type != GROUP_LIST:
            raise ProtocolError(frame, self.port)
        return parse_group_list(frame.payload)

    def send_text(self, scope: int, to: int, group: int, text: bytes) -> None:
        if len(text) > TEXT_MAX:
            raise ValueError(f"text is {len(text)} bytes; max is {TEXT_MAX}")
        self.write(SEND, bytes((scope, to, group)) + text)

    def display(self, scope: int, to: int, group: int, text: bytes) -> None:
        if len(text) > TEXT_MAX:
            raise ValueError(f"text is {len(text)} bytes; max is {TEXT_MAX}")
        self.write(DISPLAY, bytes((scope, to, group)) + text)

    def set_mesh(self, on: bool) -> None:
        self.write(MESH, bytes((1 if on else 0,)))

    def put_group(self, group: int, key: bytes, local_only: bool) -> None:
        if len(key) != 16:
            raise ValueError("group key must be 16 bytes")
        self.write(GROUP_PUT, bytes((group, 1 if local_only else 0)) + key)

    def del_group(self, group: int, local_only: bool) -> None:
        self.write(GROUP_DEL, bytes((group, 1 if local_only else 0)))

    def set_role(self, role: int) -> None:
        self.write(SET_ROLE, bytes((role,)))

    def set_radio(self, power: int, air_bps: int, channel: int, hops: int) -> None:
        payload = bytes((power,)) + int(air_bps).to_bytes(4, "little") + bytes((channel, hops))
        self.write(SET_RADIO, payload)


def self_check() -> None:
    """Fail fast if the codec drifts from the firmware CRC or the STATUS frame."""
    if crc16_ibm(b"123456789") != 0x4B37:
        raise SystemExit("crc16 self-check failed")
    if encode(STATUS).hex() != "c30400007da1":
        raise SystemExit(f"STATUS frame self-check failed: {encode(STATUS).hex()}")

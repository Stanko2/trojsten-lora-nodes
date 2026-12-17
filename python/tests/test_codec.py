#!/usr/bin/env python3
"""Offline checks for the USB frame codec. No radio and no serial port."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from lora_usb import (
    DISPLAY,
    ERR,
    GROUP_LIST,
    SEND,
    STATUS,
    Parser,
    Recv,
    Status,
    crc16_ibm,
    encode,
    parse_group_list,
    self_check,
)


def test_crc_and_status_frame() -> None:
    self_check()
    assert crc16_ibm(b"123456789") == 0x4B37
    frame = encode(STATUS)
    parser = Parser()
    parser.push(b"\x00\xff" + frame)
    got = parser.pop()
    assert got is not None
    assert got.type == STATUS
    assert got.payload == b""
    assert parser.pop() is None


def test_back_to_back_and_bad_crc() -> None:
    good = encode(STATUS)
    bad = bytearray(good)
    bad[-1] ^= 0xFF
    parser = Parser()
    parser.push(bytes(bad) + good + good)
    first = parser.pop()
    second = parser.pop()
    assert first is not None and first.type == STATUS and first.payload == b""
    assert second is not None and second.type == STATUS
    assert parser.pop() is None


def test_oversized_length_resyncs() -> None:
    good = encode(ERR, bytes((1, SEND)))
    parser = Parser()
    parser.push(bytes((0xC3, 0x04, 0xC1, 0x00)) + good)
    got = parser.pop()
    assert got is not None
    assert got.type == ERR
    assert got.payload == bytes((1, SEND))


def test_status_and_recv_layout() -> None:
    raw = bytes.fromhex("0201000000128025000015030101")
    status = Status.from_payload(raw)
    assert status.node_id == 2
    assert status.mesh is True
    assert status.role_name == "client"
    assert status.battery_mv == 0
    assert status.channel == 18
    assert status.freq_mhz == 868.125
    assert status.air_bps == 9600
    assert status.power_dbm == 21
    assert status.hops == 3
    assert status.usb_up is True
    assert status.ble_up is True
    assert status.radio_tuple() == (21, 9600, 18, 3)

    payload = bytes((0, 0, 0, 2, 9, 0x1B, 0xD0, 0xFF, 0xFB, 0)) + b"hi"
    recv = Recv.from_payload(payload)
    assert recv.scope_name == "broadcast"
    assert recv.src == 2 and recv.seq == 9
    assert recv.hops_left == 3 and recv.hop_start == 3
    assert recv.rssi == -48
    assert recv.snr == -5
    assert recv.display == 0
    assert recv.text == b"hi"


def test_group_list() -> None:
    key = b"lora-usb-test-01"
    payload = bytes((1, 4)) + key
    assert parse_group_list(payload) == [(4, key)]
    assert parse_group_list(bytes((0,))) == []
    listed = encode(GROUP_LIST, payload)
    parser = Parser()
    parser.push(listed)
    frame = parser.pop()
    assert frame is not None and parse_group_list(frame.payload) == [(4, key)]


def test_display_roundtrip() -> None:
    blob = encode(DISPLAY, bytes((3, 0, 0)) + b"USB OK")
    parser = Parser()
    parser.push(blob)
    frame = parser.pop()
    assert frame is not None
    assert frame.type == DISPLAY
    assert frame.payload == bytes((3, 0, 0)) + b"USB OK"


def main() -> None:
    test_crc_and_status_frame()
    test_back_to_back_and_bad_crc()
    test_oversized_length_resyncs()
    test_status_and_recv_layout()
    test_group_list()
    test_display_roundtrip()
    print("codec ok")


if __name__ == "__main__":
    main()

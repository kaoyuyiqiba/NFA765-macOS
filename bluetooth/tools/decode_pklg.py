#!/usr/bin/env python3
"""Decode PacketLogger HCI command/event records without changing the controller."""
import argparse
import struct
from pathlib import Path


def records(data):
    offset = 0
    while offset < len(data):
        if len(data) - offset < 13:
            raise ValueError(f"truncated PacketLogger header at {offset}")
        length, seconds, micros, kind = struct.unpack_from(">IIIB", data, offset)
        end = offset + length + 4
        if length < 9 or end > len(data):
            raise ValueError(f"invalid PacketLogger record at {offset}: {length}")
        yield seconds, micros, kind, data[offset + 13:end]
        offset = end


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--opcode", action="append", type=lambda v: int(v, 16),
                        help="show only this hexadecimal HCI opcode; repeatable")
    args = parser.parse_args()
    for seconds, micros, kind, payload in records(args.capture.read_bytes()):
        opcode = None
        if kind == 0 and len(payload) >= 3:
            opcode = int.from_bytes(payload[:2], "little")
        elif kind == 1 and len(payload) >= 6:
            if payload[0] == 0x0e:
                opcode = int.from_bytes(payload[3:5], "little")
            elif payload[0] == 0x0f:
                opcode = int.from_bytes(payload[4:6], "little")
        if kind not in (0, 1) or args.opcode and opcode not in args.opcode:
            continue
        label = "CMD" if kind == 0 else "EVT"
        print(f"{seconds}.{micros:06d} {label} {payload.hex(' ')}")


if __name__ == "__main__":
    main()

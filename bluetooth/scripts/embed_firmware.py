#!/usr/bin/env python3
"""Generate Mach-O incbin assembly and the typed WCN6855 firmware table."""

from __future__ import annotations

import argparse
import pathlib
import re


PATCH = re.compile(r"AthrBT_0x([0-9a-fA-F]{8})\.dfu$")
NVM = re.compile(r"ramps_0x([0-9a-fA-F]{8})(.*)\.dfu$")


def metadata(path: pathlib.Path) -> tuple[str, int, int, bool, bool]:
    match = PATCH.fullmatch(path.name)
    if match:
        return "Rampatch", int(match.group(1), 16), 0, False, False
    match = NVM.fullmatch(path.name)
    if not match:
        raise ValueError(f"unsupported firmware filename: {path.name}")
    suffix = [part for part in match.group(2).split("_") if part]
    board = next((int(part, 16) for part in suffix
                  if re.fullmatch(r"[0-9a-fA-F]{4}", part)), 0)
    return ("Nvm", int(match.group(1), 16), board,
            any(part.lower() == "gf" for part in suffix),
            any(part.lower() == "lehp" for part in suffix))


def symbol(path: pathlib.Path) -> str:
    return "nfa_fw_" + re.sub(r"[^a-zA-Z0-9]", "_", path.stem).lower()


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("firmware", type=pathlib.Path)
    parser.add_argument("assembly", type=pathlib.Path)
    parser.add_argument("table", type=pathlib.Path)
    args = parser.parse_args()
    files = sorted(args.firmware.glob("*.dfu"))
    if not files:
        raise SystemExit("no DFU files found")

    assembly = [".section __DATA,__const", ".p2align 4"]
    table = ['#include "EmbeddedFirmware.h"', "", "namespace nfa765bt {"]
    rows: list[str] = []
    for path in files:
        kind, rom, board, gf, lehp = metadata(path)
        sym = symbol(path)
        escaped = str(path.resolve()).replace("\\", "\\\\").replace('"', '\\"')
        assembly += [f".globl _{sym}", f"_{sym}:", f'.incbin "{escaped}"', ".p2align 4"]
        table.append(f'extern "C" const uint8_t {sym}[];')
        rows.append(
            f'    {{{sym}, {path.stat().st_size}u, "{path.name}", '
            f'FirmwareKind::{kind}, 0x{rom:08x}u, 0x{board:04x}u, '
            f'{str(gf).lower()}, {str(lehp).lower()}}},')
    table += ["", "const FirmwareView gFirmware[] = {"] + rows + [
        "};", "const size_t gFirmwareCount = sizeof(gFirmware) / sizeof(gFirmware[0]);",
        "", "} // namespace nfa765bt", ""]
    args.assembly.write_text("\n".join(assembly) + "\n")
    args.table.write_text("\n".join(table))


if __name__ == "__main__":
    main()

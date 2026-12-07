"""Embed the relocation-free user-mode XMB selector handlers."""

from pathlib import Path
import re
import subprocess
import sys


object_file, binary, header = map(Path, sys.argv[1:])
relocations = subprocess.check_output(["psp-readelf", "-rW", object_file], text=True)
sections = re.findall(r"Relocation section '([^']+)'", relocations)
if any(section != ".rel.pdr" for section in sections):
    raise SystemExit("Selector handlers must contain no executable relocations")
subprocess.run(["psp-objcopy", "-O", "binary", "-j", ".text", object_file, binary], check=True)
symbols = subprocess.check_output(["psp-nm", "-n", object_file], text=True)
addresses = {name: int(address, 16) for address, name in re.findall(
    r"^([\da-f]+) T prox_selector_ui_(\w+)$", symbols, flags=re.MULTILINE)}
entries = ("open", "count", "rows", "row", "text", "action", "set_count", "frame", "dialog_result", "pad", "notice")
data = binary.read_bytes()
if (not data or len(data) % 4 or len(data) > 4096 or set(addresses) != set(entries) or
        any(address % 4 or address >= len(data) for address in addresses.values())):
    raise SystemExit("Unexpected selector section or entry point")
lines = ["/* Generated from the PRO-X user-mode XMB selector. */",
         *(f"#define SELECTOR_UI_{name.upper()} {addresses[name]}" for name in entries),
         "static const unsigned char selector_ui_code[] = {"]
lines.extend("    " + ", ".join(f"0x{byte:02x}" for byte in data[i:i+16]) + ","
             for i in range(0, len(data), 16))
header.write_text("\n".join(lines + ["};", ""]), encoding="ascii")

"""Embed the relocation-free PSP user-mode Settings UI bridge."""

from pathlib import Path
import re
import subprocess
import sys


object_file, binary, header = map(Path, sys.argv[1:4])
if len(sys.argv) == 4:
    prefix = 'format_ui'
    entries = ('open', 'warning', 'preview_result', 'warning_result', 'run', 'scan', 'scanned',
               'complete', 'restart_result', 'show_guide')
else:
    if sys.argv[4:] != ['update_power_ui']:
        raise SystemExit('Unknown Settings bridge')
    prefix = 'update_power_ui'
    entries = ('check', 'acknowledge')
info = subprocess.check_output(['psp-readelf', '-rW', object_file], text=True)
sections = re.findall(r"Relocation section '([^']+)'", info)
if any(section != '.rel.pdr' for section in sections):
    raise SystemExit('Settings bridge must contain no executable relocations')
subprocess.run(['psp-objcopy', '-O', 'binary', '-j', '.text', object_file, binary], check=True)
symbols = subprocess.check_output(['psp-nm', '-n', object_file], text=True)
addresses = dict((name, int(address, 16)) for address, name in re.findall(
    rf'^([\da-f]+) T prox_{prefix}_(\w+)$', symbols, flags=re.MULTILINE))
data = binary.read_bytes()
if (not data or len(data) % 4 or len(data) > 4096 or set(addresses) != set(entries) or
        any(address % 4 or address >= len(data) for address in addresses.values())):
    raise SystemExit('Unexpected Settings bridge section or entry point')
lines = ['/* Generated from the PRO-X user-mode Settings UI. */',
         *(f'#define {prefix.upper()}_{name.upper()} {addresses[name]}' for name in entries),
         f'static const unsigned char {prefix}_code[] = {{']
lines.extend('    ' + ', '.join(f'0x{byte:02x}' for byte in data[i:i+16]) + ','
             for i in range(0, len(data), 16))
header.write_text('\n'.join(lines + ['};', '']), encoding='ascii')

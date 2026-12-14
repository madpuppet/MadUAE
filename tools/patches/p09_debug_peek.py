"""MadUAE patch 09: WinUAE's debug memory reads (get_byte_debug and friends) peek RAM and ROM instead of reading through the
memory banks.

Without an MMU, upstream's get_*_debug() is a plain get_byte() / get_word() / get_long(), which runs the bank's read
function: on custom registers a real chipset read (on OCS / ECS reading a write only register writes to it), on the CIAs an
interrupt acknowledge, on the UAE boot ROM the filesystem's interrupt request taken. The disassembler (instruction words and
the operand values it shows), calc and the exception logging use these, and MadUAE runs them in the middle of emulation.
With this patch they read RAM and ROM straight from the host copy (maduae_peek_byte, od-mad/mad_host.cpp); anything else
reads as all ones.
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
from patch_util import patch
os.chdir(os.path.join(os.path.dirname(__file__), '..', '..', 'WinUAE'))

helper = (
    '#ifdef MADUAE\n'
    '// MadUAE: debug reads never go through the banks\' read functions (see tools/patches/p09_debug_peek.py)\n'
    'extern "C" int maduae_peek_byte(uint32_t addr, uint8_t *out);\n'
    'static uae_u32 maduae_debug_peek(uaecptr addr, int size)\n'
    '{\n'
    '\tuae_u32 v = 0;\n'
    '\tfor (int i = 0; i < size; i++) {\n'
    '\t\tuae_u8 b;\n'
    '\t\tif (!maduae_peek_byte(addr + i, &b))\n'
    '\t\t\tb = 0xff;\n'
    '\t\tv = (v << 8) | b;\n'
    '\t}\n'
    '\treturn v;\n'
    '}\n'
    '#endif\n\n'
)
patch('debug.cpp', 'uae_u32 get_byte_debug (uaecptr addr)\n{', helper + 'uae_u32 get_byte_debug (uaecptr addr)\n{')

for fn, size in (('get_byte', 1), ('get_word', 2), ('get_long', 4)):
    patch('debug.cpp',
          '\t} else {\n\t\tv = %s (addr);\n\t}\n\treturn v;\n' % fn,
          '\t} else {\n#ifdef MADUAE\n\t\tv = maduae_debug_peek(addr, %d);\n#else\n\t\tv = %s (addr);\n#endif\n\t}\n\treturn v;\n' % (size, fn))

for fn, size in (('get_word', 2), ('get_long', 4)):
    patch('debug.cpp',
          '\t\tif (valid_address (addr, %d))\n\t\t\treturn %s (addr);\n' % (size, fn),
          '#ifdef MADUAE\n\t\treturn maduae_debug_peek(addr, %d);\n#endif\n\t\tif (valid_address (addr, %d))\n\t\t\treturn %s (addr);\n' % (size, size, fn))
print('p09 applied')

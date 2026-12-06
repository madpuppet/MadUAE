"""MadUAE patch 03: CPU writes to the custom NO-OP register ($DFF1FE) go to MadUAE (od-mad/mad_host.cpp).

Programs built from MadUAE's templates report where their sections were loaded by writing a short sequence there (see
maduae_custom_noop_write). On a real Amiga $DFF1FE does nothing, so the same binary runs anywhere. Copper writes are ignored.
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
from patch_util import patch
os.chdir(os.path.join(os.path.dirname(__file__), '..', '..', 'WinUAE'))

patch('custom.cpp',
      '\tuaecptr oaddr = addr;\n\taddr &= 0x1FE;\n\tvalue &= 0xffff;\n',
      '\tuaecptr oaddr = addr;\n\taddr &= 0x1FE;\n\tvalue &= 0xffff;\n'
      '#ifdef MADUAE\n\tif (addr == 0x1FE && !copper_access) {\n'
      '\t\textern void maduae_custom_noop_write(uae_u16);\n\t\tmaduae_custom_noop_write((uae_u16)value);\n\t}\n#endif\n')
print('p03 applied')

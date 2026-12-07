"""MadUAE patch 04: report every copper instruction to MadUAE's copper debugger (debug.cpp record_copper()), see od-mad/mad_host.cpp."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
from patch_util import patch
os.chdir(os.path.join(os.path.dirname(__file__), '..', '..', 'WinUAE'))

patch('debug.cpp',
      'void record_copper (uaecptr addr, uaecptr nextaddr, uae_u16 word1, uae_u16 word2, int hpos, int vpos)\n{\n',
      'void record_copper (uaecptr addr, uaecptr nextaddr, uae_u16 word1, uae_u16 word2, int hpos, int vpos)\n{\n'
      '#ifdef MADUAE\n\textern void maduae_copper_hook(uaecptr, uae_u16, uae_u16, int, int);\n\tmaduae_copper_hook(addr, word1, word2, hpos, vpos);\n#endif\n')
print('p04 applied')

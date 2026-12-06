"""MadUAE patch 02: let MadUAE's debugger take the per instruction debugger entry (debug.cpp debug()), see od-mad/mad_host.cpp."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
from patch_util import patch
os.chdir(os.path.join(os.path.dirname(__file__), '..', '..', 'WinUAE'))

patch('debug.cpp',
      '\tif (savestate_state || quit_program)\n\t\treturn;\n\n\tdisasm_init();\n\taddhistory ();\n',
      '\tif (savestate_state || quit_program)\n\t\treturn;\n\n'
      '#ifdef MADUAE\n\textern bool maduae_debug_hook(void);\n\tif (maduae_debug_hook())\n\t\treturn;\n#endif\n\n'
      '\tdisasm_init();\n\taddhistory ();\n')
print('p02 applied')

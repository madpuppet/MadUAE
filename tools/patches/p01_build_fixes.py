"""MadUAE patch 01: compile fixes for building the WinUAE core with a trimmed feature set (od-mad/sysconfig.h)."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
from patch_util import patch
os.chdir(os.path.join(os.path.dirname(__file__), '..', '..', 'WinUAE'))

patch('a2091.cpp',
      '#ifdef WITH_DSP\n#include "dsp3210/dsp_glue.h"\n#endif',
      '#ifdef WITH_DSP\n#include "dsp3210/dsp_glue.h"\n#else // MadUAE: build without the DSP3210\n'
      'static const bool is_dsp_installed = false;\nstatic void dsp_write(uae_u8) {}\nstatic uae_u8 dsp_read(void) { return 0; }\n#endif')

patch('inputdevice.cpp',
      '\tstruct picasso96_state_struct *state = &picasso96_state[monid];\n',
      '#ifdef PICASSO96 // MadUAE: build without PICASSO96\n\tstruct picasso96_state_struct *state = &picasso96_state[monid];\n#endif\n')

patch('main.cpp',
      '\tp->scsi = 0;\n#ifdef _WIN32\n\tp->win32_aspi = 0;\n#endif\n',
      '\tp->scsi = 0;\n#if 0 // MadUAE: win32_aspi no longer exists in uae_prefs\n\tp->win32_aspi = 0;\n#endif\n')
patch('specialmonitors.cpp',
      '#include "png.h"\n',
      '#ifndef MADUAE // MadUAE: no libpng, so no genlock test card image\n#include "png.h"\n')
patch('specialmonitors.cpp',
      'static bool do_genlock(struct vidbuffer *src,',
      '#else\nstatic bool load_genlock_image(void) { return false; }\n#endif\n\nstatic bool do_genlock(struct vidbuffer *src,')
print('p01 applied')

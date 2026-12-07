"""MadUAE patch 05: map a beam position to the frame's pixels (drawing.cpp), for the emulator screen's beam marker, see od-mad/mad_host.cpp."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
from patch_util import patch
os.chdir(os.path.join(os.path.dirname(__file__), '..', '..', 'WinUAE'))

# where a colour clock shows: lightpen_update()'s pixel -> beam mapping turned round, moved right 75 hires pixels (18.75
# colour clocks) as measured by writing COLOR00 at known beam positions: a write at hpos h changes the frame from x on
patch('drawing.cpp',
      'void draw_denise_line_queue_flush(void)\n{\n',
      '#ifdef MADUAE\n'
      'extern "C" void maduae_beam_to_pixel(int hpos, int vpos, int *x, int *y, int *w, int *h)\n{\n'
      '\tint shift = 1 + currprefs.gfx_resolution;\n'
      '\t*x = ((4 * hpos - 41) << shift) / 4 - visible_left_border;\n'
      '\t*w = 1 << shift;\n'
      '\t*y = (vpos - minfirstline) << linedbl;\n'
      '\t*h = 1 << linedbl;\n'
      '}\n'
      '#endif\n\n'
      'void draw_denise_line_queue_flush(void)\n{\n')
print('p05 applied')

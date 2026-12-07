"""MadUAE patch 08: Paula's audio channels for the Sound window. audio.cpp reports each channel's registers and DMA
state, records every output sample of each channel for the scopes, and lets the host mute channels (od-mad/maduae.h)."""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
from patch_util import patch
os.chdir(os.path.join(os.path.dirname(__file__), '..', '..', 'WinUAE'))

# each channel's latest sample before muting, so a muted channel's scope still shows it
patch('audio.cpp',
      'static void newsample(int nr, sample8_t sample)\n{\n',
      '#ifdef MADUAE\n'
      'static int maduae_unmuted_sample[AUDIO_CHANNELS_PAULA];\n'
      'static uaecptr maduae_play_start[AUDIO_CHANNELS_PAULA];      // the sample playing (audio_getloadpt)\n'
      'static int maduae_play_len[AUDIO_CHANNELS_PAULA];\n'
      '#endif\n'
      'static void newsample(int nr, sample8_t sample)\n{\n')
patch('audio.cpp',
      '\tif (!(audio_channel_mask & (1 << nr)))\n\t\tsample = 0;\n',
      '#ifdef MADUAE\n'
      '\tmaduae_unmuted_sample[nr] = sample;\n'
      '#endif\n'
      '\tif (!(audio_channel_mask & (1 << nr)))\n\t\tsample = 0;\n')
# the sample playing: DMA reloads its pointer from LC as a sample starts and loops (players write LC / LEN for the next
# loop as soon as one starts, so the registers alone don't say what is playing)
patch('audio.cpp',
      'uaecptr audio_getloadpt(int nr)\n{\n\tstruct audio_channel_data *cdp = audio_channel + nr;\n',
      'uaecptr audio_getloadpt(int nr)\n{\n\tstruct audio_channel_data *cdp = audio_channel + nr;\n'
      '#ifdef MADUAE\n'
      '\tmaduae_play_start[nr] = cdp->lc;\n'
      '\tmaduae_play_len[nr] = cdp->len;\n'
      '#endif\n')
# the channel state, the scope ring and the mute mask
patch('audio.cpp',
      'void audio_reset (void)\n{\n',
      '''#ifdef MADUAE
#include "od-mad/maduae.h"

static uae_u32 maduae_scope_count;
static uae_s16 maduae_scope[AUDIO_CHANNELS_PAULA][MADUAE_AUDIO_SCOPE];

// each output sample: what each channel puts into the mix, muted or not (sample * volume; with the volume counter
// emulation on, its filter's output, which is silent while muted)
static void maduae_audio_scope(void)
{
\tint slot = maduae_scope_count % MADUAE_AUDIO_SCOPE;
\tfor (int i = 0; i < AUDIO_CHANNELS_PAULA; i++) {
\t\tstruct audio_channel_data *cdp = audio_channel + i;
\t\tint v = currprefs.sound_volcnt ? cdp->data.current_sample : maduae_unmuted_sample[i] * cdp->data.audvol;
\t\tif (v > 32767)
\t\t\tv = 32767;
\t\tif (v < -32768)
\t\t\tv = -32768;
\t\tmaduae_scope[i][slot] = (uae_s16)v;
\t}
\tmaduae_scope_count++;
}

extern "C" void maduae_get_audio_state(maduae_audio_state *s)
{
\tmemset(s, 0, sizeof *s);
\ts->pal = ispal(NULL) ? 1 : 0;
\ts->sampleRate = currprefs.sound_freq;
\ts->adkcon = adkcon;
\ts->ledFilter = led_filter_on ? 1 : 0;
\tfor (int i = 0; i < AUDIO_CHANNELS_PAULA; i++) {
\t\tstruct audio_channel_data *cdp = audio_channel + i;
\t\tmaduae_audio_channel *c = &s->ch[i];
\t\tc->lc = cdp->lc;
\t\tc->pt = cdp->pt;
\t\tc->playStart = maduae_play_start[i];
\t\tc->playLen = maduae_play_len[i];
\t\tc->len = cdp->len;
\t\tc->wlen = cdp->wlen;
\t\tc->per = cdp->per / CYCLE_UNIT;
\t\tc->vol = cdp->data.audvol;
\t\tc->dat = cdp->dat;
\t\tc->state = cdp->state;
\t\tc->dma = (dmacon & DMA_MASTER) && (dmacon & (DMA_AUD0 << i)) ? 1 : 0;
\t\tc->irq = isirq(i) ? 1 : 0;
\t\tc->attachVol = (adkcon >> i) & 1;
\t\tc->attachPer = (adkcon >> (i + 4)) & 1;
\t\tc->muted = (audio_channel_mask & (1 << i)) ? 0 : 1;
\t}
\ts->scopeCount = maduae_scope_count;
\tmemcpy(s->scope, maduae_scope, sizeof s->scope);
}

extern "C" void maduae_set_audio_mask(int mask)
{
\taudio_channel_mask = mask & 15;
}
#else
#define maduae_audio_scope()
#endif

void audio_reset (void)
{
''')
# record a scope sample with each output sample (both ways the mixer makes one)
patch('audio.cpp',
      '\t(*sample_handler) ();\n}\n\nvoid update_audio (void)\n',
      '\tmaduae_audio_scope();\n\t(*sample_handler) ();\n}\n\nvoid update_audio (void)\n')
patch('audio.cpp',
      '\t\t\t\t\t(*sample_handler) ();\n#if SOUNDSTUFF > 1\n\t\t\t\t\tif (outputsample == 0)\n',
      '\t\t\t\t\tmaduae_audio_scope();\n\t\t\t\t\t(*sample_handler) ();\n#if SOUNDSTUFF > 1\n\t\t\t\t\tif (outputsample == 0)\n')
print('p08 applied')

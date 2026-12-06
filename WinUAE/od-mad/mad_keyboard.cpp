//==================================================================================================================================
// MadUAE keyboard translation tables. The app sends raw Amiga keycodes (maduae_key), but the core still needs its default
// PC->Amiga tables registered before the first default_prefs(). The native codes are DirectInput scancodes, as in
// od-win32/keyboard_win32.cpp, from where the table below is copied.
//==================================================================================================================================
#include "sysconfig.h"
#include <windows.h>
#include <dinput.h>
#include "sysdeps.h"
#include "options.h"
#include "inputdevice.h"
#include "od-generic/keymap.h"

static const int native_keys[HOST_KEY_COUNT] = {
 -1, // HOST_KEY_NONE
 DIK_ESCAPE, // HOST_KEY_ESCAPE
 DIK_F1, // HOST_KEY_F1
 DIK_F2, // HOST_KEY_F2
 DIK_F3, // HOST_KEY_F3
 DIK_F4, // HOST_KEY_F4
 DIK_F5, // HOST_KEY_F5
 DIK_F6, // HOST_KEY_F6
 DIK_F7, // HOST_KEY_F7
 DIK_F8, // HOST_KEY_F8
 DIK_F9, // HOST_KEY_F9
 DIK_F10, // HOST_KEY_F10
 DIK_1, // HOST_KEY_1
 DIK_2, // HOST_KEY_2
 DIK_3, // HOST_KEY_3
 DIK_4, // HOST_KEY_4
 DIK_5, // HOST_KEY_5
 DIK_6, // HOST_KEY_6
 DIK_7, // HOST_KEY_7
 DIK_8, // HOST_KEY_8
 DIK_9, // HOST_KEY_9
 DIK_0, // HOST_KEY_0
 DIK_TAB, // HOST_KEY_TAB
 DIK_A, // HOST_KEY_A
 DIK_B, // HOST_KEY_B
 DIK_C, // HOST_KEY_C
 DIK_D, // HOST_KEY_D
 DIK_E, // HOST_KEY_E
 DIK_F, // HOST_KEY_F
 DIK_G, // HOST_KEY_G
 DIK_H, // HOST_KEY_H
 DIK_I, // HOST_KEY_I
 DIK_J, // HOST_KEY_J
 DIK_K, // HOST_KEY_K
 DIK_L, // HOST_KEY_L
 DIK_M, // HOST_KEY_M
 DIK_N, // HOST_KEY_N
 DIK_O, // HOST_KEY_O
 DIK_P, // HOST_KEY_P
 DIK_Q, // HOST_KEY_Q
 DIK_R, // HOST_KEY_R
 DIK_S, // HOST_KEY_S
 DIK_T, // HOST_KEY_T
 DIK_U, // HOST_KEY_U
 DIK_W, // HOST_KEY_W
 DIK_V, // HOST_KEY_V
 DIK_X, // HOST_KEY_X
 DIK_Y, // HOST_KEY_Y
 DIK_Z, // HOST_KEY_Z
 DIK_CAPITAL, // HOST_KEY_CAPITAL
 DIK_NUMPAD1, // HOST_KEY_NUMPAD1
 DIK_NUMPAD2, // HOST_KEY_NUMPAD2
 DIK_NUMPAD3, // HOST_KEY_NUMPAD3
 DIK_NUMPAD4, // HOST_KEY_NUMPAD4
 DIK_NUMPAD5, // HOST_KEY_NUMPAD5
 DIK_NUMPAD6, // HOST_KEY_NUMPAD6
 DIK_NUMPAD7, // HOST_KEY_NUMPAD7
 DIK_NUMPAD8, // HOST_KEY_NUMPAD8
 DIK_NUMPAD9, // HOST_KEY_NUMPAD9
 DIK_NUMPAD0, // HOST_KEY_NUMPAD0
 DIK_DECIMAL, // HOST_KEY_DECIMAL
 DIK_ADD, // HOST_KEY_ADD
 DIK_SUBTRACT, // HOST_KEY_SUBTRACT
 DIK_MULTIPLY, // HOST_KEY_MULTIPLY
 DIK_DIVIDE, // HOST_KEY_DIVIDE
 DIK_NUMPADENTER, // HOST_KEY_NUMPADENTER
 DIK_MINUS, // HOST_KEY_MINUS
 DIK_EQUALS, // HOST_KEY_EQUALS
 DIK_BACK, // HOST_KEY_BACK
 DIK_RETURN, // HOST_KEY_RETURN
 DIK_SPACE, // HOST_KEY_SPACE
 DIK_LSHIFT, // HOST_KEY_LSHIFT
 DIK_LCONTROL, // HOST_KEY_LCONTROL
 DIK_LWIN, // HOST_KEY_LWIN
 DIK_LMENU, // HOST_KEY_LMENU
 DIK_RMENU, // HOST_KEY_RMENU
 DIK_RWIN, // HOST_KEY_RWIN
 DIK_APPS, // HOST_KEY_APPS
 DIK_RCONTROL, // HOST_KEY_RCONTROL
 DIK_RSHIFT, // HOST_KEY_RSHIFT
 DIK_UP, // HOST_KEY_UP
 DIK_DOWN, // HOST_KEY_DOWN
 DIK_LEFT, // HOST_KEY_LEFT
 DIK_RIGHT, // HOST_KEY_RIGHT
 DIK_INSERT, // HOST_KEY_INSERT
 DIK_DELETE, // HOST_KEY_DELETE
 DIK_HOME, // HOST_KEY_HOME
 DIK_NEXT, // HOST_KEY_NEXT
 DIK_PRIOR, // HOST_KEY_PRIOR
 DIK_LBRACKET, // HOST_KEY_LBRACKET
 DIK_RBRACKET, // HOST_KEY_RBRACKET
 DIK_SEMICOLON, // HOST_KEY_SEMICOLON
 DIK_APOSTROPHE, // HOST_KEY_APOSTROPHE
 DIK_GRAVE, // HOST_KEY_GRAVE
 DIK_BACKSLASH, // HOST_KEY_BACKSLASH
 DIK_COMMA, // HOST_KEY_COMMA
 DIK_PERIOD, // HOST_KEY_PERIOD
 DIK_SLASH, // HOST_KEY_SLASH
 DIK_OEM_102, // HOST_KEY_OEM_102
 DIK_F11, // HOST_KEY_F11
 DIK_F13, // HOST_KEY_F13
 DIK_F14, // HOST_KEY_F14
 DIK_F15, // HOST_KEY_F15
 DIK_SYSRQ, // HOST_KEY_SYSRQ
 DIK_END, // HOST_KEY_END
 DIK_PAUSE, // HOST_KEY_PAUSE
 DIK_PAUSE+1, // HOST_KEY_PAUSE_RELEASE
 DIK_F12, // HOST_KEY_F12
 DIK_MEDIASTOP, // HOST_KEY_MEDIASTOP
 DIK_PLAYPAUSE, // HOST_KEY_PLAYPAUSE
 DIK_PREVTRACK, // HOST_KEY_PREVTRACK
 DIK_NEXTTRACK, // HOST_KEY_NEXTTRACK
 DIK_SCROLL, // HOST_KEY_SCROLL
 DIK_NUMLOCK, // HOST_KEY_NUMLOCK
 -1, // HOST_KEY_NONUSHASH
};

static host_keymap s_keymap;

void maduae_keyboard_init(void)
{
    host_keymap_init(&s_keymap, native_keys, false);
    inputdevice_setkeytranslation(s_keymap.translations, s_keymap.mappings);
}

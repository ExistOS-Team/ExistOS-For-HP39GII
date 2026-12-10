#pragma once

#include "keyboard_gii39.h"

#define UI_LANG_EN      0
#define UI_LANG_CN      1

/* Key event states used by UICore */
#define KEY_TRIG            0
#define KEY_LONG_PRESS      1
#define KEY_RELEASE         2

#define KEY_DEFAULT_PREV    KEY_UP
#define KEY_DEFAULT_NEXT    KEY_DOWN

#define KEY_MESSAGE_RET_CAPTURE         1
#define KEY_MESSAGE_RET_FOCUS_NEXT      2
#define KEY_MESSAGE_RET_FOCUS_PREV      3

/* Modern 8-bit Grayscale Palette (0 = black .. 255 = white) */
#define UI_COL_WHITE        255
#define UI_COL_ALT_ROW      248
#define UI_COL_SURFACE      242
#define UI_COL_PILL_BG      228
#define UI_COL_BORDER       184
#define UI_COL_MUTED        104
#define UI_COL_FOCUS_BG      24
#define UI_COL_TEXT          20
#define UI_COL_INK           16
#define UI_COL_BLACK          0

/* Screen Layout Geometry (256x127 LCD) */
#define UI_TOPBAR_Y           0
#define UI_TOPBAR_H          14
#define UI_CONTENT_Y         14
#define UI_CONTENT_H         98
#define UI_SOFTKEY_Y        112
#define UI_SOFTKEY_H         15
#define UI_SOFTKEY_COUNT      6

/* Legacy compatibility constants */
#define WIN_DEFAULT_BG_COLOR            UI_COL_WHITE
#define WIN_DEFAULT_BORDER_COLOR        UI_COL_BORDER
#define WIN_DEFAULT_FONTSIZE            (16)
#define WIN_DEFAULT_TITLE_BG_COLOR      UI_COL_INK
#define WIN_DEFAULT_TITLE_FONT_COLOR    UI_COL_WHITE
#define FUNCKEY_FONTSIZE                (12)
#define FUNCKEY_BAR_Y                   UI_SOFTKEY_Y
#define FUNCKEY_BAR_X                   (0)
#define FUNCKEY_BAR_WITDH               (LCD_PIX_W)
#define FUNCKEY_BAR_BG_COLOR            UI_COL_SURFACE
#define FUNCKEY_ITEM_MAX_CHAR           (8)

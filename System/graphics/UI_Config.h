#pragma once

#include "keyboard_gii39.h"

/* Key event states used by UICore */
#define KEY_TRIG            0
#define KEY_LONG_PRESS      1
#define KEY_RELEASE         2

#define KEY_DEFAULT_PREV    KEY_UP
#define KEY_DEFAULT_NEXT    KEY_DOWN

#define KEY_MESSAGE_RET_CAPTURE         1
#define KEY_MESSAGE_RET_FOCUS_NEXT      2
#define KEY_MESSAGE_RET_FOCUS_PREV      3

/* Modern 16-level Grayscale Palette (exact 4bpp multiples of 17: 0x00..0xFF) */
#define UI_COL_WHITE        255
#define UI_COL_ALT_ROW      238
#define UI_COL_SURFACE      221
#define UI_COL_PILL_BG      204
#define UI_COL_BORDER       170
#define UI_COL_MUTED        102
#define UI_COL_FOCUS_BG     221
#define UI_COL_FOCUS_FG      17
/* Datum: small 6x12 spans lack the focus rail of a full row. Keep the
 * transient closer three steps lighter than regular ink, not the paper. */
#define UI_COL_EDIT_MARK    187
#define UI_COL_EDIT_GHOST    68
#define UI_COL_DATA_INK      34
#define UI_COL_KEYBAR       238
#define UI_COL_SEGMENT       17
#define UI_COL_TEXT          17
#define UI_COL_INK           17
#define UI_COL_BLACK          0

/* English edition: roles, not application-specific grayscale recipes.
 * Focus is a light wash plus an ink stroke. Only a pressed key inverts.
 * A selected field remains light while the user edits its value. */
#define UI_COL_CARD         UI_COL_ALT_ROW
#define UI_COL_ACTION       UI_COL_INK
#define UI_COL_SECONDARY     68
#define UI_COL_HELP          68
#define UI_COL_KEYCAP       UI_COL_PILL_BG
#define UI_COL_DISABLED     UI_COL_MUTED
#define UI_COL_SHADOW       UI_COL_BORDER
#define UI_COL_RULE         UI_COL_PILL_BG
#define UI_COL_FIELD        UI_COL_SURFACE
#define UI_COL_REVERSE      UI_COL_WHITE
/* Datum: quiet borders, independent of the NUM packed-palette contract. */
#define UI_COL_GROUP        187
#define UI_COL_MATH_SLOT     UI_COL_GROUP
#define UI_COL_MATH_SLOT_ACTIVE UI_COL_BORDER
#define UI_COL_MATH_SLOT_PAPER UI_COL_ALT_ROW
#define UI_COL_INDEX        204
#define UI_COL_TOP_RULE     187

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
#define FUNCKEY_BAR_BG_COLOR            UI_COL_KEYBAR
#define FUNCKEY_ITEM_MAX_CHAR           (6)

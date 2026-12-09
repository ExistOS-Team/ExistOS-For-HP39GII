#include "board_up.h"
#include "keyboard_up.h"

#include "regspinctrl.h"

#include "../debug.h"

#define KBD_COLS (5U)
#define KBD_ROWS (11U)

#define KBD_COL_BANK1_MASK   ((1U << 22) | (1U << 23) | (1U << 25) | (1U << 26) | (1U << 27))
#define KBD_ROW_BANK0_MASK   (1U << 20)
#define KBD_ROW_BANK1_MASK   (1U << 24)
#define KBD_ROW_BANK2_MASK   ((1U << 14) | (1U << 8) | (1U << 7) | (1U << 6) | \
                              (1U << 5) | (1U << 4) | (1U << 3) | (1U << 2))
#define KBD_KEYON_BANK0_MASK (1U << 14)

uint8_t key_matrix[5][11] = {0};
uint8_t key_matrix_last[5][11] = {0};

Keys_t ChangedKey = (Keys_t)255;

static void release_all_row_lines(void) {
    /* Keep all unselected keypad row lines Hi-Z (input) to prevent push-pull shorts */
    HW_PINCTRL_DOE0_CLR(KBD_ROW_BANK0_MASK);
    HW_PINCTRL_DOE1_CLR(KBD_ROW_BANK1_MASK);
    HW_PINCTRL_DOE2_CLR(KBD_ROW_BANK2_MASK);
}

void portKeyboardGPIOInit(void) {
    BF_CS6(
        PINCTRL_MUXSEL3,
        BANK1_PIN22, 3,
        BANK1_PIN23, 3,
        BANK1_PIN24, 3,
        BANK1_PIN25, 3,
        BANK1_PIN26, 3,
        BANK1_PIN27, 3);
    BF_CS6(
        PINCTRL_MUXSEL4,
        BANK2_PIN02, 3,
        BANK2_PIN03, 3,
        BANK2_PIN04, 3,
        BANK2_PIN05, 3,
        BANK2_PIN06, 3,
        BANK2_PIN07, 3);
    BF_CS1(
        PINCTRL_MUXSEL4,
        BANK2_PIN08, 3);

    BF_CS1(
        PINCTRL_MUXSEL4,
        BANK2_PIN14, 3);

    BF_CS1(
        PINCTRL_MUXSEL0,
        BANK0_PIN14, 3);

    BF_CS1(
        PINCTRL_MUXSEL1,
        BANK0_PIN20, 3);

    /* Column pins: inputs (atomic bitmask operations touch only keypad pins) */
    HW_PINCTRL_DOE1_CLR(KBD_COL_BANK1_MASK);
    HW_PINCTRL_DOUT1_SET(KBD_COL_BANK1_MASK);

    /* Row pins: idle Hi-Z inputs with DOUT pre-cleared to 0 (open-drain style active-low scan) */
    release_all_row_lines();
    HW_PINCTRL_DOUT0_CLR(KBD_ROW_BANK0_MASK);
    HW_PINCTRL_DOUT1_CLR(KBD_ROW_BANK1_MASK);
    HW_PINCTRL_DOUT2_CLR(KBD_ROW_BANK2_MASK);

    /* Key ON: Bank 0 Pin 14 input */
    HW_PINCTRL_DOE0_CLR(KBD_KEYON_BANK0_MASK);
    HW_PINCTRL_DOUT0_SET(KBD_KEYON_BANK0_MASK);
}

static void set_row_line(int row_line) {
    /* Always release all row lines to Hi-Z before enabling the active row */
    release_all_row_lines();

    /* Drive ONLY the selected row LOW (DOUT=0, DOE=1) */
    switch (row_line) {
    case 0:
        HW_PINCTRL_DOUT2_CLR(1U << 6);
        HW_PINCTRL_DOE2_SET(1U << 6);
        break;
    case 1:
        HW_PINCTRL_DOUT2_CLR(1U << 5);
        HW_PINCTRL_DOE2_SET(1U << 5);
        break;
    case 2:
        HW_PINCTRL_DOUT2_CLR(1U << 4);
        HW_PINCTRL_DOE2_SET(1U << 4);
        break;
    case 3:
        HW_PINCTRL_DOUT2_CLR(1U << 2);
        HW_PINCTRL_DOE2_SET(1U << 2);
        break;
    case 4:
        HW_PINCTRL_DOUT2_CLR(1U << 3);
        HW_PINCTRL_DOE2_SET(1U << 3);
        break;
    case 5:
        HW_PINCTRL_DOUT1_CLR(1U << 24);
        HW_PINCTRL_DOE1_SET(1U << 24);
        break;
    case 6:
        HW_PINCTRL_DOUT2_CLR(1U << 8);
        HW_PINCTRL_DOE2_SET(1U << 8);
        break;
    case 7:
        HW_PINCTRL_DOUT2_CLR(1U << 7);
        HW_PINCTRL_DOE2_SET(1U << 7);
        break;
    case 8:
        HW_PINCTRL_DOUT0_CLR(1U << 20);
        HW_PINCTRL_DOE0_SET(1U << 20);
        break;
    case 9:
        HW_PINCTRL_DOUT2_CLR(1U << 14);
        HW_PINCTRL_DOE2_SET(1U << 14);
        break;
    default:
        break;
    }
}

static unsigned int read_col_line(int col_line) {
    switch (col_line) {
    case 0:
        return (BF_RD(PINCTRL_DIN1, DIN) >> 23) & 1U;
    case 1:
        return (BF_RD(PINCTRL_DIN1, DIN) >> 25) & 1U;
    case 2:
        return (BF_RD(PINCTRL_DIN1, DIN) >> 27) & 1U;
    case 3:
        return (BF_RD(PINCTRL_DIN1, DIN) >> 26) & 1U;
    case 4:
        return (BF_RD(PINCTRL_DIN1, DIN) >> 22) & 1U;
    default:
        break;
    }
    return 1U;
}

Keys_t portGetChangedKey(void) {
    Keys_t ret;
    if ((uint32_t)ChangedKey == 255U) {
        return (Keys_t)255;
    }

    uint32_t k = (uint32_t)ChangedKey;
    uint32_t col = k % 8U;
    uint32_t row = k >> 3;
    if (col < KBD_COLS && row < KBD_ROWS) {
        key_matrix_last[col][row] = key_matrix[col][row];
        ret = ChangedKey;
    } else {
        ret = (Keys_t)255;
    }

    ChangedKey = (Keys_t)255;
    return ret;
}

bool portIsKeyDown(Keys_t key) {
    uint32_t k = (uint32_t)key;
    uint32_t col = k % 8U;
    uint32_t row = k >> 3;
    if (col >= KBD_COLS || row >= KBD_ROWS) {
        return false;
    }
    return key_matrix[col][row] != 0U;
}

void portKeyScan(void) {
    for (int y = 0; y < 10; y++) {
        set_row_line(y);
        portDelayus(5);
        for (int x = 0; x < 5; x++) {
            key_matrix[x][y] = (uint8_t)(!read_col_line(x));
            if (key_matrix_last[x][y] != key_matrix[x][y]) {
                if ((uint32_t)ChangedKey == 255U) {
                    ChangedKey = (Keys_t)((y << 3) + x);
                }
            }
        }
    }

    release_all_row_lines();

    key_matrix[0][10] = (uint8_t)((BF_RD(PINCTRL_DIN0, DIN) >> 14) & 1U);

    if (key_matrix_last[0][10] != key_matrix[0][10]) {
        if ((uint32_t)ChangedKey == 255U) {
            ChangedKey = (Keys_t)((10 << 3) + 0);
        }
    }
}

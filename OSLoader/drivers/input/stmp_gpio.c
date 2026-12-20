#include "board_up.h"
#include "keyboard_up.h"

#include "regspinctrl.h"

#include "../debug.h"

#define KBD_COLS (5U)
#define KBD_ROWS (11U)

#define KBD_COL_BANK1_MASK   ((1U << 22) | (1U << 23) | (1U << 25) | (1U << 26) | (1U << 27))
/* STMP3770 HW_PINCTRL_PULL1 supports pull-ups on BANK1 pins 22, 25, 26, 27 (pin 23 has no bit) */
#define KBD_COL_PULL1_MASK   (BM_PINCTRL_PULL1_BANK1_PIN22 | BM_PINCTRL_PULL1_BANK1_PIN25 | \
                              BM_PINCTRL_PULL1_BANK1_PIN26 | BM_PINCTRL_PULL1_BANK1_PIN27)
#define KBD_ROW_BANK0_MASK   (1U << 20)
#define KBD_ROW_BANK1_MASK   (1U << 24)
#define KBD_ROW_BANK2_MASK   ((1U << 14) | (1U << 8) | (1U << 7) | (1U << 6) | \
                              (1U << 5) | (1U << 4) | (1U << 3) | (1U << 2))
#define KBD_KEYON_BANK0_MASK (1U << 14)

volatile uint8_t key_matrix[5][11] __attribute__((section(".key_scan_bss"))) = {0};
/* CPU-only live and previous scan matrices share the unused pre-pager gap. */
uint8_t key_matrix_last[5][11] __attribute__((section(".key_scan_bss"))) = {0};

static void release_all_row_lines(void) {
    /* Keep all unselected keypad row lines Hi-Z (input) to prevent push-pull shorts */
    HW_PINCTRL_DOE0_CLR(KBD_ROW_BANK0_MASK);
    HW_PINCTRL_DOE1_CLR(KBD_ROW_BANK1_MASK);
    HW_PINCTRL_DOE2_CLR(KBD_ROW_BANK2_MASK);
}

static void precharge_col_lines(void) {
    /* All row lines MUST be Hi-Z before pulsing columns HIGH.
     * Actively pre-charging columns eliminates slow RC recovery and same-column ghosting
     * (including BANK1_PIN23 which lacks an internal STMP3770 pull-up) without any
     * row-to-row push-pull short hazard when multiple keys are held. */
    HW_PINCTRL_DOUT1_SET(KBD_COL_BANK1_MASK);
    HW_PINCTRL_DOE1_SET(KBD_COL_BANK1_MASK);
    portDelayus(2);
    HW_PINCTRL_DOE1_CLR(KBD_COL_BANK1_MASK);
}

void portKeyboardGPIOInit(void) {
    HW_PINCTRL_CTRL_CLR(BM_PINCTRL_CTRL_CLKGATE);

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

    /* Column pins: inputs with internal pull-ups enabled where supported */
    HW_PINCTRL_DOE1_CLR(KBD_COL_BANK1_MASK);
    HW_PINCTRL_DOUT1_SET(KBD_COL_BANK1_MASK);
    HW_PINCTRL_PULL1_SET(KBD_COL_PULL1_MASK);

    /* Row pins: idle Hi-Z inputs with DOUT pre-cleared to 0 (open-drain style active-low scan) */
    release_all_row_lines();
    HW_PINCTRL_DOUT0_CLR(KBD_ROW_BANK0_MASK);
    HW_PINCTRL_DOUT1_CLR(KBD_ROW_BANK1_MASK);
    HW_PINCTRL_DOUT2_CLR(KBD_ROW_BANK2_MASK);

    /* Key ON: Bank 0 Pin 14 input */
    HW_PINCTRL_DOE0_CLR(KBD_KEYON_BANK0_MASK);
    HW_PINCTRL_DOUT0_SET(KBD_KEYON_BANK0_MASK);

    precharge_col_lines();
}

static void set_row_line(int row_line) {
    /* Always release all row lines to Hi-Z and pre-charge columns before driving one row LOW */
    release_all_row_lines();
    precharge_col_lines();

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

static unsigned int read_col_from_din1(uint32_t din1, int col_line) {
    switch (col_line) {
    case 0:
        return (din1 >> 23) & 1U;
    case 1:
        return (din1 >> 25) & 1U;
    case 2:
        return (din1 >> 27) & 1U;
    case 3:
        return (din1 >> 26) & 1U;
    case 4:
        return (din1 >> 22) & 1U;
    default:
        break;
    }
    return 1U;
}

Keys_t portGetChangedKey(void) {
    for (uint32_t y = 0U; y < 10U; y++) {
        for (uint32_t x = 0U; x < KBD_COLS; x++) {
            uint8_t cur = key_matrix[x][y];
            if (cur != key_matrix_last[x][y]) {
                key_matrix_last[x][y] = cur;
                return (Keys_t)((y << 3) + x);
            }
        }
    }

    uint8_t on_cur = key_matrix[0][10];
    if (on_cur != key_matrix_last[0][10]) {
        key_matrix_last[0][10] = on_cur;
        return (Keys_t)((10U << 3) + 0U);
    }

    return (Keys_t)255;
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

bool portOnKeyPressed(void)
{
    return (HW_PINCTRL_DIN0_RD() & (1U << 14)) != 0U;
}

void portKeyScan(void) {
    /* Fast-idle check: drive all 10 row lines LOW simultaneously (zero push-pull conflict)
     * and test if any column pulls LOW. Skips 9/10 row scans when idle (~27 us vs ~270 us). */
    release_all_row_lines();
    precharge_col_lines();
    HW_PINCTRL_DOE0_SET(KBD_ROW_BANK0_MASK);
    HW_PINCTRL_DOE1_SET(KBD_ROW_BANK1_MASK);
    HW_PINCTRL_DOE2_SET(KBD_ROW_BANK2_MASK);
    portDelayus(25);
    uint32_t idle_din1 = HW_PINCTRL_DIN1_RD();

    if ((idle_din1 & KBD_COL_BANK1_MASK) == KBD_COL_BANK1_MASK) {
        for (int x = 0; x < 5; x++) {
            for (int y = 0; y < 10; y++) {
                key_matrix[x][y] = 0U;
            }
        }
    } else {
        for (int y = 0; y < 10; y++) {
            set_row_line(y);
            portDelayus(25);
            uint32_t din1 = HW_PINCTRL_DIN1_RD();
            for (int x = 0; x < 5; x++) {
                uint8_t pressed = (uint8_t)(!read_col_from_din1(din1, x));
                key_matrix[x][y] = pressed;
            }
        }
    }

    release_all_row_lines();
    precharge_col_lines();

    key_matrix[0][10] = (uint8_t)portOnKeyPressed();
}

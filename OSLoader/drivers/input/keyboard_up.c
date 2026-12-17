#include "keyboard_up.h"
#include "board_up.h"

typedef struct CheckKey_t {
    Keys_t key;
    TaskHandle_t curTask;
} CheckKey_t;

volatile uint32_t g_latest_key_status = 0;

void key_svcInit(void) {
}

void key_register_notify(TaskHandle_t task) {
    (void)task;
}

#define VM_KEY_FIFO_SIZE (32U)
#define VM_KEY_FIFO_MASK (VM_KEY_FIFO_SIZE - 1U)

static volatile uint32_t vm_key_fifo[VM_KEY_FIFO_SIZE];
static volatile uint32_t vm_key_fifo_head = 0U;
static volatile uint32_t vm_key_fifo_tail = 0U;
static volatile bool g_on_combo_active = false;

static void vm_key_fifo_push(uint32_t kval) {
    taskENTER_CRITICAL();
    uint32_t head = vm_key_fifo_head;
    uint32_t next_head = (head + 1U) & VM_KEY_FIFO_MASK;
    if (next_head == vm_key_fifo_tail) {
        /* FIFO full: drop oldest entry and keep newest */
        vm_key_fifo_tail = (vm_key_fifo_tail + 1U) & VM_KEY_FIFO_MASK;
    }
    vm_key_fifo[head] = kval;
    vm_key_fifo_head = next_head;
    taskEXIT_CRITICAL();
}

uint32_t key_vm_fifo_pop(void) {
    uint32_t tail = vm_key_fifo_tail;
    if (tail == vm_key_fifo_head) {
        return 0xFFFFFFFFU;
    }
    uint32_t kval = vm_key_fifo[tail];
    vm_key_fifo_tail = (tail + 1U) & VM_KEY_FIFO_MASK;
    return kval;
}

bool key_vm_is_down(uint32_t key) {
    if (g_on_combo_active || (key > (uint32_t)KEY_ON)) {
        return false;
    }
    return portIsKeyDown((Keys_t)key);
}

int capt_ON_Key(int ck, int cp);

static uint8_t power_chord;
static uint8_t chord_released;

static void key_process_event(uint32_t kval) {
    static int state = 0;
    static int capt_ck = 0;

    uint32_t ck = kval & 0xFFFFU;
    uint32_t cp = (kval >> 16) & 1U;

    switch (state) {
    case 0:
        if (ck == KEY_ON && cp) {
            state = 1;
        }
        g_latest_key_status = kval;
        vm_key_fifo_push(kval);
        break;

    case 1:
        if ((ck == KEY_ON) && !cp) {
            uint32_t on_up = (0U << 16) | (uint32_t)KEY_ON;
            state = 0;
            capt_ck = 0;
            g_latest_key_status = on_up;
            vm_key_fifo_push(on_up);
        } else if (ck != KEY_ON && cp) {
            g_on_combo_active = true;
            state = 2;
            capt_ck = (int)ck;
            if (ck == KEY_F6 || ck == KEY_F3) {
                power_chord = (uint8_t)ck;
                chord_released = 0;
            } else {
                capt_ON_Key(capt_ck, 1);
            }
        }
        break;

    case 2:
        if (cp == 0U) {
            capt_ON_Key(capt_ck, 0);
            capt_ck = 0;
            g_on_combo_active = false;
            state = 0;
        }
        break;

    default:
        state = 0;
        capt_ck = 0;
        g_on_combo_active = false;
        break;
    }
}

void key_task(void) {
    Keys_t k;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10));
        portKeyScan();

        while ((uint32_t)(k = portGetChangedKey()) != 255U) {
            uint8_t press = portIsKeyDown(k) ? 1U : 0U;
            uint32_t kval = ((uint32_t)press << 16) | ((uint32_t)k & 0xFFFFU);
            key_process_event(kval);
        }
        /* ON+F3 is also a manual power-off; don't cut with ON still high.
         * Reboot (ON+F6) must still allow a separate F3 hold for EDB. */
        if (power_chord) {
            if (portOnKeyPressed() || portIsKeyDown((Keys_t)power_chord)) {
                chord_released = 0;
            } else if (++chord_released >= 2U) {
                bool reboot = power_chord == KEY_F6;
                power_chord = 0;
                if (reboot) (void)portBoardResetUser();
                else (void)portBoardPowerOffUser();
            }
        }
    }
}

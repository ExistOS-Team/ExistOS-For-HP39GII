#include "keyboard_up.h"
#include "board_up.h"
#include "llapi_code.h"
#include "regspower.h"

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
/* Startup convention is sampled before the scanner is scheduled, not
 * inferred from asynchronously consumed edges or the much later UI boot. */
static volatile bool boot_bypass_pending;
static volatile bool boot_chord_releasing;
static volatile bool boot_f2_held __attribute__((section(".key_scan_bss")));

bool key_boot_f2_requested(void)
{
    return boot_f2_held;
}

bool key_sample_boot_mode(void)
{
    portKeyScan();
    boot_f2_held = portIsKeyDown(KEY_F2);
    const bool maintenance = portIsKeyDown(KEY_F3);
    const bool bypass = portIsKeyDown(KEY_ON) && portIsKeyDown(KEY_F6);
    if (!maintenance && !bypass) return false;

    portDelayus(10000);
    portKeyScan();
    if (maintenance) return portIsKeyDown(KEY_F3);
    if (!portIsKeyDown(KEY_F3) && portIsKeyDown(KEY_ON) && portIsKeyDown(KEY_F6)) {
        boot_bypass_pending = true;
        boot_chord_releasing = true;
    }
    return false;
}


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
    if (key == LL_KEY_BOOT_RESTORE_BYPASS) {
        bool pending = boot_bypass_pending;
        boot_bypass_pending = false;
        return pending;
    }
    if (boot_chord_releasing && (key == KEY_ON || key == KEY_F6)) return false;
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
            /* The startup chord is consumed until both keys are up.
             * Neither its press nor release may become the reboot chord
             * or an app's ON/F6 shortcut. Re-arm only after processing
             * the final release edges from this same matrix scan. */
            if (!boot_chord_releasing || (k != KEY_ON && k != KEY_F6))
                key_process_event(kval);
        }
        if (boot_chord_releasing && !portIsKeyDown(KEY_ON) && !portIsKeyDown(KEY_F6))
            boot_chord_releasing = false;
        /* ON+F3 is an emergency manual power-off: wait 150 ms clean release
         * and use portBoardPowerOffForce() so FTL sync failure cannot trap it.
         * Reboot (ON+F6) keeps 20 ms release and still allows a separate F3 hold for EDB. */
        if (power_chord) {
            bool reboot = power_chord == KEY_F6;
            uint8_t need = reboot ? 2U : 15U;
            if ((portOnKeyPressed() && HW_POWER_STS.B.PSWITCH) ||
                portIsKeyDown((Keys_t)power_chord)) {
                chord_released = 0;
            } else if (++chord_released >= need) {
                power_chord = 0;
                if (reboot) (void)portBoardResetUser();
                else (void)portBoardPowerOffForce();
            }
        }
    }
}

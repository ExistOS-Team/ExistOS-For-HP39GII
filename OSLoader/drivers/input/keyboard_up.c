#include "keyboard_up.h"

typedef struct CheckKey_t {
    Keys_t key;
    TaskHandle_t curTask;
} CheckKey_t;

volatile uint32_t g_latest_key_status = 0;
static QueueHandle_t KeyCheckList = NULL;

void key_svcInit(void) {
    if (KeyCheckList == NULL) {
        KeyCheckList = xQueueCreate(4, sizeof(TaskHandle_t));
    }
}

void key_register_notify(TaskHandle_t task) {
    if (KeyCheckList == NULL || task == NULL) {
        return;
    }
    (void)xQueueSend(KeyCheckList, &task, 0);
}

QueueHandle_t keyQueue = NULL;

uint32_t ck = 0, cp = 0;
uint32_t key_notify = 0;
int capt_ON_Key(int ck, int cp);

void key_task_capt(void) {
    int state = 0;
    uint32_t kval = 0;
    int capt_ck = 0;

    if (keyQueue == NULL) {
        vTaskSuspend(NULL);
    }

    for (;;) {
        if (xQueueReceive(keyQueue, &kval, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        ck = kval & 0xFFFFU;
        cp = (kval >> 16) & 1U;

        switch (state) {
        case 0:
            if (ck == KEY_ON && cp) {
                state = 1;
            }
            g_latest_key_status = kval;
            break;

        case 1:
            if ((ck == KEY_ON) && !cp) {
                state = 0;
                capt_ck = 0;
                g_latest_key_status = (0U << 16) | (uint32_t)KEY_ON;
            } else if (ck != KEY_ON && cp) {
                state = 2;
                capt_ck = (int)ck;
                capt_ON_Key(capt_ck, 1);
            }
            break;

        case 2:
            if (cp == 0U) {
                capt_ON_Key(capt_ck, 0);
                capt_ck = 0;
                state = 0;
            }
            break;

        default:
            state = 0;
            capt_ck = 0;
            break;
        }
    }
}

void __attribute__((target("arm"))) key_task_capt_arm(void *pvParameters) {
    (void)pvParameters;
    key_task_capt();
}

void key_task(void) {
    Keys_t k;
    uint8_t press = 0;
    BaseType_t capt_created = pdFAIL;

    if (keyQueue == NULL) {
        keyQueue = xQueueCreate(32, sizeof(uint32_t));
    }

    if (keyQueue != NULL) {
        capt_created = xTaskCreate(key_task_capt_arm, "keyCapt", configMINIMAL_STACK_SIZE, NULL, configMAX_PRIORITIES - 2, NULL);
    }

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(20));
        portKeyScan();
        k = portGetChangedKey();
        if ((uint32_t)k == 255U) {
            continue;
        }

        press = portIsKeyDown(k) ? 1U : 0U;
        key_notify = ((uint32_t)press << 16) | ((uint32_t)k & 0xFFFFU);

        if (keyQueue != NULL && capt_created == pdPASS) {
            if (xQueueSend(keyQueue, &key_notify, pdMS_TO_TICKS(50)) != pdTRUE) {
                g_latest_key_status = key_notify;
            }
        } else {
            g_latest_key_status = key_notify;
        }
    }
}

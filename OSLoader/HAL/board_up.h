#ifndef __BOARD_UP_H__
#define __BOARD_UP_H__

#include <stdint.h>
#include <stdbool.h>
#include "FreeRTOS.h"

uint64_t nsToCycles(uint64_t nstime, uint64_t period, uint64_t min) ;

bool driverWaitTrueF(bool (*f)(), TickType_t timeout);
bool driverWaitFalseF(bool (*f)(), TickType_t timeout);

void portBoardInit(void);
void portDelayus(uint32_t us);

void boardInit(void);

typedef enum {
    PWR_PERF_LOW = 0,   /* Conservative low-battery tier: 1300 mV, 144 MHz max */
    PWR_PERF_MID = 1,   /* Balanced battery tier:         1375 mV, 261.82 MHz max */
    PWR_PERF_HIGH = 2,  /* Full performance tier:         1450 mV, 320 MHz max */
} PowerPerfLevel_t;

void portPowerInit(void);
uint32_t portGetBatterVoltage_mv(void);
uint32_t portLRADCConvCh(uint32_t ch, uint32_t samples);
uint32_t portGetPWRSpeed(void);
void portChargeEnable(bool enable);
PowerPerfLevel_t portPowerGetProfile(void);
uint32_t portPowerProfileFrac(PowerPerfLevel_t prof);
uint32_t portPowerGetVdddTargetMv(void);
void portPowerGetBrownoutCounts(uint32_t *vddd, uint32_t *vddio,
                                uint32_t *vdda, uint32_t *batt);
void portPowerCompleteBootWithBattery(uint32_t fresh_batt_mv);
bool portPowerHas5V(void);
bool portPowerOn5VSupply(void);
bool portPowerBatterySupported(void);
typedef enum {
    VBUS_UNKNOWN = 0,
    VBUS_LOW,
    VBUS_PRESENT
} VbusEvidence_t;
VbusEvidence_t portVbusSample(void);
bool portPowerService100ms(void);
bool portPowerUpdateForBattery(uint32_t batt_mv);


uint32_t portBoardGetTime_us(void);
uint32_t portBoardGetTime_ms(void);

bool portPowerFastBootOK(void);
bool portPowerCanOverlapBoot(void);
bool portPowerFastUnlockOK(void);
void portPowerNoteBootLoad(uint32_t loaded_mv);
void portPowerCheckBootDowngrade(uint32_t batt_mv);
bool portPowerNeedsDisplayThrottle(void);
uint32_t board_disable_irqs(void);
void board_restore_irqs(uint32_t saved);
bool board_is_task_ctx(void);
void board_reset_block(volatile uint32_t *ctrl);
bool board_safe_ftl_sync(void);
void portBoardPowerOff(void);
int portBoardPowerOffUser(void);
int portBoardPowerOffClockless(void);
int portBoardPowerOffForce(void);
int portBoardPowerOffMaintenance(void);
void portBoardReset(void);
int portBoardResetUser(void);
void portBoardRTCInit(void);
void portLRADC_init();

void setCPUDivider(uint32_t div);
bool setCPUFracDivider(uint32_t div);
bool setHCLKDivider(uint32_t div);
void portGetCoreFreqDIV(uint32_t *CPU_DIV, uint32_t *CPU_Frac, uint32_t *HCLK_DIV);


void slowDownEnable(int mode);

void stmp_audio_init();
void pcm_play();


#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "board_up.h"
#include "interrupt_up.h"

#include "regsaudioout.h"
#include "regsclkctrl.h"
#include "regsapbx.h"
#include "hw_irq.h"

#include "SystemConfig.h"

#ifdef ENABLE_AUIDIOOUT

#define AUDIOOUT_RESET_TIMEOUT_LOOPS  100000U

struct apb_dma_command_t
{
    struct apb_dma_command_t *next;
    uint32_t cmd;
    void *buffer;
    /* PIO words follow */
};

struct pcm_dma_command_t
{
    struct apb_dma_command_t dma;
    /* padded to cache line size (32 bytes) */
    uint32_t pad[5];
} __attribute__((aligned(32)));

_Static_assert(sizeof(struct apb_dma_command_t) == 12U, "APBX DMA header must be 12 bytes");
_Static_assert(sizeof(struct pcm_dma_command_t) == 32U, "PCM DMA descriptor must be 32 bytes");

typedef enum
{
    PCM_BUF_IDLE = 0,
    PCM_BUF_READY = 1,
    PCM_BUF_PLAYING = 2
} pcm_buf_state_t;

uint32_t pcm_buffer1[4096] __attribute__((aligned(32)));
uint32_t pcm_buffer2[4096] __attribute__((aligned(32)));

static volatile pcm_buf_state_t pcm_buf_state[2] = { PCM_BUF_IDLE, PCM_BUF_IDLE };
static volatile int active_buf = -1;
static volatile bool pcm_playing = false;
static volatile bool audio_inited = false;

static struct pcm_dma_command_t dac_dma __attribute__((aligned(32)));

static inline void pcm_dma_load(int buf_idx)
{
    dac_dma.dma.buffer = (buf_idx == 0) ? (void *)pcm_buffer1 : (void *)pcm_buffer2;
    __asm volatile("" ::: "memory");

    HW_APBX_CHn_NXTCMDAR_WR(1, (reg32_t)&dac_dma);
    HW_APBX_CHn_SEMA_WR(1, BF_APBX_CHn_SEMA_INCREMENT_SEMA(1U));
}

void portDAC_IRQ(uint32_t IRQn)
{
    if (IRQn == HW_IRQ_DAC_ERROR) {
        bool dma_err = (BF_RD(APBX_CTRL1, CH1_ERROR_IRQ) != 0U);

        /* Unconditionally clear both APBX CH1 error and AUDIOOUT FIFO error flags
         * to prevent an infinite interrupt storm. Do not kick DMA from error IRQ. */
        BF_CLR(APBX_CTRL1, CH1_ERROR_IRQ);
        HW_AUDIOOUT_CTRL_CLR(BM_AUDIOOUT_CTRL_FIFO_UNDERFLOW_IRQ |
                             BM_AUDIOOUT_CTRL_FIFO_OVERFLOW_IRQ);

        if (dma_err) {
            if ((active_buf == 0) || (active_buf == 1)) {
                pcm_buf_state[active_buf] = PCM_BUF_IDLE;
                active_buf = -1;
            }
            pcm_playing = false;
        }
        return;
    }

    if (IRQn != HW_IRQ_DAC_DMA) {
        return;
    }

    BF_CLR(APBX_CTRL1, CH1_CMDCMPLT_IRQ);

    /* Release the buffer whose DMA transfer just completed. */
    int completed = active_buf;
    if ((completed == 0) || (completed == 1)) {
        pcm_buf_state[completed] = PCM_BUF_IDLE;
    }

    /* Start the other buffer if it is queued and ready. */
    int next = (completed == 0) ? 1 : 0;
    if (pcm_buf_state[next] == PCM_BUF_READY) {
        pcm_buf_state[next] = PCM_BUF_PLAYING;
        active_buf = next;
        pcm_dma_load(next);
    } else {
        int alt = next ^ 1;
        if (pcm_buf_state[alt] == PCM_BUF_READY) {
            pcm_buf_state[alt] = PCM_BUF_PLAYING;
            active_buf = alt;
            pcm_dma_load(alt);
        } else {
            active_buf = -1;
            pcm_playing = false;
        }
    }
}

bool is_pcm_buffer_idle(void)
{
    return (pcm_buf_state[0] == PCM_BUF_IDLE) || (pcm_buf_state[1] == PCM_BUF_IDLE);
}

void pcm_buffer_load(void *pcmdat)
{
    if (!audio_inited || (pcmdat == NULL)) {
        return;
    }

    int slot = -1;
    if (pcm_buf_state[0] == PCM_BUF_IDLE) {
        slot = 0;
    } else if (pcm_buf_state[1] == PCM_BUF_IDLE) {
        slot = 1;
    } else {
        return;
    }

    if (slot == 0) {
        memcpy(pcm_buffer1, pcmdat, sizeof(pcm_buffer1));
    } else {
        memcpy(pcm_buffer2, pcmdat, sizeof(pcm_buffer2));
    }

    portEnableIRQ(HW_IRQ_DAC_DMA, 0U);
    portEnableIRQ(HW_IRQ_DAC_ERROR, 0U);

    if (!pcm_playing) {
        pcm_buf_state[slot] = PCM_BUF_PLAYING;
        active_buf = slot;
        pcm_playing = true;
        pcm_dma_load(slot);
    } else {
        pcm_buf_state[slot] = PCM_BUF_READY;
    }

    portEnableIRQ(HW_IRQ_DAC_DMA, 1U);
    portEnableIRQ(HW_IRQ_DAC_ERROR, 1U);
}

void stmp_audio_init(void)
{
    uint32_t timeout;

    audio_inited = false;
    pcm_buf_state[0] = PCM_BUF_IDLE;
    pcm_buf_state[1] = PCM_BUF_IDLE;
    active_buf = -1;
    pcm_playing = false;

    BF_CLR(AUDIOOUT_CTRL, SFTRST);
    BF_CLR(AUDIOOUT_CTRL, CLKGATE);

    BF_SET(AUDIOOUT_CTRL, SFTRST);
    timeout = AUDIOOUT_RESET_TIMEOUT_LOOPS;
    while (BF_RD(AUDIOOUT_CTRL, CLKGATE) == 0U) {
        if (--timeout == 0U) {
            break;
        }
    }
    BF_CLR(AUDIOOUT_CTRL, SFTRST);
    BF_CLR(AUDIOOUT_CTRL, CLKGATE);

    BF_CLR(CLKCTRL_XTAL, FILT_CLK24M_GATE);

    /* Enable DAC analog clock and capless headphone reference */
    BF_CLR(AUDIOOUT_ANACLKCTRL, CLKGATE);
    BF_CLR(AUDIOOUT_PWRDN, CAPLESS);

    /* Set word-length to 16-bit */
    BF_SET(AUDIOOUT_CTRL, WORD_LENGTH);

    /* Power up DAC; hold HP to ground to avoid pop during power-up */
    BF_CLR(AUDIOOUT_PWRDN, DAC);
    BF_SET(AUDIOOUT_ANACTRL, HP_HOLD_GND);
    BF_CLR(AUDIOOUT_PWRDN, HEADPHONE);

    /* Set HP mode to Class AB and adjust bias */
    BF_SET(AUDIOOUT_ANACTRL, HP_CLASSAB);
    BF_WR(AUDIOOUT_TEST, HP_I1_ADJ, 1U);
    BF_WR(AUDIOOUT_REFCTRL, BIAS_CTRL, 1U);
    BF_SET(AUDIOOUT_REFCTRL, RAISE_REF);
    BF_SET(AUDIOOUT_REFCTRL, XTAL_BGR_BIAS);

    /* Configure sample rate (22050 Hz) and volume BEFORE starting RUN / unmuting */
    HW_AUDIOOUT_DACSRR_WR(BF_AUDIOOUT_DACSRR_BASEMULT(0x1U) |
                          BF_AUDIOOUT_DACSRR_SRC_HOLD(0x1U) |
                          BF_AUDIOOUT_DACSRR_SRC_INT(0x11U) |
                          BF_AUDIOOUT_DACSRR_SRC_FRAC(0x0037U));

    HW_AUDIOOUT_DACVOLUME_WR(BM_AUDIOOUT_DACVOLUME_MUTE_LEFT |
                             BM_AUDIOOUT_DACVOLUME_MUTE_RIGHT |
                             BF_AUDIOOUT_DACVOLUME_VOLUME_LEFT(0xFFU) |
                             BF_AUDIOOUT_DACVOLUME_VOLUME_RIGHT(0xFFU));

    HW_AUDIOOUT_HPVOL_WR(BM_AUDIOOUT_HPVOL_MUTE |
                         BF_AUDIOOUT_HPVOL_VOL_LEFT(0x31U) |
                         BF_AUDIOOUT_HPVOL_VOL_RIGHT(0x31U));

    /* Set dmawait count to 31 (errata workaround) and start DAC */
    BF_WR(AUDIOOUT_CTRL, DMAWAIT_COUNT, 31U);
    HW_AUDIOOUT_CTRL_CLR(BM_AUDIOOUT_CTRL_FIFO_UNDERFLOW_IRQ |
                         BM_AUDIOOUT_CTRL_FIFO_OVERFLOW_IRQ);
    BF_SET(AUDIOOUT_CTRL, RUN);

    /* Prime pipeline with zero samples while still muted to avoid pop */
    HW_AUDIOOUT_DATA.U = 0U;
    HW_AUDIOOUT_DATA.U = 0U;
    HW_AUDIOOUT_DATA.U = 0U;
    HW_AUDIOOUT_DATA.U = 0U;

    /* Release HP ground hold and unmute DAC and headphone outputs */
    BF_CLR(AUDIOOUT_ANACTRL, HP_HOLD_GND);
    HW_AUDIOOUT_DACVOLUME_CLR(BM_AUDIOOUT_DACVOLUME_MUTE_LEFT |
                              BM_AUDIOOUT_DACVOLUME_MUTE_RIGHT);
    BF_CLR(AUDIOOUT_HPVOL, MUTE);

    /* Clear stale APBX CH1 interrupts and enable CH1 command-complete IRQ */
    BF_CLR(APBX_CTRL1, CH1_CMDCMPLT_IRQ);
    BF_CLR(APBX_CTRL1, CH1_ERROR_IRQ);
    BF_SET(APBX_CTRL1, CH1_CMDCMPLT_IRQ_EN);

    memset(&dac_dma, 0, sizeof(dac_dma));
    dac_dma.dma.next = NULL;
    dac_dma.dma.cmd = BF_APBX_CHn_CMD_XFER_COUNT(sizeof(pcm_buffer1)) |
                      BF_APBX_CHn_CMD_IRQONCMPLT(1U) |
                      BF_APBX_CHn_CMD_SEMAPHORE(1U) |
                      BV_FLD(APBX_CHn_CMD, COMMAND, DMA_READ);

    portEnableIRQ(HW_IRQ_DAC_DMA, 1U);
    portEnableIRQ(HW_IRQ_DAC_ERROR, 1U);

    audio_inited = true;
}

#endif

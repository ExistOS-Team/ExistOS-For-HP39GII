#include "interrupt_up.h"
#include "timer_up.h"

#include "hw_irq.h"
#include "regsicoll.h"
#include "regstimrot.h"

#include "FreeRTOS.h"
#include "task.h"

IRQNumber CurrentIRQNumber;

void usb_dcd_isr(void);

void portMTD_ISR(void);
void portMTD_DMA_ISR(void);
bool portMTD_ECC_ISR(void);

void portDISP_ISR(void);
void port_LRADC_IRQ(uint32_t ch);
void portPowerIRQ(uint32_t nirq);
void portDAC_IRQ(uint32_t IRQn);

void up_isr(void)
{
    CurrentIRQNumber = (IRQNumber)BF_RD(ICOLL_VECTOR, IRQVECTOR);

    switch (CurrentIRQNumber) {
    case HW_IRQ_TIMER0:
        BF_CLRn(TIMROT_TIMCTRLn, 0, IRQ);
        if (xTaskIncrementTick() != pdFALSE) {
            vTaskSwitchContext();
        }
        break;

    case HW_IRQ_USB_CTRL:
        usb_dcd_isr();
        break;

    case HW_IRQ_GPMI:
        portMTD_ISR();
        break;

    case HW_IRQ_GPMI_DMA:
        portMTD_DMA_ISR();
        break;

    case HW_IRQ_ECC8_IRQ:
        (void)portMTD_ECC_ISR();
        break;

    case HW_IRQ_LCDIF_DMA:
    case HW_IRQ_LCDIF_ERROR:
        portDISP_ISR();
        break;

    case HW_IRQ_LRADC_CH0:
        port_LRADC_IRQ(0);
        break;
    case HW_IRQ_LRADC_CH1:
        port_LRADC_IRQ(1);
        break;
    case HW_IRQ_LRADC_CH2:
        port_LRADC_IRQ(2);
        break;
    case HW_IRQ_LRADC_CH3:
        port_LRADC_IRQ(3);
        break;
    case HW_IRQ_LRADC_CH4:
        port_LRADC_IRQ(4);
        break;
    case HW_IRQ_LRADC_CH5:
        port_LRADC_IRQ(5);
        break;
    case HW_IRQ_LRADC_CH6:
        port_LRADC_IRQ(6);
        break;
    case HW_IRQ_LRADC_CH7:
        port_LRADC_IRQ(7);
        break;

    case HW_IRQ_VDD5V:
    case HW_IRQ_VDD5V_DROOP:
    case HW_IRQ_VDD18_BRNOUT:
    case HW_IRQ_VDDD_BRNOUT:
    case HW_IRQ_VDDIO_BRNOUT:
    case HW_IRQ_BATT_BRNOUT:
    case 63:
        portPowerIRQ((uint32_t)CurrentIRQNumber);
        break;

#ifdef ENABLE_AUIDIOOUT
    case HW_IRQ_DAC_DMA:
    case HW_IRQ_DAC_ERROR:
        portDAC_IRQ((uint32_t)CurrentIRQNumber);
        break;
#endif

    default:
        /* Mask unhandled IRQ source in ICOLL to prevent an infinite IRQ storm. */
        if ((CurrentIRQNumber >= 0) && (CurrentIRQNumber <= MAX_IRQ_NUM)) {
            portEnableIRQ((unsigned int)CurrentIRQNumber, 0U);
        }
        break;
    }

    portAckIRQ(CurrentIRQNumber);
}

void IRQInit(void)
{
    portIRQCtrlInit();
}

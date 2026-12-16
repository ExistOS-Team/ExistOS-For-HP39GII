/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2018, hathach (tinyusb.org)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * This file is part of the TinyUSB stack.
 */

#include "tusb_option.h"

#include "device/dcd.h"

#include "regsusbctrl.h"
#include "regsusbphy.h"
#include "regspower.h"
#include "regsclkctrl.h"
#include "regsdigctl.h"

#include "board_up.h"
#include "hw_irq.h"
#include "interrupt_up.h"

//--------------------------------------------------------------------+
// MACRO TYPEDEF CONSTANT ENUM DECLARATION
//--------------------------------------------------------------------+

#ifndef TUP_DCD_ENDPOINT_MAX
#define TUP_DCD_ENDPOINT_MAX 4
#endif

TU_VERIFY_STATIC(TUP_DCD_ENDPOINT_MAX == 4, "STMP3770 has 4 bidirectional endpoints");

// ENDPTCTRL
enum {
  ENDPTCTRL_STALL          = TU_BIT(0),
  ENDPTCTRL_TYPE_MASK      = (3U << 2),
  ENDPTCTRL_TOGGLE_INHIBIT = TU_BIT(5), ///< used for test only
  ENDPTCTRL_TOGGLE_RESET   = TU_BIT(6),
  ENDPTCTRL_ENABLE         = TU_BIT(7)
};

// USBCMD
enum {
  USBCMD_RUN_STOP         = TU_BIT(0),
  USBCMD_RESET            = TU_BIT(1),
  USBCMD_SETUP_TRIPWIRE   = TU_BIT(13),
  USBCMD_ADD_QTD_TRIPWIRE = TU_BIT(14)  ///< This bit is used as a semaphore to ensure the proper addition of a new dTD to an active (primed) endpoint's linked list.
};
// Interrupt Threshold bit 23:16

// USBSTS, USBINTR
enum {
  INTR_USB         = TU_BIT(0),
  INTR_ERROR       = TU_BIT(1),
  INTR_PORT_CHANGE = TU_BIT(2),
  INTR_RESET       = TU_BIT(6),
  INTR_SOF         = TU_BIT(7),
  INTR_SUSPEND     = TU_BIT(8),
  INTR_NAK         = TU_BIT(16)
};

// PORTSC1
#define PORTSC1_PORT_SPEED_POS    26

enum {
  PORTSC1_CURRENT_CONNECT_STATUS = TU_BIT(0),
  PORTSC1_FORCE_PORT_RESUME      = TU_BIT(6),
  PORTSC1_SUSPEND                = TU_BIT(7),
  PORTSC1_PORT_RESET             = TU_BIT(8),
  PORTSC1_FORCE_FULL_SPEED       = TU_BIT(24),
  PORTSC1_PORT_SPEED             = TU_BIT(26) | TU_BIT(27)
};

// OTGSC
enum {
  OTGSC_VBUS_DISCHARGE          = TU_BIT(0),
  OTGSC_VBUS_CHARGE             = TU_BIT(1),
  OTGSC_OTG_TERMINATION         = TU_BIT(3), ///< Must set to 1 when OTG go to device mode
  OTGSC_DATA_PULSING            = TU_BIT(4),
  OTGSC_ID_PULLUP               = TU_BIT(5),
  OTGSC_ID                      = TU_BIT(8), ///< 0 = A device, 1 = B Device
  OTGSC_A_VBUS_VALID            = TU_BIT(9),
  OTGSC_A_SESSION_VALID         = TU_BIT(10),
  OTGSC_B_SESSION_VALID         = TU_BIT(11),
  OTGSC_B_SESSION_END           = TU_BIT(12),
  OTGSC_1MS_TOGGLE              = TU_BIT(13),
  OTGSC_DATA_BUS_PULSING_STATUS = TU_BIT(14),
};

// USBMode
enum {
  USBMODE_CM_DEVICE = 2,
  USBMODE_CM_HOST   = 3,

  USBMODE_SLOM = TU_BIT(3),
  USBMODE_SDIS = TU_BIT(4),

  USBMODE_VBUS_POWER_SELCT = TU_BIT(5), // Enable for LPC18XX/43XX in host mode only
};

#define __I volatile const /*!< defines 'read only' permissions      */
#define __O volatile       /*!< defines 'write only' permissions     */
#define __IO volatile      /*!< defines 'read / write' permissions   */

// Device Registers
typedef struct
{
    //------------- ID + HW Parameter Registers-------------//
    __I uint32_t TU_RESERVED[64];

    //------------- Capability Registers-------------//
    __I uint8_t CAPLENGTH; ///< Capability Registers Length
    __I uint8_t TU_RESERVED[1];
    __I uint16_t HCIVERSION; ///< Host Controller Interface Version

    __I uint32_t HCSPARAMS; ///< Host Controller Structural Parameters
    __I uint32_t HCCPARAMS; ///< Host Controller Capability Parameters
    __I uint32_t TU_RESERVED[5];

    __I uint16_t DCIVERSION; ///< Device Controller Interface Version
    __I uint8_t TU_RESERVED[2];

    __I uint32_t DCCPARAMS; ///< Device Controller Capability Parameters
    __I uint32_t TU_RESERVED[6];

    //------------- Operational Registers -------------//
    __IO uint32_t USBCMD;  ///< USB Command Register
    __IO uint32_t USBSTS;  ///< USB Status Register
    __IO uint32_t USBINTR; ///< Interrupt Enable Register
    __IO uint32_t FRINDEX; ///< USB Frame Index
    __I uint32_t TU_RESERVED;
    __IO uint32_t DEVICEADDR;    ///< Device Address
    __IO uint32_t ENDPTLISTADDR; ///< Endpoint List Address
    __I uint32_t TU_RESERVED;
    __IO uint32_t BURSTSIZE;    ///< Programmable Burst Size
    __IO uint32_t TXFILLTUNING; ///< TX FIFO Fill Tuning
    uint32_t TU_RESERVED[4];
    __IO uint32_t ENDPTNAK;   ///< Endpoint NAK
    __IO uint32_t ENDPTNAKEN; ///< Endpoint NAK Enable
    __I uint32_t TU_RESERVED;
    __IO uint32_t PORTSC1; ///< Port Status & Control
    __I uint32_t TU_RESERVED[7];
    __IO uint32_t OTGSC;          ///< On-The-Go Status & control
    __IO uint32_t USBMODE;        ///< USB Device Mode
    __IO uint32_t ENDPTSETUPSTAT; ///< Endpoint Setup Status
    __IO uint32_t ENDPTPRIME;     ///< Endpoint Prime
    __IO uint32_t ENDPTFLUSH;     ///< Endpoint Flush
    __I uint32_t ENDPTSTAT;       ///< Endpoint Status
    __IO uint32_t ENDPTCOMPLETE;  ///< Endpoint Complete
    __IO uint32_t ENDPTCTRL[TUP_DCD_ENDPOINT_MAX]; ///< Endpoint Control 0 - 3
} dcd_registers_t;

// Queue Transfer Descriptor
typedef struct
{
    // Word 0: Next QTD Pointer
    uint32_t next; ///< Next link pointer This field contains the physical memory address of the next dTD to be processed

    // Word 1: qTD Token
    union {
        struct {
            uint32_t : 3;
            volatile uint32_t xact_err : 1;
            uint32_t : 1;
            volatile uint32_t buffer_err : 1;
            volatile uint32_t halted : 1;
            volatile uint32_t active : 1;
            uint32_t : 2;
            uint32_t iso_mult_override : 2;
            uint32_t : 3;
            uint32_t int_on_complete : 1;
            volatile uint32_t total_bytes : 15;
            uint32_t : 0;
        };
        volatile uint32_t token;
    };

    // Word 2-6: Buffer Page Pointer List
    uint32_t buffer[5];

    //------------- DCD Area -------------//
    uint16_t expected_bytes;
    uint8_t reserved[2];
} dcd_qtd_t;

TU_VERIFY_STATIC(sizeof(dcd_qtd_t) == 32, "size is not correct");

// Queue Head
typedef struct
{
    // Word 0: Capabilities and Characteristics
    uint32_t : 15;
    uint32_t int_on_setup : 1;
    uint32_t max_package_size : 11;
    uint32_t : 2;
    uint32_t zero_length_termination : 1;
    uint32_t iso_mult : 2;
    uint32_t : 0;

    // Word 1: Current qTD Pointer
    volatile uint32_t qtd_addr;

    // Word 2-9: Transfer Overlay
    volatile dcd_qtd_t qtd_overlay;

    // Word 10-11: Setup request (control OUT only)
    volatile tusb_control_request_t setup_request;

    // 16 bytes padding to reach 64-byte alignment
    uint8_t reserved[16];
} dcd_qhd_t;

TU_VERIFY_STATIC(sizeof(dcd_qhd_t) == 64, "size is not correct");

//--------------------------------------------------------------------+
// Variables
//--------------------------------------------------------------------+

typedef struct
{
    dcd_registers_t *regs;  // registers
    const uint32_t irqnum;  // IRQ number
    const uint8_t ep_count; // Max bi-directional Endpoints
} dcd_controller_t;

// Each endpoint with direction (IN/OUT) occupies a queue head
// Therefore QHD_MAX is 2 x max endpoint count
#define QHD_MAX (TUP_DCD_ENDPOINT_MAX * 2)

static const dcd_controller_t _dcd_controller[] =
{
    {.regs = (dcd_registers_t *)REGS_USBCTRL_BASE, .irqnum = VECTOR_IRQ_USB_CTRL, .ep_count = TUP_DCD_ENDPOINT_MAX}
};

#define QTD_NEXT_INVALID 0x01U
#define DCD_SPIN_LIMIT   100000U

typedef struct {
    // Must be at 2K alignment
    dcd_qhd_t qhd[QHD_MAX] TU_ATTR_ALIGNED(64);
    dcd_qtd_t qtd[QHD_MAX] TU_ATTR_ALIGNED(32); // for portability, TinyUSB only queue 1 TD for each Qhd
} dcd_data_t;

static dcd_data_t _dcd_data __attribute__((section(".usb_dcd_bss"), aligned(2048)));
static volatile bool _bus_reset_pending = false;

//--------------------------------------------------------------------+
// HELPER
//--------------------------------------------------------------------+
// index to bit position in register
static inline uint8_t ep_idx2bit(uint8_t ep_idx) {
    return (uint8_t)(ep_idx / 2U + ((ep_idx % 2U) ? 16U : 0U));
}

static inline tusb_speed_t portsc_get_speed(uint32_t portsc) {
    uint32_t speed = (portsc & PORTSC1_PORT_SPEED) >> PORTSC1_PORT_SPEED_POS;
    if (speed > (uint32_t)TUSB_SPEED_HIGH) {
        return TUSB_SPEED_FULL;
    }
    return (tusb_speed_t)speed;
}

static void qtd_init(dcd_qtd_t *p_qtd, void *data_ptr, uint16_t total_bytes) {
    tu_memclr(p_qtd, sizeof(dcd_qtd_t));

    p_qtd->next = QTD_NEXT_INVALID;
    p_qtd->active = 1;
    p_qtd->total_bytes = p_qtd->expected_bytes = total_bytes;

    if (data_ptr != NULL) {
        p_qtd->buffer[0] = (uint32_t)data_ptr;
        for (uint8_t i = 1; i < 5; i++) {
            p_qtd->buffer[i] = tu_align4k(p_qtd->buffer[i - 1]) + 4096U;
        }
    }
}

//--------------------------------------------------------------------+
// Controller API
//--------------------------------------------------------------------+

static void bus_reset(uint8_t rhport) {
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    uint32_t spin;

    // The reset value for all endpoint types is the control endpoint. If one endpoint
    // direction is enabled and the paired endpoint of opposite direction is disabled, then the
    // endpoint type of the unused direction must be changed from the control type to any other
    // type (e.g. bulk). Leaving an un-configured endpoint control will cause undefined behavior
    // for the data PID tracking on the active endpoint.
    for (uint8_t i = 1; i < _dcd_controller[rhport].ep_count; i++) {
        dcd_reg->ENDPTCTRL[i] = (TUSB_XFER_BULK << 2) | (TUSB_XFER_BULK << 18);
    }

    //------------- Clear All Registers -------------//
    dcd_reg->ENDPTNAK = dcd_reg->ENDPTNAK;
    dcd_reg->ENDPTNAKEN = 0;
    dcd_reg->USBSTS = dcd_reg->USBSTS;
    dcd_reg->ENDPTSETUPSTAT = dcd_reg->ENDPTSETUPSTAT;
    dcd_reg->ENDPTCOMPLETE = dcd_reg->ENDPTCOMPLETE;

    dcd_reg->ENDPTPRIME = 0;
    spin = DCD_SPIN_LIMIT;
    while (dcd_reg->ENDPTPRIME && (--spin > 0U)) {
    }
    dcd_reg->ENDPTFLUSH = 0xFFFFFFFFU;
    spin = DCD_SPIN_LIMIT;
    while (dcd_reg->ENDPTFLUSH && (--spin > 0U)) {
    }

    //------------- Queue Head & Queue TD -------------//
    tu_memclr(&_dcd_data, sizeof(dcd_data_t));
    //------------- Set up Control Endpoints (0 OUT, 1 IN) -------------//
    _dcd_data.qhd[0].zero_length_termination = _dcd_data.qhd[1].zero_length_termination = 1;
    _dcd_data.qhd[0].max_package_size = _dcd_data.qhd[1].max_package_size = CFG_TUD_ENDPOINT0_SIZE;
    _dcd_data.qhd[0].qtd_overlay.next = _dcd_data.qhd[1].qtd_overlay.next = QTD_NEXT_INVALID;

    _dcd_data.qhd[0].int_on_setup = 1; // OUT only
}

/*------------------------------------------------------------------*/
/* Device API
 *------------------------------------------------------------------*/

void usb_phy_clkctrl_enable(bool enable) {
    if (enable)
        BF_SET(CLKCTRL_PLLCTRL0, EN_USB_CLKS);
    else
        BF_CLR(CLKCTRL_PLLCTRL0, EN_USB_CLKS);
}

bool usb_phy_clkctrl_is_usb_enabled(void) {
    return BF_RD(CLKCTRL_PLLCTRL0, EN_USB_CLKS);
}

void usb_phy_enable_usb_controller(bool enable) {
    if (enable)
        BF_CLR(DIGCTL_CTRL, USB_CLKGATE);
    else
        BF_SET(DIGCTL_CTRL, USB_CLKGATE);
}

void usb_phy_pwr_enable(bool enable) {
    if (enable) {
        HW_USBPHY_PWD_CLR(0xffffffffU);
    } else {
        HW_USBPHY_PWD_SET(0xffffffffU);
    }
}

bool usb_phy_power_usb_detect(void) {
    return BF_RD(POWER_STS, VDD5V_GT_VDDIO);
}

void usb_phy_enable(bool on) {
    if (on) {
        usb_phy_clkctrl_enable(true);
        BF_CLR(USBPHY_CTRL, SFTRST);
        BF_CLR(USBPHY_CTRL, CLKGATE);
        usb_phy_pwr_enable(true);
        usb_phy_enable_usb_controller(true);
        portDelayus(50);
    } else {
        usb_phy_enable_usb_controller(false);
        usb_phy_pwr_enable(false);
        usb_phy_clkctrl_enable(false);
    }
}

//--------------------------------------------------------------------+
// ISR
//--------------------------------------------------------------------+
void dcd_int_handler(uint8_t rhport) {
    if (rhport >= TU_ARRAY_SIZE(_dcd_controller)) {
        return;
    }

    dcd_registers_t *const dcd_reg = _dcd_controller[rhport].regs;

    uint32_t int_enable = dcd_reg->USBINTR;
    uint32_t int_status = dcd_reg->USBSTS & int_enable;
    dcd_reg->USBSTS = int_status; // Acknowledge handled interrupt

    // disabled interrupt sources
    if (int_status == 0)
        return;

    if (int_status & INTR_RESET) {
        bus_reset(rhport);
        _bus_reset_pending = true;
    }

    if (int_status & INTR_PORT_CHANGE) {
        uint32_t const portsc = dcd_reg->PORTSC1;
        if (!(portsc & PORTSC1_PORT_RESET)) {
            tusb_speed_t speed = portsc_get_speed(portsc);
            if (_bus_reset_pending) {
                _bus_reset_pending = false;
                dcd_event_bus_reset(rhport, speed, true);
            } else if (!(portsc & PORTSC1_SUSPEND)) {
                if ((dcd_reg->DEVICEADDR >> 25) & 0x7FU) {
                    dcd_event_bus_signal(rhport, DCD_EVENT_RESUME, true);
                } else {
                    dcd_event_bus_reset(rhport, speed, true);
                }
            }
        }
    }

    if (_bus_reset_pending && !(dcd_reg->PORTSC1 & PORTSC1_PORT_RESET)) {
        _bus_reset_pending = false;
        dcd_event_bus_reset(rhport, portsc_get_speed(dcd_reg->PORTSC1), true);
    }

    if (int_status & INTR_SUSPEND) {
        if (dcd_reg->PORTSC1 & PORTSC1_SUSPEND) {
            // Note: Host may delay more than 3 ms before and/or after bus reset before doing enumeration.
            if ((dcd_reg->DEVICEADDR >> 25) & 0x7FU) {
                dcd_event_bus_signal(rhport, DCD_EVENT_SUSPEND, true);
            }
        }
    }

    if (int_status & INTR_USB) {
        uint32_t const edpt_complete = dcd_reg->ENDPTCOMPLETE;
        dcd_reg->ENDPTCOMPLETE = edpt_complete; // acknowledge

        if (dcd_reg->ENDPTSETUPSTAT) {
            //------------- Set up Received -------------//
            // ChipIdea setup tripwire mechanism: copy 8-byte setup request atomically
            volatile uint32_t const *setup_src =
                (volatile uint32_t const *)&_dcd_data.qhd[0].setup_request;
            uint32_t setup_words[2];
            uint32_t retries = 16U;

            do {
                dcd_reg->ENDPTSETUPSTAT = dcd_reg->ENDPTSETUPSTAT;
                dcd_reg->USBCMD |= USBCMD_SETUP_TRIPWIRE;
                setup_words[0] = setup_src[0];
                setup_words[1] = setup_src[1];
            } while (!(dcd_reg->USBCMD & USBCMD_SETUP_TRIPWIRE) && (--retries > 0U));

            dcd_reg->USBCMD &= ~USBCMD_SETUP_TRIPWIRE;

            uint8_t setup_packet[8];
            memcpy(setup_packet, setup_words, sizeof(setup_packet));
            dcd_event_setup_received(rhport, setup_packet, true);
        }

        if (edpt_complete) {
            for (uint8_t ep_idx = 0; ep_idx < QHD_MAX; ep_idx++) {
                if (tu_bit_test(edpt_complete, ep_idx2bit(ep_idx))) {
                    // Failed QTD also get ENDPTCOMPLETE set
                    dcd_qtd_t *p_qtd = &_dcd_data.qtd[ep_idx];

                    uint8_t result = p_qtd->halted ? XFER_RESULT_STALLED
                                                   : (p_qtd->xact_err || p_qtd->buffer_err) ? XFER_RESULT_FAILED
                                                                                            : XFER_RESULT_SUCCESS;

                    uint8_t const ep_addr = (uint8_t)((ep_idx / 2U) | ((ep_idx & 0x01U) ? TUSB_DIR_IN_MASK : 0U));
                    dcd_event_xfer_complete(rhport, ep_addr, p_qtd->expected_bytes - p_qtd->total_bytes, result, true);
                }
            }
        }
    }

    if (int_status & INTR_SOF) {
        dcd_event_bus_signal(rhport, DCD_EVENT_SOF, true);
    }

    if (int_status & INTR_NAK) {
    }
    if (int_status & INTR_ERROR)
        TU_ASSERT(false, );
}

void usb_dcd_isr(void) {
    dcd_int_handler(0);
}

// Initialize controller to device mode
void dcd_init(uint8_t rhport) {
    if (rhport >= TU_ARRAY_SIZE(_dcd_controller)) {
        return;
    }

    dcd_int_disable(rhport);

    tu_memclr(&_dcd_data, sizeof(dcd_data_t));
    _bus_reset_pending = false;
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;

    usb_phy_enable(true);

    dcd_reg->USBCMD |= USBCMD_RESET;
    uint32_t spin = DCD_SPIN_LIMIT;
    while ((dcd_reg->USBCMD & USBCMD_RESET) && (--spin > 0U)) {
    }

    // Set mode to device, must be set immediately after reset
    dcd_reg->USBMODE = USBMODE_CM_DEVICE;
    // Do NOT assert OTGSC_VBUS_DISCHARGE while attached as a bus-powered device
    dcd_reg->OTGSC = OTGSC_OTG_TERMINATION;

    dcd_reg->ENDPTLISTADDR = (uint32_t)((uint8_t *)_dcd_data.qhd); // Endpoint List Address has to be 2K alignment

    dcd_reg->USBSTS = dcd_reg->USBSTS;
    dcd_reg->USBINTR = INTR_USB | INTR_ERROR | INTR_PORT_CHANGE | INTR_RESET | INTR_SUSPEND;

    dcd_reg->USBCMD &= ~0x00FF0000U;     // Interrupt Threshold Interval = 0
    dcd_reg->USBCMD |= USBCMD_RUN_STOP;  // Connect

    dcd_int_enable(rhport);
}

// Enable device interrupt
void dcd_int_enable(uint8_t rhport) {
    (void)rhport;
    portEnableIRQ(HW_IRQ_USB_CTRL, true);
}

// Disable device interrupt
void dcd_int_disable(uint8_t rhport) {
    (void)rhport;
    portEnableIRQ(HW_IRQ_USB_CTRL, false);
}

// Receive Set Address request, mcu port must also include status IN response
void dcd_set_address(uint8_t rhport, uint8_t dev_addr) {
    if (rhport >= TU_ARRAY_SIZE(_dcd_controller)) {
        return;
    }

    dcd_edpt_xfer(rhport, tu_edpt_addr(0, TUSB_DIR_IN), NULL, 0);

    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    dcd_reg->DEVICEADDR = ((uint32_t)dev_addr << 25) | TU_BIT(24);
}

// Wake up host
void dcd_remote_wakeup(uint8_t rhport) {
    (void)rhport;
}

// Connect by enabling internal pull-up resistor on D+/D-
void dcd_connect(uint8_t rhport) {
    if (rhport >= TU_ARRAY_SIZE(_dcd_controller)) {
        return;
    }
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    dcd_reg->USBCMD |= USBCMD_RUN_STOP;
}

// Disconnect by disabling internal pull-up resistor on D+/D-
void dcd_disconnect(uint8_t rhport) {
    if (rhport >= TU_ARRAY_SIZE(_dcd_controller)) {
        return;
    }
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    dcd_reg->USBCMD &= ~USBCMD_RUN_STOP;
}

void dcd_sof_enable(uint8_t rhport, bool en) {
    (void)rhport;
    (void)en;
}

//--------------------------------------------------------------------+
// Endpoint API
//--------------------------------------------------------------------+
void dcd_edpt_close_all(uint8_t rhport) {
    if (rhport >= TU_ARRAY_SIZE(_dcd_controller)) {
        return;
    }

    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    uint8_t const ep_count = _dcd_controller[rhport].ep_count;

    dcd_int_disable(rhport);

    uint32_t ep_mask = 0;
    for (uint8_t epnum = 1; epnum < ep_count; epnum++) {
        dcd_reg->ENDPTCTRL[epnum] = (TUSB_XFER_BULK << 2) | (TUSB_XFER_BULK << 18);
        ep_mask |= TU_BIT(epnum) | TU_BIT(epnum + 16U);
    }

    dcd_reg->ENDPTFLUSH = ep_mask;
    uint32_t spin = DCD_SPIN_LIMIT;
    while ((dcd_reg->ENDPTFLUSH & ep_mask) && (--spin > 0U)) {
    }
    dcd_reg->ENDPTCOMPLETE = ep_mask;

    for (uint8_t ep_idx = 2; ep_idx < QHD_MAX; ep_idx++) {
        tu_memclr(&_dcd_data.qhd[ep_idx], sizeof(dcd_qhd_t));
        _dcd_data.qhd[ep_idx].qtd_overlay.next = QTD_NEXT_INVALID;
        tu_memclr(&_dcd_data.qtd[ep_idx], sizeof(dcd_qtd_t));
        _dcd_data.qtd[ep_idx].next = QTD_NEXT_INVALID;
    }

    dcd_int_enable(rhport);
}

// Configure endpoint's registers according to descriptor
bool dcd_edpt_open(uint8_t rhport, tusb_desc_endpoint_t const *p_endpoint_desc) {
    if (rhport >= TU_ARRAY_SIZE(_dcd_controller) || p_endpoint_desc == NULL) {
        return false;
    }

    // TODO not support ISO yet
    TU_VERIFY(p_endpoint_desc->bmAttributes.xfer != TUSB_XFER_ISOCHRONOUS);

    uint8_t const epnum = tu_edpt_number(p_endpoint_desc->bEndpointAddress);
    uint8_t const dir = tu_edpt_dir(p_endpoint_desc->bEndpointAddress);

    // Must not exceed max endpoint number
    if (epnum >= _dcd_controller[rhport].ep_count) {
        return false;
    }
    uint8_t const ep_idx = (uint8_t)(2U * epnum + dir);

    dcd_int_disable(rhport);

    //------------- Prepare Queue Head -------------//
    dcd_qhd_t *p_qhd = &_dcd_data.qhd[ep_idx];
    tu_memclr(p_qhd, sizeof(dcd_qhd_t));

    p_qhd->zero_length_termination = 1;
    p_qhd->max_package_size = p_endpoint_desc->wMaxPacketSize.size;
    p_qhd->qtd_overlay.next = QTD_NEXT_INVALID;

    // Clear old TXTYPE/RXTYPE/STALL/TOGGLE_INHIBIT before enabling endpoint
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    uint32_t const shift = dir ? 16U : 0U;
    uint32_t const clear_mask = (ENDPTCTRL_STALL | ENDPTCTRL_TYPE_MASK | ENDPTCTRL_TOGGLE_INHIBIT) << shift;
    uint32_t const set_val = (((uint32_t)p_endpoint_desc->bmAttributes.xfer << 2) |
                              ENDPTCTRL_ENABLE | ENDPTCTRL_TOGGLE_RESET) << shift;
    uint32_t epctrl = dcd_reg->ENDPTCTRL[epnum];
    epctrl &= ~clear_mask;
    epctrl |= set_val;
    dcd_reg->ENDPTCTRL[epnum] = epctrl;

    dcd_int_enable(rhport);

    return true;
}

// Submit a transfer, When complete dcd_event_xfer_complete() is invoked to notify the stack
bool dcd_edpt_xfer(uint8_t rhport, uint8_t ep_addr, uint8_t *buffer, uint16_t total_bytes) {
    if (rhport >= TU_ARRAY_SIZE(_dcd_controller)) {
        return false;
    }

    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    uint8_t const epnum = tu_edpt_number(ep_addr);
    uint8_t const dir = tu_edpt_dir(ep_addr);
    if (epnum >= _dcd_controller[rhport].ep_count) {
        return false;
    }
    uint8_t const ep_idx = (uint8_t)(2U * epnum + dir);

    if (epnum == 0U) {
        // Wait with bounded timeout until ENDPTSETUPSTAT clears before priming EP0 data/status
        uint32_t start_us = portBoardGetTime_us();
        uint32_t spin = DCD_SPIN_LIMIT;
        while (dcd_reg->ENDPTSETUPSTAT & TU_BIT(0)) {
            if (((uint32_t)(portBoardGetTime_us() - start_us) > 5000U) || (--spin == 0U)) {
                return false;
            }
        }
    }

    dcd_int_disable(rhport);

    if ((epnum == 0U) && (dcd_reg->ENDPTSETUPSTAT & TU_BIT(0))) {
        dcd_int_enable(rhport);
        return false;
    }

    dcd_qhd_t *p_qhd = &_dcd_data.qhd[ep_idx];
    dcd_qtd_t *p_qtd = &_dcd_data.qtd[ep_idx];

    //------------- Prepare qtd -------------//
    qtd_init(p_qtd, buffer, total_bytes);
    p_qtd->int_on_complete = 1;

    // Clear stale overlay status/token bits (active, halted, errors, total_bytes) before priming
    p_qhd->qtd_overlay.token = 0;
    p_qhd->qtd_overlay.next = (uint32_t)((uint8_t *)p_qtd); // link qtd to qhd

    __asm volatile("" ::: "memory");
    // start transfer
    dcd_reg->ENDPTPRIME = TU_BIT(ep_idx2bit(ep_idx));

    dcd_int_enable(rhport);

    return true;
}

// Stall endpoint
void dcd_edpt_stall(uint8_t rhport, uint8_t ep_addr) {
    if (rhport >= TU_ARRAY_SIZE(_dcd_controller)) {
        return;
    }

    uint8_t const epnum = tu_edpt_number(ep_addr);
    uint8_t const dir = tu_edpt_dir(ep_addr);
    if (epnum >= _dcd_controller[rhport].ep_count) {
        return;
    }

    dcd_int_disable(rhport);
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    dcd_reg->ENDPTCTRL[epnum] |= ENDPTCTRL_STALL << (dir ? 16U : 0U);
    dcd_int_enable(rhport);
}

// clear stall, data toggle is also reset to DATA0
void dcd_edpt_clear_stall(uint8_t rhport, uint8_t ep_addr) {
    if (rhport >= TU_ARRAY_SIZE(_dcd_controller)) {
        return;
    }

    uint8_t const epnum = tu_edpt_number(ep_addr);
    uint8_t const dir = tu_edpt_dir(ep_addr);
    if (epnum >= _dcd_controller[rhport].ep_count) {
        return;
    }

    // data toggle also need to be reset
    dcd_int_disable(rhport);
    dcd_registers_t *dcd_reg = _dcd_controller[rhport].regs;
    dcd_reg->ENDPTCTRL[epnum] |= ENDPTCTRL_TOGGLE_RESET << (dir ? 16U : 0U);
    dcd_reg->ENDPTCTRL[epnum] &= ~(ENDPTCTRL_STALL << (dir ? 16U : 0U));
    dcd_int_enable(rhport);
}

/* Copyright 2023 NXP */
/* License: BSD 3-clause
   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions are met:
    1. Redistributions of source code must retain the above copyright
       notice, this list of conditions and the following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright
       notice, this list of conditions and the following disclaimer in the
       documentation and/or other materials provided with the distribution.
    3. Neither the name of the copyright holder nor the
       names of its contributors may be used to endorse or promote products
       derived from this software without specific prior written permission.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
   AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
   IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
   ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
   LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
   CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
   SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
   INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
   CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
   ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
   POSSIBILITY OF SUCH DAMAGE.
*/

/*
 * main implementation: use this 'C' sample to create your own application
 *
 */
#include "S32K144.h"
#include "clocks_and_modes.h"
#include "adc.h"
#include "i2c.h"

#if defined(__ghs__)
#define __INTERRUPT_SVC __interrupt
#define __NO_RETURN _Pragma("ghs nowarning 111")
#elif defined(__ICCARM__)
#define __INTERRUPT_SVC __svc
#define __NO_RETURN _Pragma("diag_suppress=Pe111")
#elif defined(__GNUC__)
#define __INTERRUPT_SVC __attribute__((interrupt("SVC")))
#define __NO_RETURN
#else
#define __INTERRUPT_SVC
#define __NO_RETURN
#endif

int lpit0_ch0_flag_counter = 0;


typedef struct
{
    uint16_t adc_average;
    uint16_t count_value;
} Framedata_t;

Framedata_t frame_data;

typedef struct
{
    __IO uint32_t ISER[8]; /**< Interrupt Set Enable Register */
    uint32_t RESERVED0[24];
    __IO uint32_t ICER[8]; /**< Interrupt Clear Enable Register */
    uint32_t RESERVED1[24];
    __IO uint32_t ISPR[8]; /**< Interrupt Set Pending Register */
    uint32_t RESERVED2[24];
    __IO uint32_t ICPR[8]; /**< Interrupt Clear Pending Register */
    uint32_t RESERVED3[24];
    __IO uint32_t IABR[8]; /**< Interrupt Active bit Register */
    uint32_t RESERVED4[56];
    __IO uint8_t IP[240]; /**< Interrupt Priority Register (8Bit wide) */
    uint32_t RESERVED5[644];
    __O uint32_t STIR; /**< Software Trigger Interrupt Register */
} S32_NVIC_Type;

/* NVIC structure for Cortex-M4: Base address 0xE000E100 */
#define S32_NVIC_BASE (0xE000E100u)
#define S32_NVIC ((S32_NVIC_Type *)S32_NVIC_BASE)

void GPIO_init(void)
{
    /* Enable clock for PORTB */
    IP_PCC->PCCn[PCC_PORTB_INDEX] |= PCC_PCCn_CGC_MASK;
    
    /* Configure PTB0 as GPIO output (pin_1 for ADC timing) */
    IP_PORTB->PCR[0] = PORT_PCR_MUX(1); /* MUX=1: GPIO */
    IP_PTB->PDDR |= (1U << 0);          /* Set as output */
    IP_PTB->PCOR = (1U << 0);           /* Initial state: LOW */
    
    /* Configure PTB1 as GPIO output (pin_2 for I2C timing) */
    IP_PORTB->PCR[1] = PORT_PCR_MUX(1); /* MUX=1: GPIO */
    IP_PTB->PDDR |= (1U << 1);          /* Set as output */
    IP_PTB->PCOR = (1U << 1);           /* Initial state: LOW */
}

void NVIC_init_IRQs(void)
{
    /* IRQ48-LPIT0 ch0: Clear any pending IRQ */
    S32_NVIC->ICPR[1] = 1U << (48U % 32U);

    /* IRQ48-LPIT0 ch0: Enable IRQ */
    S32_NVIC->ISER[1] = 1U << (48U % 32U);

    /* Set priority to 10 (shift left by 4 because only upper 4 bits are used) */
    S32_NVIC->IP[48] = (10U << 4U);
}

void LPIT0_init(void)
{
    /* Clock Source: SPLL2_DIV2 = 160MHz / 4 = 40MHz */
    IP_PCC->PCCn[PCC_LPIT_INDEX] = PCC_PCCn_PCS(6);    /* Clock Src = 6 (SPLL2_DIV2_CLK = 40MHz)*/
    IP_PCC->PCCn[PCC_LPIT_INDEX] |= PCC_PCCn_CGC_MASK; /* Enable clk to LPIT0 regs */
    IP_LPIT0->MCR = 0x00000001;                        /* DBG_EN-0: Timer chans stop in Debug mode */
    /* DOZE_EN=0: Timer chans are stopped in DOZE mode */
    /* SW_RST=0: SW reset does not reset timer chans, regs */
    /* M_CEN=1: enable module clk (allow writing other LPIT0 regs) */
    IP_LPIT0->MIER = 0x00000001;     /* TIE0=1: Timer Interrupt Enabled for Chan 0 */
    
    /* Timeout period: 100ms
     * Clock = 40MHz, Period = 100ms = 0.1s
     * TVAL = 0.1s * 40,000,000 Hz = 4,000,000 clocks */
    IP_LPIT0->TMR[0].TVAL = 4000000; /* Chan 0 Timeout: 100ms @ 40MHz */
    IP_LPIT0->TMR[0].TCTRL = 0x00000001;
    /* CHAIN=0: channel chaining is disabled */
    /* MODE=0: 32 periodic counter mode */
    /* TSOT=0: Timer decrements immediately based on restart */
    /* TSOI=0: Timer does not stop after timeout */
    /* TROT=0 Timer will not reload on trigger */
    /* TRG_SRC=0: External trigger source */
}

void LPIT0_Ch0_IRQHandler(void)
{
    uint32_t dummy;
    
    IP_LPIT0->MSR |= LPIT_MSR_TIF0_MASK; /* Clear LPIT0 timer flag 0 */
    dummy = IP_LPIT0->MSR;               /* Read-after-write to ensure flag clears before ISR exit */
    (void)dummy;                         /* Suppress unused variable warning */
    
    lpit0_ch0_flag_counter++;            /* Increment LPIT0 timeout counter */

    /* Toggle pin_1 HIGH - Start ADC processing */
    IP_PTB->PSOR = (1U << 0);
    
    uint32_t sum = 0;
    for (int i = 0; i < 8; i++)
    {
        convertAdcChan(29);
        uint32_t timeout = 10000;
        while (adc_complete() == 0 && timeout > 0)
        {
            timeout--;
        };
        if (timeout > 0) {
            sum += read_adc_chx();
        }
    }

    frame_data.adc_average = (uint16_t)(sum / 8);
    frame_data.count_value = (uint16_t)lpit0_ch0_flag_counter;

    /* Toggle pin_1 LOW - ADC processing done */
    IP_PTB->PCOR = (1U << 0);

    /* Kiểm tra và xóa lỗi I2C trước khi gửi */
    if (IP_LPI2C0->MSR & (LPI2C_MSR_NDF_MASK | LPI2C_MSR_ALF_MASK | LPI2C_MSR_FEF_MASK)) {
        IP_LPI2C0->MSR = LPI2C_MSR_NDF_MASK | LPI2C_MSR_ALF_MASK | LPI2C_MSR_FEF_MASK | LPI2C_MSR_EPF_MASK;
        IP_LPI2C0->MCR |= LPI2C_MCR_RRF_MASK | LPI2C_MCR_RTF_MASK; /* Reset FIFO */
    }
    
    /* Toggle pin_2 HIGH - Start I2C transmission */
    IP_PTB->PSOR = (1U << 1);
    
    LPI2C0_SendFrame(0x32, (uint8_t *)&frame_data, (uint8_t)sizeof(frame_data));
    
    /* Toggle pin_2 LOW - I2C transmission done */
    IP_PTB->PCOR = (1U << 1);
}

int main(void)
{
    /* Initialize clocks and modes */
    SOSC_init_8MHz();           /* Initialize System Oscillator 8 MHz */
    SPLL_init_160MHz();         /* Initialize SPLL to 160 MHz */
    NormalRUNmode_80MHz();      /* Switch to Normal RUN mode: Core 80 MHz, Bus 40 MHz */

    /* Initialize peripherals */
    GPIO_init();                /* Initialize GPIO pins for timing measurement */
    ADC_init();                 /* Initialize ADC */
    LPI2C0_Init();              /* Initialize LPI2C0 with SIRCDIV2 clock source */
    LPIT0_init();               /* Initialize LPIT0 timer */
    NVIC_init_IRQs();           /* Enable LPIT0 interrupt in NVIC */

    /* Main loop */
    for (;;)
    {
        /* All work is done in interrupt handler */
    }

    return 0;
}

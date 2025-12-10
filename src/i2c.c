#include "S32K144.h"
#include "i2c.h"

void LPI2C0_Init(void)
{
    /* -----------------------------------------------------------------
       Bước 0: Cấu hình SIRC (Slow IRC) và SIRCDIV2
       ----------------------------------------------------------------- */
    // SIRC thường được enable mặc định khi reset, nhưng ta cấu hình lại để chắc chắn
    
    // Đảm bảo SIRCCSR không bị lock
    while (IP_SCG->SIRCCSR & SCG_SIRCCSR_LK_MASK);
    
    // Cấu hình SIRC Range: RANGE=1 cho High Range (8 MHz)
    // RANGE=0: Low Range (2 MHz), RANGE=1: High Range (8 MHz)
    IP_SCG->SIRCCFG = SCG_SIRCCFG_RANGE(1);
    
    // Cấu hình SIRCDIV: SIRCDIV2 = divide by 1 (để có 8 MHz)
    // SIRCDIV2[10:8] = 001 (divide by 1)
    // SIRCDIV1[2:0] = 001 (divide by 1) - optional, có thể dùng cho module khác
    IP_SCG->SIRCDIV = SCG_SIRCDIV_SIRCDIV2(1) | SCG_SIRCDIV_SIRCDIV1(1);
    
    // Enable SIRC
    // SIRCEN=1: Enable SIRC
    // SIRCLPEN=1: SIRC enabled in VLP modes
    // SIRCSTEN=1: SIRC enabled in Stop modes (optional, tùy yêu cầu)
    IP_SCG->SIRCCSR = SCG_SIRCCSR_SIRCEN(1) | SCG_SIRCCSR_SIRCLPEN(1);
    
    // Chờ SIRC Valid
    while (!(IP_SCG->SIRCCSR & SCG_SIRCCSR_SIRCVLD_MASK));
    
    /* -----------------------------------------------------------------
       Bước 1: Cấu hình Clock cho Peripherals (PCC)
       ----------------------------------------------------------------- */
    // 1. Cấp clock cho Port A (Nơi chứa chân I2C: PTA2-SDA, PTA3-SCL)
    IP_PCC->PCCn[PCC_PORTA_INDEX] |= PCC_PCCn_CGC_MASK;

    // 2. Cấp clock cho LPI2C0
    // Chọn nguồn clock: SIRCDIV2 (8 MHz) -> PCS = 0b010 (2)
    // Enable Clock -> CGC = 1
    IP_PCC->PCCn[PCC_LPI2C0_INDEX] &= ~PCC_PCCn_CGC_MASK; // Disable trước khi đổi nguồn
    IP_PCC->PCCn[PCC_LPI2C0_INDEX] |= PCC_PCCn_PCS(2) | PCC_PCCn_CGC_MASK;

    /* -----------------------------------------------------------------
       Bước 2: Cấu hình GPIO (PORT) - PTA2 (SDA), PTA3 (SCL)
       ----------------------------------------------------------------- */
    // MUX = 3 (LPI2C0_SDA/SCL), PE=1, PS=1 (Pull-up enabled)
    IP_PORTA->PCR[2] |= PORT_PCR_MUX(3) | PORT_PCR_PE_MASK | PORT_PCR_PS_MASK;
    IP_PORTA->PCR[3] |= PORT_PCR_MUX(3) | PORT_PCR_PE_MASK | PORT_PCR_PS_MASK;

    /* -----------------------------------------------------------------
       Bước 3: Cấu hình LPI2C Module
       ----------------------------------------------------------------- */
    // 1. Reset và Disable module trước khi cấu hình
    IP_LPI2C0->MCR = LPI2C_MCR_RST_MASK;
    IP_LPI2C0->MCR = 0x00000000;

    // 2. Cấu hình Prescaler (MCFGR1)
    // PRESCALE = 0 (Divide by 1)
    IP_LPI2C0->MCFGR1 = LPI2C_MCFGR1_PRESCALE(0);

    // 3. Tính toán Baud Rate (MCCR0) cho 100kHz
    // Input Clock = 8 MHz.
    // BaudRate = 8MHz / (1 * (CLKLO + CLKHI + 2)) = 100kHz
    // => CLKLO + CLKHI + 2 = 80 => CLKLO + CLKHI = 78
    // Chọn CLKLO = 40, CLKHI = 38 (Low period thường dài hơn chút)
    // DATAVD (Data Valid Delay) và SETHOLD (Setup Hold) cũng cần thiết lập.

    IP_LPI2C0->MCCR0 = LPI2C_MCCR0_CLKLO(40) |
                       LPI2C_MCCR0_CLKHI(38) |
                       LPI2C_MCCR0_DATAVD(20) | // Data valid delay
                       LPI2C_MCCR0_SETHOLD(20); // Setup hold delay

    // 4. Bật Module Master (MEN = 1)
    IP_LPI2C0->MCR |= LPI2C_MCR_MEN_MASK;
}

void LPI2C0_SendFrame(uint8_t slaveAddr, uint8_t *data, uint8_t length) {
    int i;
    uint32_t timeout;
    
    /* Kiểm tra lỗi I2C trước khi gửi */
    if (IP_LPI2C0->MSR & (LPI2C_MSR_NDF_MASK | LPI2C_MSR_ALF_MASK | LPI2C_MSR_FEF_MASK)) {
        IP_LPI2C0->MSR = LPI2C_MSR_NDF_MASK | LPI2C_MSR_ALF_MASK | LPI2C_MSR_FEF_MASK | LPI2C_MSR_EPF_MASK;
        IP_LPI2C0->MCR |= LPI2C_MCR_RRF_MASK | LPI2C_MCR_RTF_MASK;
    }
    
    /* -------------------------------------------
       Bước 1: Gửi Lệnh START + Địa chỉ Slave
       ------------------------------------------- */
    // Chờ cho đến khi Transmit FIFO không đầy (TDF = 1) với timeout
    timeout = 100000;
    while ((IP_LPI2C0->MSR & LPI2C_MSR_TDF_MASK) == 0 && timeout > 0) {
        timeout--;
        if (IP_LPI2C0->MSR & (LPI2C_MSR_NDF_MASK | LPI2C_MSR_ALF_MASK)) {
            return; // Thoát nếu có lỗi
        }
    }
    if (timeout == 0) return; // Timeout - thoát
    
    // CMD = 0x04 (Generate START & Transmit), Data = Slave Addr << 1 (Write)
    IP_LPI2C0->MTDR = LPI2C_MTDR_CMD(0x04) | LPI2C_MTDR_DATA(slaveAddr << 1);

    /* -------------------------------------------
       Bước 2: Gửi từng Byte dữ liệu trong Struct
       ------------------------------------------- */
    for (i = 0; i < length; i++) {
        // Chờ FIFO có chỗ trống với timeout
        timeout = 100000;
        while ((IP_LPI2C0->MSR & LPI2C_MSR_TDF_MASK) == 0 && timeout > 0) {
            timeout--;
            if (IP_LPI2C0->MSR & (LPI2C_MSR_NDF_MASK | LPI2C_MSR_ALF_MASK)) {
                goto send_stop; // Gửi STOP và thoát nếu có lỗi
            }
        }
        if (timeout == 0) goto send_stop; // Timeout - gửi STOP và thoát
        
        // CMD = 0x00 (Transmit Data), Data = byte thứ i
        IP_LPI2C0->MTDR = LPI2C_MTDR_CMD(0x00) | LPI2C_MTDR_DATA(data[i]);
    }

send_stop:
    /* -------------------------------------------
       Bước 3: Gửi Lệnh STOP
       ------------------------------------------- */
    // Chờ FIFO có chỗ trống với timeout
    timeout = 100000;
    while ((IP_LPI2C0->MSR & LPI2C_MSR_TDF_MASK) == 0 && timeout > 0) {
        timeout--;
    }
    
    // CMD = 0x02 (Generate STOP)
    IP_LPI2C0->MTDR = LPI2C_MTDR_CMD(0x02);
    
    // Chờ STOP hoàn tất
    timeout = 100000;
    while ((IP_LPI2C0->MSR & LPI2C_MSR_SDF_MASK) == 0 && timeout > 0) {
        timeout--;
    }
    
    // Xóa flag STOP
    IP_LPI2C0->MSR = LPI2C_MSR_SDF_MASK;
}
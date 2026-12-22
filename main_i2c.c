/* main_i2c.c - bare-metal Cortex-M4 SCB-style I2C test for Renode
 *
 * Same platform as main.c (hello.repl). main_irq.c proved a peripheral
 * interrupt; main_tick.c proved the core-internal exception. This firmware
 * proves the third bring-up fundamental: driving a serial peripheral with
 * MCAL-style register code - an I2C master talking to the mock
 * deserializer slave at 0x40 behind the SCB front-end.
 *
 * The registers are Infineon SCB (Serial Communications Block) - the
 * IP shared by PSoC 6 and Traveo II (CYT3DL): offsets and bit positions
 * below are taken from Infineon's cyip_scb.h, not invented. Renode has no
 * SCB model (it ships none of Infineon's IP), so the platform defines the
 * SCB front-end as a memory region whose semantics live in Python hooks
 * (scb_i2c_model.py, installed by hello_i2c.resc) - the same "mock a
 * missing block" pattern Renode's own Tegra2 platform uses. The register
 * code below would port to real CYT3DL by changing SCB0_BASE alone.
 *
 *   I0  init + readback: CTRL = MODE(I2C)|ENABLED, I2C_CTRL = MASTER_MODE,
 *       both FIFOs empty, INTR_M clear
 *   I1  master WRITE: reg address 0x0A, payload 55 AA to the deserializer
 *       at 0x40 - bytes drain to the slave at M_STOP (Renode's I2C
 *       abstraction, same as its own STM32F1_I2C model)
 *   I2  master READ: 3 bytes (0x11 0x22 0x33 - hello_i2c.resc primes the
 *       mock slave before reset), then M_NACK|M_STOP like a PDL driver
 *   I3  NACK path: address 0x41 has no slave attached -> INTR_M.I2C_NACK
 *   I4  interactive: prime the mock from the Monitor
 *         (machine-0) prime 0x77
 *       and the next read of the loop returns your byte - the exact
 *       seat where the MAX96754 model will sit later
 *
 * Polled on purpose (no SCB interrupt line is wired to the NVIC yet -
 * the hook-based model cannot raise one; SCB drivers support polling and
 * a real MCAL would just as happily sit on INTR_M_MASKED).
 */

#define UART0_BASE  0x40000000UL
#define UART_DR     (*(volatile unsigned long *)(UART0_BASE + 0x000))
#define UART_FR     (*(volatile unsigned long *)(UART0_BASE + 0x018))
#define UART_IBRD   (*(volatile unsigned long *)(UART0_BASE + 0x024))
#define UART_FBRD   (*(volatile unsigned long *)(UART0_BASE + 0x028))
#define UART_LCRH   (*(volatile unsigned long *)(UART0_BASE + 0x02C))
#define UART_CR     (*(volatile unsigned long *)(UART0_BASE + 0x030))

#define FR_TXFF     (1UL << 5)
#define CR_UARTEN   (1UL << 0)
#define CR_TXE      (1UL << 8)
#define LCRH_WLEN8  (3UL << 5)

/* ------------------------------------------------------------------ */
/* Infineon SCB register map (cyip_scb.h - SCB IP of PSoC 6 / Traveo II).
 * On a real CYT3DL only this base address changes (SCB0 there sits in the
 * 0x40200000-class peripheral space; the offsets and bit fields stand). */
/* ------------------------------------------------------------------ */
#define SCB0_BASE       0x40020000UL

#define SCB_CTRL            (*(volatile unsigned long *)(SCB0_BASE + 0x000))
#define SCB_I2C_CTRL        (*(volatile unsigned long *)(SCB0_BASE + 0x060))
#define SCB_I2C_STATUS      (*(volatile unsigned long *)(SCB0_BASE + 0x064))
#define SCB_I2C_M_CMD       (*(volatile unsigned long *)(SCB0_BASE + 0x068))
#define SCB_TX_FIFO_CTRL    (*(volatile unsigned long *)(SCB0_BASE + 0x204))
#define SCB_TX_FIFO_STATUS  (*(volatile unsigned long *)(SCB0_BASE + 0x208))
#define SCB_TX_FIFO_WR      (*(volatile unsigned long *)(SCB0_BASE + 0x240))
#define SCB_RX_FIFO_CTRL    (*(volatile unsigned long *)(SCB0_BASE + 0x304))
#define SCB_RX_FIFO_STATUS  (*(volatile unsigned long *)(SCB0_BASE + 0x308))
#define SCB_RX_FIFO_RD      (*(volatile unsigned long *)(SCB0_BASE + 0x340))
#define SCB_INTR_M          (*(volatile unsigned long *)(SCB0_BASE + 0xF00))

#define SCB_CTRL_ENABLED    (1UL << 31)
#define SCB_CTRL_MODE       (3UL << 24)
#define SCB_CTRL_MODE_I2C   (1UL << 24)
#define SCB_I2C_CTRL_MASTER_MODE (1UL << 31)

#define I2C_STATUS_BUS_BUSY (1UL << 0)
#define I2C_STATUS_M_READ   (1UL << 5)

#define M_START     (1UL << 0)
#define M_ACK       (1UL << 2)
#define M_NACK      (1UL << 3)
#define M_STOP      (1UL << 4)

#define FIFO_CTRL_CLEAR  (1UL << 16)
#define FIFO_STATUS_USED (0x1FFUL)

#define INTR_M_I2C_NACK (1UL << 1)
#define INTR_M_I2C_ACK  (1UL << 2)
#define INTR_M_I2C_STOP (1UL << 4)

#define DESER_ADDR 0x40

extern unsigned long _estack;
extern unsigned long _sbss, _ebss;

volatile unsigned long unexpected_exceptions;

int main(void);
void Reset_Handler(void);
void Default_Handler(void);

void Reset_Handler(void)
{
    unsigned long *p;

    for (p = &_sbss; p < &_ebss; p++) {
        *p = 0;
    }

    (void)main();
    for (;;) { }
}

void Default_Handler(void)
{
    unexpected_exceptions++;
}

__attribute__((section(".isr_vector"), used))
void (* const vectors[])(void) = {
    (void (*)(void))&_estack, /* [0]  initial stack pointer            */
    Reset_Handler,            /* [1]  reset                            */
    Default_Handler,          /* [2]  NMI                              */
    Default_Handler,          /* [3]  HardFault                        */
    Default_Handler,          /* [4]  MemManage                        */
    Default_Handler,          /* [5]  BusFault                         */
    Default_Handler,          /* [6]  UsageFault                       */
    0, 0, 0, 0,              /* [7-10] reserved                       */
    Default_Handler,          /* [11] SVCall                           */
    Default_Handler,          /* [12] DebugMonitor                     */
    0,                       /* [13] reserved                         */
    Default_Handler,          /* [14] PendSV                           */
    Default_Handler,          /* [15] SysTick (unused here)            */
    Default_Handler,          /* [16] external IRQ 0 = PL011 (unused)  */
};

/* ------------------------------------------------------------------ */
/* polled console driver - identical to the other demos                 */
/* ------------------------------------------------------------------ */

static void uart_init(void)
{
    UART_IBRD = 8;
    UART_FBRD = 44;
    UART_LCRH = LCRH_WLEN8;
    UART_CR = CR_UARTEN | CR_TXE;
}

static void uart_putc(char c)
{
    for (unsigned long guard = 0; (UART_FR & FR_TXFF) && (guard < 1000); guard++) {
    }
    UART_DR = (unsigned long)(unsigned char)c;
}

static void uart_puts(const char *s)
{
    while (*s) {
        uart_putc(*s++);
    }
}

static void uart_puthex(unsigned long v)
{
    static const char hex[] = "0123456789ABCDEF";
    int i;

    for (i = 28; i >= 0; i -= 4) {
        uart_putc(hex[(v >> i) & 0xFUL]);
    }
}

static void uart_putdec(unsigned long v)
{
    char buf[12];
    int i = 0;

    if (v == 0) {
        uart_putc('0');
        return;
    }
    while (v) {
        buf[i++] = (char)('0' + (v % 10));
        v /= 10;
    }
    while (i) {
        uart_putc(buf[--i]);
    }
}

/* ------------------------------------------------------------------ */
/* SCB I2C master driver - the register sequence a PDL/MCAL driver uses:
 * push address byte, M_START, push/read data, M_STOP; poll FIFO status
/* ------------------------------------------------------------------ */

static void scb_i2c_init(void)
{
    SCB_TX_FIFO_CTRL = FIFO_CTRL_CLEAR;
    SCB_RX_FIFO_CTRL = FIFO_CTRL_CLEAR;
    SCB_INTR_M = 0xFFFFFFFF;                 /* write-1-to-clear all */
    SCB_I2C_CTRL = SCB_I2C_CTRL_MASTER_MODE;
    SCB_CTRL = SCB_CTRL_MODE_I2C | SCB_CTRL_ENABLED;  /* enable last, like PDL */
}

static unsigned long i2c_master_write(unsigned char addr,
                                      const unsigned char *data, unsigned long len)
{
    unsigned long i, guard;

    SCB_TX_FIFO_CTRL = FIFO_CTRL_CLEAR;
    SCB_INTR_M = 0xFFFFFFFF;

    SCB_TX_FIFO_WR = (unsigned long)(addr << 1);      /* address byte | W */
    SCB_I2C_M_CMD = M_START;

    for (i = 0; i < len; i++) {
        /* wait while the TX FIFO is full - never trips at 128-deep FIFO
         * and our short transfers, exactly like the PDL byte loop */
        guard = 0;
        while (((SCB_TX_FIFO_STATUS & FIFO_STATUS_USED) >= 128) && (++guard < 1000)) {
        }
        SCB_TX_FIFO_WR = (unsigned long)data[i];
    }

    SCB_I2C_M_CMD = M_STOP;                           /* transaction lands */
    return SCB_INTR_M;                                /* ACK / NACK / STOP */
}

static unsigned long i2c_master_read(unsigned char addr,
                                     unsigned char *buf, unsigned long len)
{
    unsigned long i, guard;

    SCB_RX_FIFO_CTRL = FIFO_CTRL_CLEAR;
    SCB_TX_FIFO_CTRL = FIFO_CTRL_CLEAR;
    SCB_INTR_M = 0xFFFFFFFF;

    SCB_TX_FIFO_WR = (unsigned long)(addr << 1) | 1; /* address byte | R */
    SCB_I2C_M_CMD = M_START;

    for (i = 0; i < len; i++) {
        /* wait for a byte in the RX FIFO (instant in this model, guarded
         * anyway - the shape a real driver needs) */
        guard = 0;
        while (((SCB_RX_FIFO_STATUS & FIFO_STATUS_USED) == 0) && (++guard < 100000)) {
        }
        buf[i] = (unsigned char)(SCB_RX_FIFO_RD & 0xFF);
    }

    SCB_I2C_M_CMD = M_NACK | M_STOP;                  /* last byte: NACK+STOP */
    return SCB_INTR_M;
}

int main(void)
{
    unsigned char rx[8];
    unsigned long intr, r;
    unsigned char i;
    unsigned long pass;

    uart_init();
    uart_puts("\r\n=== Renode SCB I2C test (Cortex-M4 + mock deserializer @0x40) ===\r\n");
    uart_puts("Register map: Infineon SCB (cyip_scb.h, PSoC 6 / Traveo II family)\r\n\r\n");

    /* I0: init + readback */
    scb_i2c_init();
    uart_puts("[I0] CTRL=0x");
    uart_puthex(SCB_CTRL);
    uart_puts(" (exp 0x81000000), I2C_CTRL=0x");
    uart_puthex(SCB_I2C_CTRL);
    uart_puts(" (exp 0x80000000), TX_USED=0x");
    uart_puthex(SCB_TX_FIFO_STATUS & FIFO_STATUS_USED);
    uart_puts(", RX_USED=0x");
    uart_puthex(SCB_RX_FIFO_STATUS & FIFO_STATUS_USED);
    uart_puts(", INTR_M=0x");
    uart_puthex(SCB_INTR_M);
    pass = ((SCB_CTRL == (SCB_CTRL_MODE_I2C | SCB_CTRL_ENABLED)) &&
            (SCB_I2C_CTRL == SCB_I2C_CTRL_MASTER_MODE) &&
            ((SCB_TX_FIFO_STATUS & FIFO_STATUS_USED) == 0) &&
            ((SCB_RX_FIFO_STATUS & FIFO_STATUS_USED) == 0) &&
            (SCB_INTR_M == 0)) ? 1 : 0;
    uart_puts(pass ? " -> PASS\r\n" : " -> FAIL\r\n");

    /* I1: master write - [reg 0x0A, data 55 AA], the classic deserializer
     * config-write shape: register address first, payload after */
    {
        static const unsigned char payload[] = { 0x0A, 0x55, 0xAA };
        intr = i2c_master_write(DESER_ADDR, payload, sizeof(payload));
        uart_puts("[I1] write [reg 0x0A, 55 AA]: INTR_M=0x");
        uart_puthex(intr);
        uart_puts(" (exp ACK|STOP=0x14) -> ");
        uart_puts(((intr & (INTR_M_I2C_ACK | INTR_M_I2C_STOP)) == (INTR_M_I2C_ACK | INTR_M_I2C_STOP) &&
                   !(intr & INTR_M_I2C_NACK)) ? "PASS" : "FAIL");
        uart_puts("\r\n");
    }

    /* I2: master read of 3 primed bytes (resc primed the mock: 11 22 33) */
    intr = i2c_master_read(DESER_ADDR, rx, 3);
    uart_puts("[I2] read 3: got 0x");
    for (i = 0; i < 3; i++) {
        uart_puthex((unsigned long)rx[i]);
        if (i < 2) {
            uart_putc(' ');
        }
    }
    uart_puts(" (exp 11 22 33), INTR_M=0x");
    uart_puthex(intr);
    uart_puts(" -> ");
    uart_puts((rx[0] == 0x11 && rx[1] == 0x22 && rx[2] == 0x33) ? "PASS" : "FAIL");
    uart_puts("\r\n");

    /* I3: NACK - address 0x41 has no slave attached */
    {
        static const unsigned char dummy = 0x00;
        intr = i2c_master_write(0x41, &dummy, 1);
        uart_puts("[I3] write to 0x41: INTR_M=0x");
        uart_puthex(intr);
        uart_puts(" (exp NACK|STOP=0x12) -> ");
        uart_puts(((intr & (INTR_M_I2C_NACK | INTR_M_I2C_STOP)) == (INTR_M_I2C_NACK | INTR_M_I2C_STOP)) ? "PASS" : "FAIL");
        uart_puts("\r\n");
    }

    uart_puts("\r\n[I4] live: prime the mock from the Monitor, e.g.\r\n");
    uart_puts("[I4]   (machine-0) prime 0x77\r\n");
    uart_puts("[I4] next read returns your byte (0x00 = nothing primed)\r\n\r\n");

    for (;;) {
        i2c_master_read(DESER_ADDR, rx, 1);
        uart_puts("[I4] read=0x");
        uart_puthex((unsigned long)rx[0]);
        uart_puts(" bad_exc=");
        uart_putdec(unexpected_exceptions);
        uart_puts("\r\n");
        for (volatile unsigned long d = 0; d < 800000; d++) { }
    }
}

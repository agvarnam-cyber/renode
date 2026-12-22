/* main.c - bare-metal Cortex-M4 "Hello World" for Renode
 *
 * Target machine is defined in hello.repl:
 *   flash : 0x00000000, 512K  - vector table + code + const data
 *   ram   : 0x20000000, 128K  - .bss + stack (MSP top = 0x20020000)
 *   uart  : ARM PL011 @ 0x40000000
 *
 * Deliberately no HAL, no libc, no clock init - but the PL011 must be
 * enabled (UARTEN | TXE in the control register) before writes to DR
 * are accepted, exactly like on real silicon; Renode 1.17's model
 * enforces this and logs an error for every rejected character.
 */

#define UART0_BASE  0x40000000UL
#define UART_DR     (*(volatile unsigned long *)(UART0_BASE + 0x000)) /* data reg   */
#define UART_FR     (*(volatile unsigned long *)(UART0_BASE + 0x018)) /* flag reg   */
#define FR_TXFF     (1UL << 5)                                       /* TX fifo full */
#define UART_IBRD   (*(volatile unsigned long *)(UART0_BASE + 0x024)) /* int baud divisor  */
#define UART_FBRD   (*(volatile unsigned long *)(UART0_BASE + 0x028)) /* frac baud divisor */
#define UART_LCRH   (*(volatile unsigned long *)(UART0_BASE + 0x02C)) /* line control      */
#define UART_CR     (*(volatile unsigned long *)(UART0_BASE + 0x030)) /* control register  */
#define CR_UARTEN   (1UL << 0)                                       /* UART enable      */
#define CR_TXE      (1UL << 8)                                       /* TX enable        */
#define LCRH_WLEN8  (3UL << 5)                                       /* 8 data bits      */

extern unsigned long _estack;      /* from hello.ld: top of RAM            */
extern unsigned long _sbss, _ebss; /* from hello.ld: .bss start/end        */

int main(void);

void Reset_Handler(void)
{
    unsigned long *p;

    /* normally done by the C runtime / startup code you get with your toolchain */
    for (p = &_sbss; p < &_ebss; p++) {
        *p = 0;
    }

    (void)main();
    for (;;) { }
}

/* Cortex-M fetches initial MSP from [0x00] and PC from [0x04] after reset.
 * Renode does the same, so the vector table must be the lowest section in flash. */
__attribute__((section(".isr_vector"), used))
void (* const vectors[])(void) = {
    (void (*)(void))&_estack, /* [0] initial stack pointer */
    Reset_Handler,            /* [1] reset vector          */
};

static void uart_init(void)
{
    /* 115200-8-N-1 from a 16 MHz UART clock (IBRD=8, FBRD=44).
     * The model ignores the divisors but rejects DR writes until
     * UARTEN is set, matching real PL011 behavior. */
    UART_IBRD = 8;
    UART_FBRD = 44;
    UART_LCRH = LCRH_WLEN8;
    UART_CR = CR_UARTEN | CR_TXE;
}

static void uart_putc(char c)
{
    /* canonical "wait while TX FIFO full" poll, bounded so no model
     * or real-silicon quirk can ever hang the boot */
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

/* live in .bss - we will watch this variable from the Renode monitor */
volatile unsigned long heartbeat;

int main(void)
{
    uart_init();
    uart_puts("\r\n=== Hello from Renode! Cortex-M4 + PL011 ===\r\n");
    uart_puts("SimDisp tutorial - bare metal, no HAL\r\n\r\n");

    heartbeat = 0;
    for (;;) {
        uart_puts("heartbeat = 0x");
        uart_puthex(heartbeat++);
        uart_puts("\r\n");
        for (volatile unsigned long d = 0; d < 10; d++) { }
    }
}

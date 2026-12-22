/* main_irq.c - bare-metal Cortex-M4 UART *interrupt* test for Renode
 *
 * Same platform as main.c (hello.repl: Cortex-M4 + NVIC + PL011 @ 0x40000000,
 * UART IRQ line wired to NVIC input 0 => external IRQ 0 => vector slot [16]).
 * main.c proved polled TX; this firmware verifies the interrupt mechanism:
 *
 *   T0  PL011 raw TX interrupt is pending right after UARTEN is set
 *   T1  NVIC enable (ISER) works - readback check
 *   T2  TX interrupt delivery: a message is sent ONE CHARACTER PER INTERRUPT,
 *       driven purely from the ISR; the final "FIFO empty" IRQ masks itself
 *   T3  masking + ICR clear actually stops the interrupt (MIS/RIS back to 0)
 *   T4  RX interrupt delivery: characters injected from the Renode monitor
 *       (sysbus.uart WriteChar 0x41, or uart_connect sysbus.uart) are
 *       received by the ISR into a ring buffer, and main sleeps in WFI
 *       until an interrupt wakes it
 *
 * Deliberately no HAL, no libc - but note the two hardware blocks a real
 * MCAL would own: the PL011 interrupt registers (IMSC/MIS/ICR) and the
 * Cortex-M NVIC registers (ISER/ICER/ISPR/ICPR/IABR at 0xE000Exxx).
 *
 * Model behavior this code relies on (verified against Renode 1.17.1 source,
 * src/.../UART/PL011.cs):
 *   - writing UARTCR with UARTEN asserts TXRIS (TX raw int status) - the
 *     model matches the "TX interrupt set after enabling UART" behavior
 *     some software expects from real PL011
 *   - every write to DR transmits instantly (no baud-rate delay) and
 *     re-asserts TXRIS => a TX IRQ driver naturally runs once per character,
 *     and must mask IMSC.TXIM when the buffer is empty or it re-fires forever
 *   - RX interrupt is level-based: asserted while receive FIFO holds >= 1
 *     char (default fifoSize=1, IFLS trigger 1/2), de-asserted by reading DR
 *   - ICR write clears the selected raw status bits (TX = bit 5)
 */

#define UART0_BASE  0x40000000UL
#define UART_DR     (*(volatile unsigned long *)(UART0_BASE + 0x000)) /* data reg           */
#define UART_FR     (*(volatile unsigned long *)(UART0_BASE + 0x018)) /* flag reg           */
#define UART_IBRD   (*(volatile unsigned long *)(UART0_BASE + 0x024)) /* int baud divisor   */
#define UART_FBRD   (*(volatile unsigned long *)(UART0_BASE + 0x028)) /* frac baud divisor  */
#define UART_LCRH   (*(volatile unsigned long *)(UART0_BASE + 0x02C)) /* line control       */
#define UART_CR     (*(volatile unsigned long *)(UART0_BASE + 0x030)) /* control            */
#define UART_IMSC   (*(volatile unsigned long *)(UART0_BASE + 0x038)) /* int mask set/clear */
#define UART_RIS    (*(volatile unsigned long *)(UART0_BASE + 0x03C)) /* raw int status     */
#define UART_MIS    (*(volatile unsigned long *)(UART0_BASE + 0x040)) /* masked int status  */
#define UART_ICR    (*(volatile unsigned long *)(UART0_BASE + 0x044)) /* int clear          */

#define FR_TXFF     (1UL << 5)                                       /* TX fifo full       */
#define CR_UARTEN   (1UL << 0)
#define CR_TXE      (1UL << 8)
#define CR_RXE      (1UL << 9)                                        /* main.c never needed RX */
#define LCRH_WLEN8  (3UL << 5)
#define IMSC_RXIM   (1UL << 4)                                        /* receive int mask   */
#define IMSC_TXIM   (1UL << 5)                                        /* transmit int mask  */
#define ICR_TX      (1UL << 5)                                        /* clear TX raw status */

/* Cortex-M NVIC - the block Renode's IRQControllers.NVIC models at 0xE000E000.
 * IRQ 0 (PL011, from hello.repl "uart -> nvic @ 0") lives in word 0 of each
 * register bank. A real MCAL (Irq, EcuM... ) wraps exactly these registers. */
#define NVIC_ISER0  (*(volatile unsigned long *)0xE000E100UL) /* interrupt set-enable   */
#define NVIC_ICER0  (*(volatile unsigned long *)0xE000E180UL) /* interrupt clear-enable */
#define NVIC_ISPR0  (*(volatile unsigned long *)0xE000E200UL) /* set pending            */
#define NVIC_ICPR0  (*(volatile unsigned long *)0xE000E280UL) /* clear pending          */
#define NVIC_IABR0  (*(volatile unsigned long *)0xE000E300UL) /* active                 */

#define UART_IRQ_BIT  (1UL << 0)  /* IRQ0 in all NVIC register banks */

extern unsigned long _estack;      /* from hello.ld: top of RAM            */
extern unsigned long _sbss, _ebss; /* from hello.ld: .bss start/end        */

/* shared state between main (thread mode) and the ISR (handler mode) */
#define RX_RING 32

volatile unsigned long irq_tx_count;          /* TX interrupts served      */
volatile unsigned long irq_rx_count;          /* RX interrupts served      */
volatile unsigned long unexpected_exceptions; /* Default_Handler hits      */

int main(void);
void Reset_Handler(void);
void Default_Handler(void);
void UART0_IRQHandler(void);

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
    /* any unexpected exception (NMI/HardFault/misrouted vector) lands here */
    unexpected_exceptions++;
}

/* Cortex-M fetches vectors from the lowest loaded section (address 0 here):
 * [0]=MSP, [1]=Reset, ... [15]=SysTick, [16+n]=external IRQ n. The PL011 is
 * wired to NVIC input 0, so its handler MUST be slot [16] - getting this
 * wrong is the classic bring-up bug this test exists to catch. */
__attribute__((section(".isr_vector"), used))
void (* const vectors[])(void) = {
    (void (*)(void))&_estack, /* [0]  initial stack pointer            */
    Reset_Handler,            /* [1]  reset                            */
    Default_Handler,         /* [2]  NMI                              */
    Default_Handler,         /* [3]  HardFault                        */
    Default_Handler,         /* [4]  MemManage                        */
    Default_Handler,         /* [5]  BusFault                         */
    Default_Handler,         /* [6]  UsageFault                       */
    0, 0, 0, 0,              /* [7-10] reserved                       */
    Default_Handler,         /* [11] SVCall                           */
    Default_Handler,         /* [12] DebugMonitor                     */
    0,                       /* [13] reserved                         */
    Default_Handler,         /* [14] PendSV                           */
    Default_Handler,         /* [15] SysTick                          */
    UART0_IRQHandler,        /* [16] external IRQ 0 = PL011           */
};

static const char tx_msg[] =
    "*** this line was transmitted by the TX interrupt handler, one char per IRQ ***\r\n";

volatile unsigned long tx_pos;           /* next tx_msg[] index the ISR sends */
volatile unsigned long tx_done;          /* set by ISR when message finished */
volatile unsigned char rx_ring[RX_RING]; /* ISR writes, main reads           */
volatile unsigned long rx_head, rx_tail;

/* ------------------------------------------------------------------ */
/* polled console driver - identical to main.c. Console output stays   */
/* polled ON PURPOSE: then any character of tx_msg proves an ISR ran.  */
/* ------------------------------------------------------------------ */

static void uart_init(void)
{
    UART_IBRD = 8;
    UART_FBRD = 44;
    UART_LCRH = LCRH_WLEN8;
    UART_CR = CR_UARTEN | CR_TXE | CR_RXE;  /* RXE added: main.c never received */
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

static unsigned long str_len(const char *s)
{
    unsigned long n = 0;
    while (s[n]) {
        n++;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* interrupt service routine - entered via vectors[16], on the MSP.    */
/* The hardware stacked r0-r3,r12,lr,pc,xPSR; a plain C function is   */
/* the correct form on Cortex-M (no __attribute__((interrupt)) here). */
/* ------------------------------------------------------------------ */

void UART0_IRQHandler(void)
{
    unsigned long mis = UART_MIS;

    if (mis & IMSC_TXIM) {
        irq_tx_count++;
        if (tx_msg[tx_pos] != '\0') {
            /* transmits instantly in the model and re-asserts TXRIS,
             * so the IRQ re-fires (tail-chains) after we return */
            UART_DR = (unsigned long)(unsigned char)tx_msg[tx_pos];
            tx_pos++;
        } else {
            /* final "TX empty" IRQ: stop the storm like a real driver
             * would - mask first (de-asserts the NVIC line, level IRQ),
             * then clear the raw status so RIS/MIS read back 0 */
            UART_IMSC &= ~IMSC_TXIM;
            UART_ICR = ICR_TX;
            tx_done = 1;
        }
    }

    if (mis & IMSC_RXIM) {
        /* reading DR drains the FIFO below the trigger point and
         * de-asserts the level interrupt - no ICR needed for RX */
        unsigned char c = (unsigned char)(UART_DR & 0xFFUL);
        rx_ring[rx_head % RX_RING] = c;
        rx_head++;
        irq_rx_count++;
    }
}

int main(void)
{
    unsigned long len = str_len(tx_msg);
    unsigned long ris_after, mis_after;

    uart_init();
    uart_puts("\r\n=== Renode interrupt-mode UART test (Cortex-M4 + PL011 + NVIC) ===\r\n");
    uart_puts("Verifies: vector[16], NVIC ISER, PL011 IMSC/MIS/ICR, ISR entry\r\n\r\n");

    /* T0: TXRIS (bit 5) is already pending - the model asserts the raw TX
     * interrupt when UARTEN is set, exactly like main.c's uart_init() did */
    uart_puts("[T0] RIS after uart_init = 0x");
    uart_puthex(UART_RIS);
    uart_puts(" (TXRIS=0x20 expected)\r\n");

    /* T1: enable IRQ0 in the NVIC, read back the enable register */
    NVIC_ISER0 = UART_IRQ_BIT;
    uart_puts("[T1] NVIC ISER0 readback = 0x");
    uart_puthex(NVIC_ISER0);
    uart_puts(" (0x00000001 expected) -> ");
    uart_puts((NVIC_ISER0 & UART_IRQ_BIT) ? "PASS" : "FAIL");
    uart_puts("\r\n");

    /* T2: arm the TX interrupt - from here to "tx_done" not a single
     * character is written by main; every char below goes through the ISR */
    uart_puts("[T2] arming TX interrupt (IMSC=TXIM), message follows:\r\n");
    UART_IMSC = IMSC_TXIM;
    while (!tx_done) {
        /* ISR transmits one char per interrupt, then re-fires until done */
    }

    /* capture RIS/MIS BEFORE any console print: a polled DR write would
     * re-assert TXRIS (masked, but RIS would no longer read 0) */
    ris_after = UART_RIS;
    mis_after = UART_MIS;
    uart_puts("\r\n[T2] TX IRQs served = ");
    uart_putdec(irq_tx_count);
    uart_puts(" (expected ");
    uart_putdec(len);
    uart_puts("+1 = ");
    uart_putdec(len + 1);
    uart_puts("), tx_done=");
    uart_putdec(tx_done);
    uart_puts(" -> ");
    uart_puts((irq_tx_count == (len + 1) && tx_done) ? "PASS" : "FAIL");
    uart_puts("\r\n");

    /* T3: masking + ICR really stopped the interrupt */
    uart_puts("[T3] RIS=0x");
    uart_puthex(ris_after);
    uart_puts(" MIS=0x");
    uart_puthex(mis_after);
    uart_puts(" (both 0 expected) -> ");
    uart_puts((ris_after == 0 && mis_after == 0) ? "PASS" : "FAIL");
    uart_puts("\r\n\r\n");

    /* T4: arm RX and sleep in WFI - the interrupt must wake the core.
     * Inject characters from the Renode Monitor with either:
     *   sysbus.uart WriteChar 0x41
     * or an interactive session:
     *   uart_connect sysbus.uart      (press <ESC> twice to leave)
     * The analyzer window is output-only - input goes through the Monitor. */
    UART_IMSC |= IMSC_RXIM;
    uart_puts("[T4] RX interrupt armed. Waiting in WFI for injected chars...\r\n");
    uart_puts("[T4] try: sysbus.uart WriteChar 0x41   (or: uart_connect sysbus.uart)\r\n");

    for (;;) {
        /* drain everything the ISR received (report lines prove the IRQ ran:
         * main only prints what UART0_IRQHandler put in the ring) */
        while (rx_tail != rx_head) {
            unsigned char c = rx_ring[rx_tail % RX_RING];
            rx_tail++;
            uart_puts("[T4] RX irq #");
            uart_putdec(rx_tail);  /* this char's IRQ ordinal - one char per RX IRQ */
            uart_puts(" char=0x");
            uart_puthex(c);
            uart_puts(" MIS now=0x");
            uart_puthex(UART_MIS);   /* 0 = level IRQ de-asserted after DR read */
            uart_puts("\r\n");
        }
        uart_puts("idle: WFI (rx_irqs=");
        uart_putdec(irq_rx_count);
        uart_puts(", tx_irqs=");
        uart_putdec(irq_tx_count);
        uart_puts(", unexpected_exceptions=");
        uart_putdec(unexpected_exceptions);
        uart_puts(")\r\n");
        __asm volatile ("wfi");
    }
}

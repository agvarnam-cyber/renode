/* main_tick.c - bare-metal Cortex-M4 SysTick ("CPU tick") test for Renode
 *
 * Same platform as main.c (hello.repl). main_irq.c proved the UART IRQ path
 * through vector slot [16] - a *peripheral* interrupt. This firmware proves
 * the one exception source that lives INSIDE the core: SysTick, vector slot
 * [15] - the "CPU tick" every MCAL OsTick / OS kernel heartbeat is built on.
 * And it makes the tick rate adjustable live, both from firmware registers
 * and from the Renode Monitor.
 *
 *   K0  SYST_CALIB readback: TENMS field = systick ticks per 10 ms. The
 *       firmware SELF-CALIBRATES: systick_clock = TENMS * 100. hello.repl
 *       sets no systickFrequency, so the model default of
 *       50 * 0x800000 = 419,430,400 Hz applies (verified against the
 *       Renode source, IRQControllers/NVIC.cs - stm32f4.repl pins its own
 *       with "systickFrequency: 72000000").
 *
 *   K1  program a 100 Hz OS tick: RVR = TENMS - 1 (one 10 ms period per
 *       tick), CVR = 0 (restart the period NOW - without this write the
 *       first period runs on the model's internal 24-bit limit), then
 *       CSR = ENABLE | TICKINT. CLKSOURCE reads 1 and IGNORES writes in the
 *       model (on real silicon it selects CPU vs external clock; the model
 *       always clocks the systick from the NVIC's own clock).
 *
 *   K2  heartbeat: the ISR (slot [15]) increments the OS tick counter,
 *       main sleeps in WFI and prints one line per 100 ticks. Read the
 *       [virt: ...] timestamps in the log/analyzer: 1.00 s between lines
 *       at 100 Hz. The rate is clock/reload - both knobs adjustable live:
 *
 *   K3  change the tick PERIOD like firmware would (new RVR takes effect
 *       at the NEXT wrap - ARM semantics, model matches):
 *         (machine-0) sysbus WriteDoubleWord 0xE000E014 0x000FFFFF
 *       RVR/4 => tick 4x faster (25 Hz -> 100 Hz if combined with K4).
 *
 *   K4  change the TICK CLOCK like a PLL reconfig would (settable model
 *       property, runtime):
 *         (machine-0) sysbus.nvic Frequency 104857600
 *       clock/4 at unchanged RVR => tick 4x slower (100 Hz -> 25 Hz).
 *       Restore with: sysbus.nvic Frequency 419430400
 *       (and the 400 Hz end state is K4 restored + K3's RVR).
 *
 * Trap, verified on 1.17.1: sysbus.cpu PerformanceInMips does NOT rescale
 * the systick - the model clocks the CPU and the SysTick independently.
 * On real silicon CLKSOURCE=1 ties the tick to the CPU clock; keep
 * systickFrequency in the .repl in sync with your CPU frequency, as
 * platforms/cpus/stm32f4.repl does. The "PLL change reconfigures my OS
 * tick" bug you'd chase on a board cannot happen here unless you make it.
 *
 * Deliberately no HAL, no libc. The two hardware blocks a real MCAL owns:
 * the SysTick registers (CSR/RVR/CVR/CALIB inside the SCS) and nothing
 * else - this exception source needs no peripheral model at all.
 */

#define UART0_BASE  0x40000000UL
#define UART_DR     (*(volatile unsigned long *)(UART0_BASE + 0x000)) /* data reg           */
#define UART_FR     (*(volatile unsigned long *)(UART0_BASE + 0x018)) /* flag reg           */
#define UART_IBRD   (*(volatile unsigned long *)(UART0_BASE + 0x024)) /* int baud divisor   */
#define UART_FBRD   (*(volatile unsigned long *)(UART0_BASE + 0x028)) /* frac baud divisor  */
#define UART_LCRH   (*(volatile unsigned long *)(UART0_BASE + 0x02C)) /* line control       */
#define UART_CR     (*(volatile unsigned long *)(UART0_BASE + 0x030)) /* control            */

#define FR_TXFF     (1UL << 5)                                       /* TX fifo full       */
#define CR_UARTEN   (1UL << 0)
#define CR_TXE      (1UL << 8)
#define LCRH_WLEN8  (3UL << 5)

/* Cortex-M SysTick - part of the System Control Space that Renode's
 * IRQControllers.NVIC models at 0xE000E000 (SCS base + 0x010).
 * The registers a real MCAL OsTick wraps: */
#define SYST_CSR    (*(volatile unsigned long *)0xE000E010UL) /* control & status      */
#define SYST_RVR    (*(volatile unsigned long *)0xE000E014UL) /* reload value (period) */
#define SYST_CVR    (*(volatile unsigned long *)0xE000E018UL) /* current value         */
#define SYST_CALIB  (*(volatile unsigned long *)0xE000E01CUL) /* calibration (read-on. */

#define CSR_ENABLE    (1UL << 0)
#define CSR_TICKINT  (1UL << 1)
#define CSR_COUNTFLAG (1UL << 16)   /* read-to-clear */
#define CALIB_TENMS   (0xFFFFFFUL)  /* ticks per 10 ms */
#define CALIB_NOREF   (1UL << 31)

extern unsigned long _estack;      /* from hello.ld: top of RAM            */
extern unsigned long _sbss, _ebss; /* from hello.ld: .bss start/end        */

/* shared state between main (thread mode) and the ISR (handler mode) */
volatile unsigned long os_ticks;           /* the OS tick counter - ISR increments */
volatile unsigned long unexpected_exceptions; /* Default_Handler hits            */

int main(void);
void Reset_Handler(void);
void Default_Handler(void);
void SysTick_Handler(void);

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

/* Vector slots: [0]=MSP, [1]=Reset, ... [15]=SysTick, [16+n]=external IRQ n.
 * The exception under test is a CORE exception, not a peripheral IRQ: it
 * lives at slot [15], before the external block - put it at [16] and the
 * tick never fires (it would go to Default_Handler, which the idle line
 * then exposes via unexpected_exceptions). */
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
    SysTick_Handler,         /* [15] SysTick - the exception under test */
    Default_Handler,         /* [16] external IRQ 0 = PL011 (unused)  */
};

/* ------------------------------------------------------------------ */
/* polled console driver - identical to main.c / main_irq.c. The tick   */
/* heartbeat stays polled ON PURPOSE: then every report line proves the  */
/* ISR ran 100 times since the previous one.                            */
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
/* the "OsTick" ISR - entered via vectors[15], on the MSP.             */
/* ------------------------------------------------------------------ */

void SysTick_Handler(void)
{
    os_ticks++;
}

int main(void)
{
    unsigned long calib, tenms, clock_hz, rvr;
    unsigned long reported = 0;

    uart_init();
    uart_puts("\r\n=== Renode SysTick test (Cortex-M4 + NVIC model) ===\r\n");
    uart_puts("Verifies: vector[15], SYST_CALIB self-calibration, RVR/CVR/CSR, WFI wake\r\n\r\n");

    /* K0: self-calibrate from SYST_CALIB (TENMS = systick ticks per 10 ms) */
    calib = SYST_CALIB;
    tenms = calib & CALIB_TENMS;
    clock_hz = tenms * 100;
    uart_puts("[K0] SYST_CALIB = 0x");
    uart_puthex(calib);
    uart_puts(" -> TENMS=0x");
    uart_puthex(tenms);
    uart_puts(" => systick clock = ");
    uart_putdec(clock_hz / 1000000);
    uart_puts(" MHz (0x");
    uart_puthex(clock_hz);
    uart_puts("), NOREF=");
    uart_putdec((calib & CALIB_NOREF) ? 1 : 0);
    uart_puts(" -> ");
    uart_puts((tenms != 0) ? "PASS" : "FAIL");
    uart_puts("\r\n");

    /* K1: 100 Hz OS tick: one 10 ms period per tick => RVR = TENMS - 1 */
    rvr = tenms - 1;
    SYST_RVR = rvr;
    SYST_CVR = 0;                        /* restart the period NOW */
    SYST_CSR = CSR_ENABLE | CSR_TICKINT; /* CLKSOURCE is read-only in the model */
    uart_puts("[K1] RVR=0x");
    uart_puthex(rvr);
    uart_puts(" CVR=0 CSR=0x");
    uart_puthex(SYST_CSR);
    uart_puts(" -> 100 Hz tick armed, one report per 100 ticks\r\n\r\n");

    uart_puts("[K3] live period change: sysbus WriteDoubleWord 0xE000E014 0x000FFFFF\r\n");
    uart_puts("[K4] live tick clock:    sysbus.nvic Frequency 104857600  (restore: 419430400)\r\n\r\n");

    for (;;) {
        /* sleep until 100 new ticks arrived - the tick itself wakes us */
        while ((os_ticks - reported) < 100) {
            __asm volatile ("wfi");
        }
        reported += 100;

        uart_puts("[K2] os_ticks=");
        uart_putdec(reported);
        uart_puts(" (100 ticks = 1.00 s virt @ 100 Hz), CVR now = 0x");
        uart_puthex(SYST_CVR & 0xFFFFFFUL);
        uart_puts(", bad_exc=");
        uart_putdec(unexpected_exceptions);
        uart_puts("\r\n");
    }
}

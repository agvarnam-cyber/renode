from pptx import Presentation
from pptx.util import Inches, Pt
from pptx.dml.color import RGBColor
from pptx.enum.text import PP_ALIGN, MSO_ANCHOR
from pptx.enum.shapes import MSO_SHAPE

NAVY = RGBColor(0x1F, 0x38, 0x64)
TEAL = RGBColor(0x00, 0x8C, 0x95)
DARK = RGBColor(0x26, 0x26, 0x26)
GRAY = RGBColor(0x59, 0x59, 0x59)
CODE_BG = RGBColor(0xF4, 0xF4, 0xF4)
HDR_BG = RGBColor(0x1F, 0x38, 0x64)
ROW_BG = RGBColor(0xEA, 0xF1, 0xF8)
WHITE = RGBColor(0xFF, 0xFF, 0xFF)
RED = RGBColor(0xB8, 0x3A, 0x2E)
GREEN = RGBColor(0x1E, 0x7A, 0x33)
MONO = "Consolas"
BODY = "Calibri"

prs = Presentation()
prs.slide_width = Inches(13.333)
prs.slide_height = Inches(7.5)
BLANK = prs.slide_layouts[6]
SW = 13.333


def add_slide():
    return prs.slides.add_slide(BLANK)


def rect(slide, x, y, w, h, color, line=False):
    sh = slide.shapes.add_shape(MSO_SHAPE.RECTANGLE, Inches(x), Inches(y), Inches(w), Inches(h))
    sh.fill.solid()
    sh.fill.fore_color.rgb = color
    if not line:
        sh.line.fill.background()
    sh.shadow.inherit = False
    return sh


def tb(slide, x, y, w, h):
    box = slide.shapes.add_textbox(Inches(x), Inches(y), Inches(w), Inches(h))
    tf = box.text_frame
    tf.word_wrap = True
    return tf


def para(tf, text, size=15, color=DARK, bold=False, font=BODY, first=False, space_after=4, align=None):
    p = tf.paragraphs[0] if first else tf.add_paragraph()
    r = p.add_run()
    r.text = text
    r.font.size = Pt(size)
    r.font.color.rgb = color
    r.font.bold = bold
    r.font.name = font
    p.space_after = Pt(space_after)
    if align:
        p.alignment = align
    return p


def title_bar(slide, title, sub=None):
    tf = tb(slide, 0.45, 0.28, 12.4, 0.75)
    para(tf, title, size=27, color=NAVY, bold=True, first=True)
    rect(slide, 0.5, 1.02, 2.6, 0.05, TEAL)
    if sub:
        tf2 = tb(slide, 0.5, 1.1, 12.4, 0.4)
        para(tf2, sub, size=13, color=GRAY, first=True)


def footer(slide, n):
    tf = tb(slide, 0.45, 7.08, 10.0, 0.3)
    para(tf, "Renode 1.17.1 · SimDisp tutorial · every command and output in this deck was verified live", size=9, color=GRAY, first=True)
    tf2 = tb(slide, 12.35, 7.08, 0.7, 0.3)
    para(tf2, str(n), size=10, color=GRAY, first=True, align=PP_ALIGN.RIGHT)


def bullets(slide, items, x=0.55, y=1.55, w=12.3, h=5.3, size=15):
    tf = tb(slide, x, y, w, h)
    first = True
    for it in items:
        if isinstance(it, tuple):
            text, opts = it
        else:
            text, opts = it, {}
        para(tf, text, size=opts.get("size", size), color=opts.get("color", DARK),
             bold=opts.get("bold", False), font=opts.get("font", BODY), first=first,
             space_after=opts.get("space_after", 8))
        first = False
    return tf


def code(slide, lines, x, y, w, h, size=11.5, fill=CODE_BG):
    box = slide.shapes.add_shape(MSO_SHAPE.ROUNDED_RECTANGLE, Inches(x), Inches(y), Inches(w), Inches(h))
    box.fill.solid()
    box.fill.fore_color.rgb = fill
    box.line.color.rgb = RGBColor(0xC8, 0xC8, 0xC8)
    box.shadow.inherit = False
    tf = box.text_frame
    tf.word_wrap = False
    tf.margin_left = Inches(0.15)
    tf.margin_top = Inches(0.1)
    first = True
    for ln in lines:
        col = DARK
        if isinstance(ln, tuple):
            ln, col = ln
        para(tf, ln, size=size, color=col, font=MONO, first=first, space_after=1)
        first = False
    return box


def table(slide, headers, rows, x, y, w, h, widths, size=12, hdr_size=12.5):
    shape = slide.shapes.add_table(len(rows) + 1, len(headers), Inches(x), Inches(y), Inches(w), Inches(h))
    t = shape.table
    for i, wd in enumerate(widths):
        t.columns[i].width = Inches(wd)
    for c, htxt in enumerate(headers):
        cell = t.cell(0, c)
        cell.fill.solid()
        cell.fill.fore_color.rgb = HDR_BG
        cell.margin_left = Inches(0.08)
        cell.margin_top = Inches(0.03)
        cell.margin_bottom = Inches(0.03)
        tf = cell.text_frame
        tf.word_wrap = True
        para(tf, htxt, size=hdr_size, color=WHITE, bold=True, first=True)
    for r, row in enumerate(rows):
        for c, val in enumerate(row):
            cell = t.cell(r + 1, c)
            cell.fill.solid()
            cell.fill.fore_color.rgb = ROW_BG if r % 2 == 0 else WHITE
            cell.margin_left = Inches(0.08)
            cell.margin_top = Inches(0.03)
            cell.margin_bottom = Inches(0.03)
            tf = cell.text_frame
            tf.word_wrap = True
            col = DARK
            bold = False
            if isinstance(val, tuple):
                val, col = val
                bold = col in (RED, GREEN, NAVY)
            para(tf, val, size=size, color=col, bold=bold, first=True)
    return t


def callout(slide, text, x, y, w, h, color=TEAL, size=13.5):
    box = slide.shapes.add_shape(MSO_SHAPE.ROUNDED_RECTANGLE, Inches(x), Inches(y), Inches(w), Inches(h))
    box.fill.solid()
    box.fill.fore_color.rgb = RGBColor(0xE4, 0xF2, 0xF3)
    box.line.color.rgb = color
    box.shadow.inherit = False
    tf = box.text_frame
    tf.word_wrap = True
    tf.margin_left = Inches(0.15)
    tf.margin_top = Inches(0.08)
    para(tf, text, size=size, color=DARK, bold=True, first=True)
    return box


n = 0


def S(title, sub=None):
    global n
    n += 1
    s = add_slide()
    if n > 1:
        title_bar(s, title, sub)
        footer(s, n)
    return s


s = add_slide()
n = 1
rect(s, 0, 0, 13.333, 7.5, NAVY)
rect(s, 0.9, 5.62, 2.2, 0.06, TEAL)
tf = tb(s, 0.9, 1.7, 11.5, 1.6)
para(tf, "Simulating MCU Bring-Up with Renode", size=40, color=WHITE, bold=True, first=True)
tf = tb(s, 0.9, 3.15, 11.5, 1.0)
para(tf, "Hello World  →  Interrupts  →  OsTick  →  SCB-style I2C", size=22, color=RGBColor(0x9E, 0xDC, 0xE1), first=True)
tf = tb(s, 0.9, 3.95, 11.5, 1.2)
para(tf, "Bare-metal Cortex-M4 on a board that does not exist — and the same ELF flashes to real silicon.", size=16, color=WHITE, first=True)
tf = tb(s, 0.9, 5.8, 11.5, 0.9)
para(tf, "SimDisp tutorial  ·  Renode 1.17.1  ·  every command and output in this deck was verified live", size=13, color=RGBColor(0xBF, 0xC9, 0xD9), first=True)
para(tf, "D:\\TL_work\\work\\SimDisp\\renode_hello  ·  Renode_HelloWorld_Guide.md", size=12, color=RGBColor(0x8F, 0x9C, 0xB5))

s = S("Agenda — a 50-minute live session")
table(s, ["#", "Segment", "Min"], [
    ("1", "Why simulate + the four artifacts", "5"),
    ("2", "Build & boot: flags, vector table, first heartbeat", "8"),
    ("3", "The Monitor & VS Code debugging", "10"),
    ("4", "Interrupts: UART T0–T4 + the register view", "12"),
    ("5", "The CPU tick: SysTick (your OsTick)", "5"),
    ("6", "SCB-style I2C: a real peripheral driver", "8"),
    ("7", "Real-SoC demo + SimDisp roadmap", "2"),
], 0.55, 1.5, 8.6, 3.4, [0.6, 6.6, 1.4], size=14)
callout(s, "Live-demo session — the slides are the map,\nthe Renode Monitor is the show.", 9.5, 1.6, 3.3, 1.6)
tf = tb(s, 0.55, 5.2, 12.3, 1.6)
para(tf, "Every segment is backed by a working demo in the project folder: 4 firmware images, 1 platform file, 0 custom compiled models.", size=14, color=GRAY, first=True)

s = S("Why simulate bring-up?")
bullets(s, [
    ("Firmware runs before the board exists — the same ELF flashes to real silicon later", {}),
    ("Virtual time is deterministic: reproducible runs, no \u201cit worked yesterday\u201d", {}),
    ("Halted = time frozen: peripheral state cannot change behind your back while you inspect", {}),
    ("Model gaps announce themselves — warnings name the register, the bits, even the datasheet tag;\nsilicon misunderstandings fail silently", {}),
    ("Everything is scriptable headless — the same demos run in CI (renode --console, Robot Framework)", {}),
    ("The SimDisp goal: bring up the MAX96754 deserializer and its sequence checks without a display panel", {"bold": True, "color": NAVY}),
], y=1.5, size=17)

s = S("Mental model — four artifacts", "the analogies to our daily world")
table(s, ["Artifact", "Analogy to our world"], [
    ("hello.repl", "BSP as text — memory map + peripherals (\u201cmini Traveo II\u201d): 20 readable lines"),
    ("hello.resc", "The debugger CLI script you would otherwise type by hand"),
    ("The Monitor", "A JTAG debugger shell — but virtual time is yours: pause, step, freeze, rewind"),
    ("hello.elf / hello_*.elf", "Your unmodified cross-compiled binaries — built with our own linker script"),
    ("hello.svd", "The vendor CMSIS-SVD file — written by us, because this chip has no vendor"),
], 0.55, 1.75, 12.3, 3.3, [2.6, 9.7], size=14)
callout(s, "Key concept: virtual time. Deterministic and reproducible; frozen while paused — exactly what sequence/timing checks need.", 0.55, 5.5, 12.3, 1.1)

s = S("The platform and the four demos")
tf = tb(s, 0.55, 1.5, 6.2, 5.3)
para(tf, "hello.repl — one custom platform", size=17, bold=True, color=NAVY, first=True)
for ln in ["Cortex-M4 + NVIC (priorityMask 0xF0)", "flash @ 0x00000000, 512K", "RAM @ 0x20000000, 128K",
           "PL011 UART @ 0x40000000  →  nvic@0", "SCB-style I2C front-end @ 0x40020000",
           "I2C bus + mock deserializer @ 0x40"]:
    para(tf, "•  " + ln, size=14.5)
tf = tb(s, 7.1, 1.5, 5.8, 5.3)
para(tf, "Firmware — one bring-up step each", size=17, bold=True, color=NAVY, first=True)
for ln in ["main.c — polled UART, boot flow, heartbeat",
           "main_irq.c — interrupts: vector[16], NVIC, TX storm, RX ring, WFI",
           "main_tick.c — SysTick: 100 Hz OsTick, live rate control",
           "main_i2c.c — SCB I2C master: write/read/NACK vs the mock",
           "scb_i2c_model.py — the SCB register model (Python hooks)",
           "hello.svd — UART + NVIC + SysTick + SCB0 trees for VS Code"]:
    para(tf, "•  " + ln, size=14.5)
callout(s, "Progression: poll  →  interrupt  →  time base  →  serial driver — the MCAL bring-up checklist in miniature.", 0.55, 6.15, 12.3, 0.85)

s = S("Build — the flags that matter", "arm-none-eabi-gcc, no HAL, no libc, no startup files")
table(s, ["Flag", "Why"], [
    ("-mcpu=cortex-m4 -mthumb", "match the CPU defined in hello.repl"),
    ("-T hello.ld", "memory map = the .repl map (vector table lowest in flash)"),
    ("-Wl,--build-id=none", "or a .note section lands at 0x0 and shifts the vector table — classic first-boot bug"),
    ("-g", "DWARF for gdb / VS Code (breakpoints, variables, stepping)"),
    ("-Wl,--gc-sections", "drop unreferenced code"),
], 0.55, 1.7, 12.3, 2.9, [3.2, 9.1], size=13.5)
code(s, [
    "arm-none-eabi-objdump -h hello.elf        <- sanity check",
    "  0 .text  00000xxx  00000000  ...         <- .isr_vector must sit at 0x00000000",
], 0.55, 4.95, 12.3, 1.05)

s = S("Boot flow — what Renode does at reset")
bullets(s, [
    ("mach create → machine-0;  LoadPlatformDescription @hello.repl → CPU, NVIC, memories, UART, I2C", {}),
    ("sysbus LoadELF @hello.elf → loadable sections written into flash/RAM", {}),
    ("Cortex-M fetches like real silicon: MSP = vectors[0] = 0x20020000,  PC = vectors[1] = Reset_Handler", {}),
    ("Reset_Handler clears .bss  →  main()", {}),
    ("uart_init programs IBRD/FBRD/LCR_H then CR = UARTEN|TXE — the model rejects DR writes until enabled,\nexactly like the real PL011", {}),
], y=1.55, size=16)
code(s, [
    "=== Hello from Renode! Cortex-M4 + PL011 ===",
    "heartbeat = 0x00000000",
    "heartbeat = 0x00000001   ...",
], 0.55, 5.35, 8.0, 1.35)
callout(s, "The firmware is unmodified —\nthe same ELF could be flashed\nto real hardware with the same\nmemory map.", 9.0, 5.25, 3.85, 1.55)

s = S("The Monitor — your JTAG shell, but better")
bullets(s, [
    ("Pause the world and ask where it is:  sysbus.cpu PC  →  sysbus FindSymbolAt `PC`", {}),
    ("Watch a C variable live:  ReadDoubleWord `sysbus GetSymbolAddress \"heartbeat\"` — run it twice, it increments", {}),
    ("Peek/poke memory and peripherals while it runs:  WriteDoubleWord 0x20000000 0xDEADBEEF", {}),
    ("Single-step:  ExecutionMode SingleStepBlocking  →  Step  →  back to Continuous", {}),
], y=1.55, size=16, h=2.6)
tf = tb(s, 0.55, 4.15, 12.3, 0.4)
para(tf, "Three verified traps worth voicing:", size=15, bold=True, color=NAVY, first=True)
bullets(s, [
    ("@-paths resolve against the LAUNCH folder — start Renode from the project dir", {}),
    ("Clear resets the @-search path → path add @D:/... again, or every @path fails", {}),
    ("Backticks = command substitution; quotes pass literal text and the command errors", {}),
], y=4.55, size=14.5, h=2.2)

s = S("GDB / VS Code — debug like on live silicon", "same GDB stub you would point at a board")
bullets(s, [
    ("The trap: main() runs ONCE, right after reset — attach to a running world and \u201cbreak main\u201d never returns", {"color": RED, "bold": True}),
    ("Option A (attach): break a recurring spot — uart_puthex — and inspect from there", {}),
    ("Option B (from reset): mach create → LoadPlatformDescription → LoadELF → StartGdbServer 3333 true — no start;\ngdb's continue starts the machine", {}),
    ("VS Code Cortex-Debug = the same stub with a GUI: click-breakpoints, F10/F11, Watch, Registers, Disassembly", {}),
    ("Register pane check: MSP = 0x20020000 — the vector fetch, made visible", {}),
    ("While halted, virtual time is frozen — the 1M-iteration loop costs zero wall-clock on continue", {}),
], y=1.5, size=15.5)

s = S("hello_irq — what T0–T4 prove", "the exact checklist MCAL runs when bringing up Irq + UART on new silicon")
table(s, ["Test", "Mechanism verified"], [
    ("T0", "PL011 TXRIS already pending after UARTEN — raw status readable"),
    ("T1", "NVIC ISER0 write/readback enables IRQ 0"),
    ("T2", "Vector fetch from slot [16], ISR entry, tail-chaining: a whole line TX'd ONE char per IRQ"),
    ("T3", "IMSC mask + ICR clear stop the level IRQ — MIS/RIS read back 0"),
    ("T4", "RX chars injected from the Monitor land in the ISR's ring buffer; WFI sleep + wake"),
], 0.55, 1.7, 12.3, 3.0, [1.0, 11.3], size=13.5)
code(s, [
    "[T1] NVIC ISER0 readback = 0x00000001 -> PASS",
    "[T2] TX IRQs served = 82 (expected 81+1 = 82), tx_done=1 -> PASS",
    "[T3] RIS=0x00000000 MIS=0x00000000 -> PASS",
], 0.55, 5.05, 12.3, 1.35)
callout(s, "The message itself is the T2 proof — main never wrote a character of it.", 0.55, 6.35, 12.3, 0.6, size=13)

s = S("What the interrupt demo catches in seconds")
bullets(s, [
    ("Wrong vector slot → the handler lands in Default_Handler and the unexpected_exceptions counter climbs —\nthe classic \u201cwrong revectoring\u201d bug, found in seconds instead of board-lab days", {"bold": True}),
    ("The TX-empty storm: a real driver must mask IMSC.TXIM when the buffer is empty, or the IRQ re-fires forever —\nthe model reproduces the storm on purpose", {}),
    ("Level vs pulse: the RX interrupt de-asserts on the DR read (no ICR needed); TX needs the explicit ICR write", {}),
    ("Input without hardware:  sysbus.uart WriteChar 0x41  or  uart_connect sysbus.uart", {}),
    ("And the ISR is debuggable like any C function:  break UART0_IRQHandler → handler mode on the MSP", {}),
], y=1.55, size=16)

s = S("Register-level eyes — hello.svd + the PERIPHERALS view", "the question that eats bring-up days, answered one level below C")
bullets(s, [
    ("No vendor → we write the CMSIS-SVD ourselves: peripheral → register → bit field, XML", {}),
    ("Halted mid TX-storm:  UART0: MIS=0x20, RIS=0x20, IMSC=0x20   ·   NVIC: ISER0=1, IABR0=1 (handler mode!)", {}),
    ("RX char injected while paused:  ISPR0=1 (pending latched), IABR0=0 (not yet active) → F5 serves it", {}),
    ("Pending vs active vs masked — separated cleanly, because YOU choose when virtual time advances", {}),
    ("Trap: reading UART0.DR pops the RX FIFO — and the view re-reads expanded registers at every halt: collapse it", {"color": RED}),
], y=1.55, size=16)
callout(s, "On a real target the peripheral window races the running core. Here the register state you see is exactly what the next instruction would fetch.", 0.55, 5.6, 12.3, 1.1)

s = S("SysTick — the CPU tick (your OsTick)", "core-internal exception, vector slot [15], no peripheral model needed")
tf = tb(s, 0.55, 1.55, 12.3, 0.8)
para(tf, "tick_rate  =  systick_clock  /  (RVR + 1)", size=24, color=NAVY, bold=True, font=MONO, first=True)
table(s, ["Knob", "Changed by", "Behavior (verified)"], [
    ("RVR (0xE000E014)", "firmware, or sysbus WriteDoubleWord 0xE000E014 <rvr>", "period — applies at the NEXT wrap, ARM-accurate"),
    ("systick_clock", "sysbus.nvic Frequency <hz>  (live)", "the timer's input clock — the \u201cPLL reconfig\u201d knob"),
], 0.55, 2.5, 12.3, 1.25, [2.2, 5.2, 4.9], size=13.5)
bullets(s, [
    ("Live demo (verified deltas): 100 Hz (1.00 s/line) → Frequency/4 → 25 Hz (4.00 s) → RVR/4 → 100 Hz → clock restored → 400 Hz (0.25 s)", {}),
    ("The firmware self-calibrates: SYST_CALIB gives TENMS = clock/100 → RVR = TENMS − 1 for a 10 ms tick", {}),
    ("Main sleeps in WFI; the tick wakes it — an OsTick + idle loop in miniature", {}),
], y=4.0, size=15)

s = S("Tick traps — all verified on 1.17.1")
bullets(s, [
    ("CLKSOURCE reads 1 and IGNORES writes — the model always runs the systick on its own clock", {}),
    ("sysbus.cpu PerformanceInMips does NOT rescale the tick — CPU clock and systick clock are independent in the model.\nReal silicon (CLKSOURCE=1) couples them: a PLL change silently rescales your OsTick", {"bold": True}),
    ("\u201cSysTickFrequency\u201d is not a runtime property — the live setter is sysbus.nvic Frequency; the .repl parameter is systickFrequency", {}),
    ("RVR must be written before ENABLE; RVR=0 never starts; write CVR once to start the first period", {}),
    ("While the core idles in WFI, ticks arrive at real-time pace — the analyzer heartbeat looks like a real board", {}),
], y=1.55, size=16)

s = S("SCB-style I2C — reused vs designed", "the question this demo answers: what Renode gives us, what we build")
table(s, ["Piece", "Status (verified on 1.17.1)"], [
    ("I2C bus + slave infrastructure", ("REUSED — Renode ships dozens of I2C controller models + DummyI2CSlave", GREEN)),
    ("The SCB register interface", ("DESIGNED BY US — Renode contains zero Infineon IP", RED)),
    ("Python hooks mechanism", ("REUSED — the documented way to mock missing blocks", GREEN)),
    ("MAX96754 deserializer model", "LATER — it takes the mock's seat at address 0x40"),
], 0.55, 1.7, 12.3, 2.6, [3.6, 8.7], size=14)
callout(s, "Register fidelity: offsets and bit positions are taken from Infineon's published cyip_scb.h — the SCB IP shared by\nPSoC 6 and Traveo II (CYT3DL). Porting the driver to real silicon = change SCB0_BASE only.", 0.55, 4.6, 12.3, 1.15)
tf = tb(s, 0.55, 5.9, 12.3, 1.0)
para(tf, "SCB_I2C_CTRL@0x60 · I2C_STATUS@0x64 · I2C_M_CMD@0x68 · TX_FIFO_WR@0x240 · RX_FIFO_RD@0x340 · INTR_M@0xF00", size=13, color=GRAY, font=MONO, first=True)

s = S("SCB I2C — architecture and result", "hook pair = the register map; the mock deserializer at 0x40")
code(s, [
    "hello.repl:",
    "  scb0: Python.PythonPeripheral @ sysbus 0x40020000   # SCB register front-end",
    "  i2c0: I2C.STM32F1_I2C @ sysbus 0x40021000           # the I2C bus (reused)",
    "  i2cdummy: Mocks.DummyI2CSlave @ i2c0 0x40          # the mock deserializer",
    "",
    "hello_i2c.resc:  include @scb_i2c_model.py",
    "  sysbus SetHookBeforePeripheralWrite sysbus.scb0 <hook>   # runs before each write",
    "  sysbus SetHookAfterPeripheralRead  sysbus.scb0 <hook>   # replaces the read value",
], 0.55, 1.6, 6.9, 3.4, size=11.5)
bullets(s, [
    ("Driver flow = the PDL sequence: push address byte (addr<<1|R/W) → M_START → data → M_STOP → judge INTR_M", {}),
    ("Reads: poll RX_FIFO_STATUS.USED, pop RX_FIFO_RD, end with M_NACK|M_STOP", {}),
    ("Live: (machine-0) prime 0x77  → the next read returns your byte", {}),
], x=7.7, y=1.7, w=5.2, size=14.5, h=3.4)
code(s, [
    ("[I0] CTRL=0x81000000, I2C_CTRL=0x80000000 -> PASS", GREEN),
    ("[I1] write [reg 0x0A, 55 AA]: INTR_M=0x00000014 -> PASS", GREEN),
    ("[I2] read 3: got 0x11 0x22 0x33 -> PASS", GREEN),
    ("[I3] write to 0x41: INTR_M=0x00000012 (NACK) -> PASS", GREEN),
    ("prime 0x77  ->  [I4] read=0x00000077", GREEN),
], 0.55, 5.35, 12.3, 1.6, size=12.5)

s = S("Three war stories — all verified", "the model announced its own limits; silicon never does")
bullets(s, [
    ("1. The silent fast path — scb0 backed by Memory.MappedMemory: Monitor accesses fired the Python hooks,\nCPU accesses silently bypassed them (tlib native fast path). Symptom: registers echoed raw writes.\nFix: back the front-end with a plain bus peripheral (Python.PythonPeripheral).", {}),
    ("2. @file ≠ file contents — hook commands take script strings; @path passed the PATH and IronPython died on \u201cD:\u201d.\nFix: embed the hook scripts via set \"\"\" ... \"\"\" and $-substitution in the .resc.", {}),
    ("3. The disappearing byte — DummyI2CSlave pads short reads with zeros and exposes no queue length, so a 1-byte\nread-ahead could not tell \u201cnext byte\u201d from \u201cpad\u201d: prime 3, read 1 per transfer → got 1st, lost 2nd, read 3rd.\nFix: pull ALL primed bytes at M_START (like hardware clocking them in) + a model-owned queue + the prime command.", {}),
], y=1.6, size=15)
callout(s, "Every gap in the model was announced in the log — register, bits, even the datasheet tag. That is why sim-first bring-up is faster.", 0.55, 6.1, 12.3, 0.85, size=13)

s = S("A real SoC — the same syntax, vendor scale", "s @scripts/single-node/stm32f4_discovery.resc — Contiki boots in seconds")
bullets(s, [
    ("Prebuilt ELF auto-downloads from a URL — no toolchain needed; analyzer on uart4", {}),
    ("The board-variant file is THREE using lines — stm32f4_discovery-kit.repl composes board + extras + PHYs", {}),
    ("Same 4 constructs scaled from 7 → 398 lines: multi-address registration, CombinedInput IRQ aggregation,\npinmux-as-data, ApplySVD + silicon-behavior Tags", {}),
    ("Boot-log warnings show model coverage: RCC unhandled bits, SVD-served registers — labeled, not silent", {}),
], y=1.55, size=15.5, h=3.3)
callout(s, "Renode ships ZERO Infineon/Cypress platforms (verified). The CYT2B7 chip file is the SimDisp deliverable —\nbuilt with the same syntax you have just watched work.", 0.55, 5.3, 12.3, 1.15)

s = S("Roadmap — from Hello World to the MAX96754")
bullets(s, [
    ("1.  DONE — Step 11: SCB front-end + I2C bus + mock deserializer at 0x40, all PASS-ing (hello_i2c.resc)", {"bold": True}),
    ("2.  The MAX96754 register model takes the mock's seat — register-accurate Python in the same shared engine;\nthe SCB front-end and firmware stay unchanged", {}),
    ("3.  Sequence checks become assertable: Step 10 provides the in-simulation time base, Step 11 the I2C traffic —\n\u201cwas register 0x0A written inside the datasheet window after unlock?\u201d (HSIS ordering)", {}),
    ("4.  Headless CI: the whole session is scriptable — renode --console one-liners → Robot Framework regression", {}),
], y=1.6, size=16, h=3.9)
callout(s, "Deterministic time turns \u201cconfig written too early after lock\u201d from a board-lab mystery into a repeatable, assertable test.", 0.55, 5.8, 12.3, 1.0)

s = S("Takeaways")
bullets(s, [
    ("4 firmware images, 1 platform file, 0 custom compiled models — Python hooks carry all custom semantics", {"bold": True}),
    ("The bring-up fundamentals, proven in simulation: boot flow → peripheral interrupt → OsTick → serial driver", {}),
    ("Driver register code ports to CYT3DL by changing one #define — the SCB map is the real one (cyip_scb.h)", {}),
    ("Everything you saw runs headless — the demos are CI tests in miniature", {}),
    ("Guide: Renode_HelloWorld_Guide.md — every command and output verified on Renode 1.17.1", {}),
], y=1.6, size=17, h=3.6)
callout(s, "Next step: the MAX96754 register model in the mock's seat — then the backlight and TFT.", 0.55, 5.6, 12.3, 0.9)
tf = tb(s, 0.55, 6.6, 12.3, 0.4)
para(tf, "Questions — or straight into the Monitor for a live playground.", size=14, color=GRAY, first=True)

prs.save("Renode_Tutorial.pptx")
print("Saved Renode_Tutorial.pptx with", len(prs.slides.slides if hasattr(prs.slides, 'slides') else prs.slides._sldIdLst), "slides")

# Renode "Hello World" — Step-by-Step Exploration Guide

**Project:** `D:\TL_work\work\SimDisp\renode_hello\`
**Goal:** Get a bare-metal Cortex-M4 Hello World running in Renode, understand every moving part, and build the foundation for simulating the MAX96754 deserializer / backlight / TFT later.
**All commands in this guide verified against the official Renode repo and docs (master, Nov 2026).**

---

## 1. Mental model

| Artifact | Analogy to your world |
|---|---|
| `.repl` file | Board Support Package as text — memory map + peripherals ("mini Traveo II") |
| `.resc` file | Startup script — what you'd otherwise type on a debugger CLI |
| Monitor | Renode prompt `(machine-0)` — like a JTAG debugger shell, but better |
| ELF | Your unmodified cross-compiled binary — the same file you would flash |

Key concept: **virtual time**. When the emulation is paused, time is frozen.
Virtual time is deterministic and reproducible — no wall-clock drift, no
"it worked yesterday" — this is exactly what sequence/HSIS timing checks need.

The project folder already contains the 12 files:

| File | Role |
|---|---|
| `hello.repl` | Custom Cortex-M4 platform: CPU + NVIC + flash @ 0x00000000 + RAM @ 0x20000000 + PL011 UART @ 0x40000000 + SCB-style I2C front-end @ 0x40020000 (mock slave at 0x40 behind it) |
| `main.c` | ~90 lines: vector table, reset handler (clears `.bss`), polled UART driver, heartbeat loop |
| `hello.ld` | Linker script matching the `.repl` memory map |
| `hello.resc` | 7-line startup script: create machine -> load platform -> open analyzer -> load ELF -> run |
| `main_irq.c` | Interrupt-mode UART test (Step 8): vector slot [16] + ISR, NVIC ISER, PL011 IMSC/MIS/ICR, TX one-char-per-IRQ, RX ring buffer, WFI idle, PASS/FAIL report |
| `hello_irq.resc` | Startup script for `hello_irq.elf` — same platform (`hello.repl`) |
| `main_tick.c` | SysTick / CPU-tick test (Step 10): self-calibrating 100 Hz OsTick on vector slot [15], live rate adjustment via RVR + `sysbus.nvic Frequency`, WFI idle |
| `hello_tick.resc` | Startup script for `hello_tick.elf` — same platform (`hello.repl`) |
| `main_i2c.c` | SCB-style I2C master test (Step 11): Infineon SCB register map (cyip_scb.h), polled master driver, write/read/NACK transactions against the mock deserializer at 0x40, live `prime` interaction |
| `hello_i2c.resc` | Startup script for `hello_i2c.elf`: includes the SCB model, installs the two hooks, primes the mock, defines the `prime` command |
| `scb_i2c_model.py` | The SCB I2C register model (Step 11): all register semantics; imported by both hooks; shares state via `sys.modules`; `prime()` API for the mock read side |
| `hello.svd` | CMSIS-SVD register map for the VS Code PERIPHERALS view (Steps 9-11): UART0 + NVIC incl. SysTick CSR/RVR/CVR/CALIB + SCB0, offsets and bit fields matching `main_irq.c`, `main_tick.c` and `main_i2c.c` |

---

## 2. Step 1 — Install (one-time)

### 2.1 Renode

1. Download the Windows installer from the stable releases:
   https://github.com/renode/renode/releases/latest (file `*.msi`)
   - Nightly builds also exist at https://builds.renode.io (`renode-latest.setup.exe`) — use stable for this guide.
2. Run the installer. It adds a Desktop/Start Menu icon **and an entry to PATH**
   (you can pick during installation).
3. Renode needs **.NET >= 10**. If it complains on first launch, install the
   .NET 10 runtime from https://dotnet.microsoft.com and retry.

Verify — open a new PowerShell:

```powershell
renode --version
```

Expected: prints the Renode version and exits.

### 2.2 Arm GNU Toolchain (arm-none-eabi-gcc)

1. Download from https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads
   - Windows (mingw-w64-i686) hosted cross toolchain, AArch32 bare-metal target
2. Run the installer (or unzip), then add its `bin` folder to PATH:
   - Settings -> System -> About -> Advanced system settings -> Environment Variables
   - Edit `Path` -> add e.g. `C:\Program Files (x86)\Arm GNU Toolchain arm-none-eabi\<version>\bin`
3. Open a **new** PowerShell and verify:

```powershell
arm-none-eabi-gcc --version
```

Note: your GHS toolchain could also build this ELF; GNU is used here only to
keep the sandbox independent of licensed project tooling.

---

## 3. Step 2 — Build the firmware

```powershell
cd D:\TL_work\work\SimDisp\renode_hello
arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -ffreestanding -nostdlib -O1 -g -T hello.ld main.c -o hello.elf "-Wl,--gc-sections" "-Wl,--build-id=none" "-Wl,-Map=hello.map"
```

What the flags mean:

| Flag | Why |
|---|---|
| `-mcpu=cortex-m4 -mthumb` | match the CPU defined in `hello.repl` |
| `-ffreestanding -nostdlib` | no host headers, no libc, no startup files — we provide our own |
| `-T hello.ld` | use our memory map |
| `-Wl,--gc-sections` | drop unreferenced code |
| `-Wl,--build-id=none` | prevents a `.note` section from landing at 0x0 and shifting the vector table |
| `-g` | debug symbols (needed for `FindSymbolAt`, GDB) |

Success = `hello.elf` (and `hello.map`) appear in the folder, no errors.

Optional sanity check of the layout:

```powershell
arm-none-eabi-objdump -h hello.elf
```

`.isr_vector` must be at address `0x00000000` inside `.text`.

---

## 4. Step 3 — Run in Renode

```powershell
cd D:\TL_work\work\SimDisp\renode_hello
renode
```

Start Renode **from this project folder** — every `@path` inside a script
resolves against the directory `renode` was launched from, **not** the
script's own location. This is the #1 first-run trap (verified on 1.17.1:
launched from elsewhere, even passing the absolute path of `hello.resc`,
fails on `@hello.repl` with "Could not find file").

The Renode Monitor window opens. Then:

```
(monitor) s @hello.resc
```

(`s` = **s**tart-script shortcut: includes the script *and* starts emulation.
`i @hello.resc` would only include it — you would then type `start` yourself.)

**Expected result:** a "UART analyzer" window opens showing:

```
=== Hello from Renode! Cortex-M4 + PL011 ===
SimDisp tutorial - bare metal, no HAL

heartbeat = 0x00000000
heartbeat = 0x00000001
heartbeat = 0x00000002
...
```

You are running your own bare-metal firmware on a virtual Cortex-M4 board
that does not physically exist.

If Renode was already started from another folder: exit it (`quit`) and
relaunch from the project folder. Passing the absolute path of `hello.resc`
only fixes finding the script itself — `@hello.repl` / `@hello.elf` inside
it still resolve against the launch folder and will fail.

---

## 5. Step 4 — Understand what just happened (boot flow)

1. `mach create` created `machine-0` and switched the Monitor to it.
2. `machine LoadPlatformDescription @hello.repl` instantiated: Cortex-M4 CPU,
   NVIC at 0xE000E000, 512K flash at 0x0, 128K RAM at 0x20000000, PL011 UART
   at 0x40000000 (with its interrupt line wired to NVIC input 0).
3. `sysbus LoadELF @hello.elf` wrote the ELF's loadable sections into flash/RAM.
4. Renode's Cortex-M behaves like real silicon after reset:
   - finds the vector table at the **lowest loaded section** of the ELF (0x0)
   - loads **MSP** from `vectors[0]` = 0x20020000 (top of RAM, from `hello.ld`)
   - loads **PC** from `vectors[1]` = `Reset_Handler`
5. `Reset_Handler` clears `.bss`, calls `main()`.
6. `uart_init()` enables the PL011 (`IBRD`/`FBRD` baud, `LCR_H` = 8 data bits,
   then `UARTCR = UARTEN | TXE`); `main()` writes characters to the data
   register and the model forwards them to the analyzer window. The model
   rejects DR writes while UARTEN is 0 — exactly like the real PL011.

Lesson: the firmware is **unmodified** — the same ELF could be flashed to real
hardware with the same memory map.

---

## 6. Step 5 — Explore the Monitor (do these while it runs)

Freeze and inspect:

```
(machine-0) pause
(machine-0) sysbus.cpu PC
(machine-0) sysbus FindSymbolAt `sysbus.cpu PC`
```

Expected: a PC value, then the symbol it belongs to (`main`, `uart_puts`, ...).

Note: the `` ` `` characters are **backticks** (key left of `1`), not quotes.
They are Renode's command substitution — the inner command runs first and
its result is spliced into the command line. Typing `'sysbus.cpu PC'` with
quotes instead passes the literal text and fails with
"Parameters did not match the signature". `GetSymbolAddress` additionally
needs its argument in double quotes, e.g. `"heartbeat"`.

Inspect the machine:

```
(machine-0) peripherals
(machine-0) peripherals uart
```

`peripherals` prints your whole memory map — your `.repl` made visible.

Live memory peek/poke (PL011 flag register, then RAM):

```
(machine-0) sysbus ReadDoubleWord 0x40000018
(machine-0) sysbus WriteDoubleWord 0x20000000 0xDEADBEEF
(machine-0) sysbus ReadDoubleWord 0x20000000
```

Watch the C variable `heartbeat` live (backticks = command substitution):

```
(machine-0) sysbus ReadDoubleWord `sysbus GetSymbolAddress "heartbeat"`
```

Run it twice — the value increments.

Step instruction-by-instruction:

```
(machine-0) sysbus.cpu ExecutionMode SingleStepBlocking
(machine-0) sysbus.cpu Step
(machine-0) sysbus.cpu Step
(machine-0) sysbus.cpu ExecutionMode Continuous
(machine-0) start
```

Reset the whole world and re-run:

```
(machine-0) Clear
(monitor) path add @D:/TL_work/work/SimDisp/renode_hello
(monitor) s @hello.resc
```

The `path add` line is required on Renode 1.17.1 (verified): `Clear` resets
the internal `@`-search PATH back to its default (`C:\Program Files\Renode`),
dropping your project folder — without re-adding it, every relative `@path`
afterwards fails with "File does not exist". `path add` prepends a directory
to the search PATH; `help path` shows the current value. This also means a
Renode started via the desktop icon can be pointed at the project with one
`path add` instead of relaunching.

---

## 7. Step 6 — GDB over the emulation (optional but recommended)

⚠️ **The trap (verified on 1.17.1):** `main()` executes exactly once, right
after reset. If the world is already running (`s @hello.resc`), `main` has
long passed by the time GDB attaches — `break main` + `continue` then runs
the heartbeat loop forever and gdb never returns. Press `Ctrl+C` in gdb to
interrupt and get the prompt back.

### Option A — debug the already-running world

Break on a **recurring** location instead of `main`:

```
(gdb) target remote :3333
(gdb) break uart_puthex
(gdb) continue
Breakpoint 1, uart_puthex (v=262) at main.c:84
(gdb) print heartbeat
$1 = 263
(gdb) bt
#0  uart_puthex (v=262) at main.c:84
#1  main () at main.c:101
```

(Attaching halts the CPU wherever it happens to be — here the heartbeat
delay loop, `main+114`.)

### Option B — debug from reset (so `break main` works)

Start the GDB server **before the firmware ever runs**. If the world is
already running, reset it first — recreate the machine but **do not type
`start`**:

```
(machine-0) Clear
(monitor) path add @D:/TL_work/work/SimDisp/renode_hello
(monitor) mach create
(machine-0) machine LoadPlatformDescription @hello.repl
(machine-0) sysbus LoadELF @hello.elf
(machine-0) machine StartGdbServer 3333 true
```

(`true` = the emulation stays halted when gdb connects; gdb's `continue`
starts it — verified.)

In a second PowerShell:

```powershell
cd D:\TL_work\work\SimDisp\renode_hello
arm-none-eabi-gdb hello.elf
```

```
(gdb) target remote :3333
Reset_Handler () at main.c:32       <- CPU halted at reset, nothing ran yet
(gdb) break main
(gdb) continue
Breakpoint 1, main () at main.c:93
(gdb) print heartbeat
$1 = 0
(gdb) step
```

Renode also supports **reverse execution** — `reverse-continue`,
`reverse-step` — enabled with `reverseExecMode true` in the Monitor.
When halted at a breakpoint, **virtual time does not advance**, so no
watchdog fires and no peripheral state changes while you inspect.

---

## 8. Step 7 — Source-level debugging in VS Code (Cortex-Debug + Renode's GDB stub)

The same GDB stub as Step 6, but with a GUI front-end instead of the raw
gdb CLI: breakpoints set by clicking in `main.c`, source-level F10/F11
stepping, variable tooltips, a register pane — your normal single-step
debug loop (UDE/TRACE32-style), except the "probe" is Renode and the
target is a machine that does not exist.

| gdb CLI (Step 6) | VS Code equivalent |
|---|---|
| `break uart_puthex` | click in the margin next to a line in `main.c` |
| `continue` | F5 |
| `next` | F10 — step over |
| `step` | F11 — step into |
| `finish` | Shift+F11 — step out |
| `print heartbeat` | hover over `heartbeat`, or add it to the Watch pane |
| `bt` | Call Stack pane |
| `info registers` | REGISTERS pane → Cortex Registers |
| raw gdb always available | Debug Console, commands prefixed with `-exec` |

### 8.1 One-time setup

1. Install VS Code: https://code.visualstudio.com (yours is already on
   PATH — `code` works from PowerShell).
2. Extensions view (**Ctrl+Shift+X**) → search **Cortex-Debug** →
   Install (publisher *marus25*). The C/C++ extension is optional —
   IntelliSense only, not needed for debugging.
3. Open the project folder: **File → Open Folder...** →
   `D:\TL_work\work\SimDisp\renode_hello` (or run `code .` from that
   folder in PowerShell). This exact folder — DWARF stores compile-time
   source paths, so the editor can only highlight source it can match
   (see Troubleshooting).
4. Debug configuration — `.vscode\launch.json`. The file already ships
   with the project folder; to recreate it: Run and Debug view
   (**Ctrl+Shift+D**) → "create a launch.json file." → **Cortex
   Debugger** → replace the generated content with:

```json
{
    "version": "0.2.0",
    "inputs": [
        {
            "type": "pickString",
            "id": "elfChoice",
            "description": "Which firmware do you want to debug?",
            "options": ["hello.elf", "hello_irq.elf", "hello_tick.elf", "hello_i2c.elf"],
            "default": "hello.elf"
        }
    ],
    "configurations": [
        {
            "name": "Renode debug (choose ELF)",
            "type": "cortex-debug",
            "request": "launch",
            "servertype": "external",
            "executable": "${workspaceFolder}/${input:elfChoice}",
            "svdFile": "${workspaceFolder}/hello.svd",
            "gdbPath": "arm-none-eabi-gdb",
            "gdbTarget": "localhost:3333",
            "runToEntryPoint": "main",
            "showDevDebugOutput": "none"
        }
    ]
}
```

| Field | Why |
|---|---|
| `inputs` (pickString) | F5 opens a picker: debug `hello.elf` (Step 7), `hello_irq.elf` (Step 8) or `hello_tick.elf` (Step 10); **Enter accepts the default**. There is no "default config" tag in VS Code — it merely remembers the last selection — a picker cannot silently start the wrong firmware mid-presentation |
| `servertype: external` | the GDB server (Renode) is already running — VS Code must connect, never try to spawn OpenOCD/J-Link/pyOCD |
| `executable` | `${input:elfChoice}` resolves to the picked ELF — its DWARF info (`-g`, Step 2) is where breakpoints and variables resolve from |
| `svdFile` | drives the PERIPHERALS register trees (Step 9) — all three ELFs share `hello.svd` |
| `gdbPath` | `arm-none-eabi-gdb.exe` ships with the Step 1 toolchain (yours: `D:\softwares\arm-gnu-toolchain-15.3\bin`) |
| `gdbTarget` | host:port of Renode's stub — must match `machine StartGdbServer 3333` |
| `runToEntryPoint: main` | connect → temporary breakpoint at `main` → continue → you halt at main's first statement |

### 8.2 Prepare the target (Renode side) — every debug session

The Step 6 trap applies here too: `main` executes exactly once after
reset, so the machine must be loaded but **not started** when VS Code
connects. Do **not** use `s @hello.resc` — it ends with `start`.

PowerShell, launched from the project folder (Step 3 `@`-path rule):

```powershell
cd D:\TL_work\work\SimDisp\renode_hello
renode
```

In the Monitor:

```
(monitor) mach create
(machine-0) machine LoadPlatformDescription @hello.repl
(machine-0) sysbus LoadELF @hello.elf
(machine-0) showAnalyzer sysbus.uart
(machine-0) machine StartGdbServer 3333 true
```

Stop there — no `start` (same as Step 6 Option B). The analyzer window
opens immediately but stays empty: virtual time is frozen until gdb says
`continue`.

If your Renode session already contains a running world: `Clear`, then
`path add @D:/TL_work/work/SimDisp/renode_hello` (Step 5 trap), then the
five lines above.

Debugging `hello_irq.elf` or `hello_tick.elf` instead? Swap only the ELF
line above (`sysbus LoadELF @hello_irq.elf` / `@hello_tick.elf`) and pick
the same ELF at the VS Code F5 prompt. Two places, one rule: the ELF gdb
reads symbols from and the ELF loaded into the machine must be the same —
otherwise breakpoints resolve against the wrong addresses and the
"halted at main" you see is a different `main` than the one running.

### 8.3 First F5

1. Open `main.c`, click in the editor margin next to line 101
   (`uart_puthex(heartbeat++);`) — a red breakpoint dot appears.
2. Press **F5** (Run → Start Debugging); confirm `hello.elf` in the picker
   (Enter accepts the default).
3. Expected:
   - the debug toolbar appears top-center (continue / step / restart / stop)
   - the editor halts at the first statement of `main` — `runToEntryPoint`
     put a temporary breakpoint there; the Debug Console shows the gdb
     transcript including `target remote localhost:3333`
   - **Call Stack**: `main`
   - **Variables** pane: `main` has no locals (`heartbeat` is global —
     hover it, or use the Watch pane)

### 8.4 The step-by-step debugging checklist

1. **Step over — F10.** Press F10 repeatedly: the highlight walks through
   `uart_init()`, the banner `uart_puts()` lines, `heartbeat = 0;`, then
   the loop (`100 → 101 → 102 → 103`). The analyzer window fills in as
   each `uart_puts` completes. `-O1` may occasionally jump a line —
   that's the optimizer, not a malfunction.
2. **Step into — F11.** With the highlight on `uart_puthex(heartbeat++);`
   press F11: the Call Stack gains a second frame, `uart_puthex` —
   shown greyed/marked inline. At `-O1` GCC inlined it (verify: no
   `uart_puthex` symbol in `objdump -d hello.elf` — the hex loop lives
   inside `main`), but gdb reconstructs the frame from DWARF inline
   information. That's also why Step 6's `break uart_puthex` reported
   `uart_puthex (v=262) at main.c:84` — an inline frame, not a `bl`.
3. **Step out — Shift+F11.** The rest of `uart_puthex` runs; you halt
   back in `main`.
4. **Watch — hover / Watch pane.** Hover `heartbeat` in main.c: tooltip
   with its current value. Right-click → *Add to Watch* to pin it; the
   value refreshes at every halt.
5. **Continue — F5.** Halt on the line-101 breakpoint once per loop
   iteration. F5 repeatedly and watch `heartbeat` count `0, 1, 2, ...`
   while the analyzer prints one `heartbeat = 0x..` line per continue —
   the recurring-breakpoint trick from Step 6 Option A, in GUI form.
6. **Registers.** Expand **REGISTERS → Cortex Registers** in the Debug
   sidebar: r0–r15, PC, xPSR, MSP, PSP. Check `MSP = 0x20020000` —
   exactly the `_estack` value Renode loaded from `vectors[0]` at boot
   (Step 4). F10 a few times and watch PC and the argument registers
   change.
7. **Disassembly.** Right-click in the editor → **Open Disassembly
   View**: C lines interleaved with the real Thumb-2 instructions.
   Stepping while this view is focused works instruction-by-instruction
   (gdb `stepi`/`nexti`). Interesting at `-O1`: no `bl uart_puthex`
   anywhere — the call was inlined; only `uart_putc` and `uart_puts` are
   real `bl` targets.
8. **Raw gdb under the GUI.** The Debug Console evaluates expressions
   (`heartbeat`) and, with the `-exec` prefix, accepts any command from
   Step 6:

   ```
   -exec print/x heartbeat
   -exec x/8wx &heartbeat
   -exec info registers
   ```

9. **Memory browser (optional).** Ctrl+Shift+P → "Cortex-Debug: View
   Memory" → address `0x20000000` — a hex/ASCII dump refreshed at each
   halt. (The *Peripherals* tree needs an SVD file — `hello.svd` (Step 9)
   fills it with the UART0/NVIC register trees.)

While you sit halted at any breakpoint, **virtual time is frozen** —
Step 6's promise holds in the GUI too: nothing changes state behind your
back, and the 1M-iteration delay loop costs zero wall-clock time on
continue.

### 8.5 Ending / restarting — Renode-specific behavior

- **Shift+F5** disconnects gdb. The Renode machine survives; the Monitor
  still answers (`sysbus.cpu PC`, `start`, `pause`), so you can let the
  heartbeat run free in the analyzer after the session.
- **The green Restart button does not reset the target.** It only re-runs
  gdb; with an external GDB server there is no `monitor reset`, and
  `main` can never be hit a second time — it executes once per machine
  creation. For a fresh from-reset debug session: Shift+F5, redo section 8.2
  in the Monitor (`Clear`, `path add`, the five lines), then F5.
- VS Code and the Monitor are not exclusive — while halted at a VS Code
  breakpoint you can still `sysbus ReadDoubleWord` from the Renode
  prompt; both talk to the same machine.

---

## 9. Troubleshooting

| Symptom | Fix |
|---|---|
| `renode` not recognized | PATH not refreshed — open a new PowerShell, or re-run installer and tick the PATH option |
| Could not load `hello.repl` / `hello.elf` | Renode was started from a different folder — `@` paths in scripts resolve against renode's launch directory. Exit (`quit`) and relaunch from the project folder |
| `DATA register cannot be written to; UARTEN is disabled!` | Firmware wrote the PL011 data register before enabling it — `uart_init()` must set `UARTCR = UARTEN \| TXE` (after IBRD/FBRD/LCR_H) before any DR write; Renode 1.17 enforces this like real silicon |
| `Parameters did not match the signature` | Backticks were replaced by quotes — command substitution needs real backticks: `` `sysbus.cpu PC` ``; and `GetSymbolAddress "heartbeat"` needs double quotes around the symbol name |
| After `Clear`: `File does not exist: hello.resc` | `Clear` resets Renode's internal `@`-search PATH to the default — re-add the project folder first: `path add @D:/TL_work/work/SimDisp/renode_hello` |
| gdb `continue` never returns after `break main` | `main` already ran before you attached — attach halts mid-heartbeat-loop. Break on a recurring spot (`break uart_puthex`) or debug from reset without `start` (see Step 6) |
| No UART output | The analyzer window opened behind the Monitor — check the taskbar. Also verify with `peripherals uart` that `uart` exists at 0x40000000 |
| Nothing executes / blank PC | Rebuild and check `objdump -h`: `.isr_vector` must be the lowest section (see Step 2 note on `--build-id=none`) |
| `sysbus LoadELF` "no loadable sections" | You compiled without `-T hello.ld` — rebuild with the full command |
| Renode won't start, mentions dotnet | Install the .NET 10 runtime (see Step 1) |
| VS Code: "Failed to connect" / connection refused | `machine StartGdbServer 3333 true` was not run in the Monitor (or the port differs from `"gdbTarget"`) — start the GDB server, then F5 again |
| cortex-debug cannot find gdb | `arm-none-eabi-gdb.exe` not on PATH — or put the full path in `"gdbPath"`, e.g. `D:\\softwares\\arm-gnu-toolchain-15.3\\bin\\arm-none-eabi-gdb.exe` |
| F5 connects but `main` is never hit | the world was already running when VS Code attached — `main` runs once at reset (Step 6 trap). Recreate the machine without `start` (Step 7 §8.2) or break in the loop (line 101) instead |
| Breakpoints hollow / "no symbols loaded" | `hello.elf` was built without `-g` — rebuild with the full Step 2 command |
| Stepping works but no source highlight in main.c | VS Code opened a different folder than the one the ELF was built in — File → Open Folder → the project folder itself |
| VS Code launch fails during `load` | add `"load": false` to the launch configuration — Renode already loaded the ELF via `sysbus LoadELF` |
| F11 never enters `uart_puthex` as a separate frame | inlining at `-O1` — it is folded into `main`; rebuild with `-O0` for textbook call/return stepping, or use the disassembly view |
| Typed into the analyzer window but `hello_irq` receives nothing | the analyzer window is **output-only** — inject RX chars from the Monitor: `sysbus.uart WriteChar 0x41`, or `uart_connect sysbus.uart` for an interactive session |
| `hello_irq` RX interrupt only fires after 8 characters | you set `fifoSize: 16` in `hello.repl` — the default RX trigger is 1/2 FIFO (8 chars); leave `fifoSize` unset for per-char interrupts, or program IFLS |
| `hello_irq` hangs after "arming TX interrupt" | the TX IRQ storm never started — check `[T1]` says PASS (NVIC ISER) and that the vector table entry `[16]` is `UART0_IRQHandler` (`arm-none-eabi-objdump -s -j .text hello_irq.elf` shows it at 0x40) |
| PERIPHERALS view missing or empty | launch config has no `"svdFile"` (or wrong path) — check the Debug Console at F5 for an SVD load error; `hello.svd` ships with the project (Step 9) |
| Watch pane: `<-var-create: unable to create variable object` | the whole string is evaluated as C by gdb — trailing annotation text or an `expression, label` suffix (a JavaScript-debugger-only feature) makes it invalid; enter the plain expression, or build with `-g3` and watch `UART_MIS` by name (Step 9) |
| T4 chars vanish while the PERIPHERALS view is open | `UART0.DR` is expanded — the view re-reads every expanded register at each halt, and each DR read pops the RX FIFO (`fifoSize=1`); collapse DR (Step 9) |
| stm32f4 demo (Step 12): no UART output | the console is on **`uart4`** — the `.resc` runs `showAnalyzer sysbus.uart4`; on first run the ~435 KB ELF downloads from the URL inside the script, give it a few seconds before expecting boot messages |
| `hello_tick` prints nothing after "[K1] ... armed" | SysTick never fires — RVR must be written BEFORE `CSR = ENABLE \| TICKINT` (with RVR=0 the model logs "won't be started as long as the reload value is zero" and refuses), write `SYST_CVR = 0` once to start the first period, and check vector slot [15] is `SysTick_Handler` (`bad_exc` counting up in the report line = wrong slot) |
| `sysbus.nvic SysTickFrequency 1000000` → "does not provide a field, method or property" | not a runtime property on 1.17.1 — set the tick clock live with `sysbus.nvic Frequency <hz>`, or pin it at machine build via `systickFrequency:` in `hello.repl` |
| `sysbus.cpu PerformanceInMips 25` does not slow the tick | by design: the model clocks the CPU and the NVIC systick independently — the tick follows `sysbus.nvic Frequency` only (on real silicon CLKSOURCE=1 ties the tick to the CPU clock; see Step 10) |
| `hello_i2c`: SCB registers read as the last value written (or 0), hooks never fire for the CPU | `hello.repl` backs scb0 with `Python.PythonPeripheral` — if it is `Memory.MappedMemory`, tlib CPUs take a native fast path that bypasses bus hooks: Monitor accesses fire them, CPU accesses silently do not (verified on 1.17.1, see Step 11 §13.1) |
| `No such command or device: prime` | the `prime` command is defined by `hello_i2c.resc` — start with `s @hello_i2c.resc` (or `include` it first) |
| `hello_i2c`: primed 2+ bytes, reads return only the first, the rest lost | by design: the model clocks ALL primed bytes into the RX FIFO at M_START; the driver's per-transfer `RX_FIFO_CTRL.CLEAR` then discards the unread ones — exactly like clearing a hardware FIFO after a receive. Read as many bytes as you prime per transfer |
| PERIPHERALS view: SCB0 register values look wrong after halts | `SCB0.RX_FIFO_RD` pops the FIFO on every read and the view re-reads expanded registers at each halt — leave it collapsed (same trap as `UART0.DR`) |

---

## 10. Step 8 — Interrupt-mode UART test (`hello_irq`)

`main.c` prints by *polling* FR — no exception ever happens. `main_irq.c`
verifies the other half of the machine: **the interrupt path**, the exact
checklist an MCAL team runs when bringing up Irq/UART on new silicon
(NVIC enable -> vector fetch -> ISR entry -> mask/acknowledge -> wakeup).

| Test | Mechanism verified |
|---|---|
| T0 | PL011 TXRIS already pending after `UARTEN` (raw int status readable) |
| T1 | NVIC `ISER0` write/readback at `0xE000E100` enables IRQ 0 |
| T2 | Vector fetch from slot **[16]**, ISR entry/exit, tail-chaining: a whole line is transmitted **one char per interrupt**, driven only by the ISR |
| T3 | `IMSC` mask + `ICR` clear stop the level IRQ (MIS/RIS read back 0) |
| T4 | RX interrupt: chars injected from the Monitor land in the ISR's ring buffer; `WFI` sleep + wake-on-interrupt |

Build (one flag differs from Step 2: the source/output names):

```powershell
cd D:\TL_work\work\SimDisp\renode_hello
arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -ffreestanding -nostdlib -O1 -g -T hello.ld main_irq.c -o hello_irq.elf "-Wl,--gc-sections" "-Wl,--build-id=none" "-Wl,-Map=hello_irq.map"
```

Run exactly like the polling example (same `hello.repl` platform):

```
(monitor) s @hello_irq.resc
```

Expected analyzer output (verified on 1.17.1):

```
=== Renode interrupt-mode UART test (Cortex-M4 + PL011 + NVIC) ===
[T0] RIS after uart_init = 0x00000020 (TXRIS=0x20 expected)
[T1] NVIC ISER0 readback = 0x00000001 (0x00000001 expected) -> PASS
[T2] arming TX interrupt (IMSC=TXIM), message follows:
*** this line was transmitted by the TX interrupt handler, one char per IRQ ***
[T2] TX IRQs served = 82 (expected 81+1 = 82), tx_done=1 -> PASS
[T3] RIS=0x00000000 MIS=0x00000000 (both 0 expected) -> PASS
[T4] RX interrupt armed. Waiting in WFI for injected chars...
idle: WFI (rx_irqs=0, tx_irqs=82, unexpected_exceptions=0)
```

**The message itself is the T2 proof**: `main` never writes a character of it —
every one of the 81 chars leaves flash through `UART0_IRQHandler`, once per
exception (the 82nd IRQ finds the buffer empty, masks `IMSC.TXIM` and sets
`tx_done`, which is precisely how a real PL011 TX-empty interrupt driver
terminates).

**Inject RX characters** — the analyzer window is *output-only*; input comes
from the Monitor:

```
(machine-0) sysbus.uart WriteChar 0x41
```

or interactively (all Monitor modes, `<ESC>` twice to leave):

```
(machine-0) uart_connect sysbus.uart
```

Each injected char wakes the core from `WFI` and produces:

```
[T4] RX irq #1 char=0x00000041 MIS now=0x00000000
idle: WFI (rx_irqs=1, tx_irqs=82, unexpected_exceptions=0)
```

`MIS now=0` is the level-interrupt lesson: reading `DR` drains the FIFO below
the trigger point and de-asserts the line — no ICR needed for RX, unlike TX.

PL011 model facts this firmware relies on (all verified against the Renode
source, `PL011.cs` — the same checks would catch a *model* bug before it
wasted a week of "hardware debugging"):

| Model behavior | Consequence for the driver |
|---|---|
| `UARTEN` 0->1 asserts TXRIS | TX IRQ fires immediately when unmasked, before any DR write |
| DR write transmits instantly, re-asserts TXRIS | one char per IRQ; the IRQ driver runs as a tail-chained storm |
| RX int is level: `FIFO count >= trigger` | 1 char with the default `fifoSize=1` (hello.repl); if you ever set `fifoSize: 16`, the 1/2 trigger means an IRQ only after **8** chars |
| `ICR` clears raw status bit-by-bit | TX needs explicit clear; RX clears itself via DR read |

The whole test is scriptable headless — UART output goes to the log in
`--console --disable-gui` mode, and `WriteChar` is the injection point.
Verified command (this is the CI/Robot pattern in miniature):

```powershell
renode --console --disable-gui -e "s @hello_irq.resc" -e "sleep 3" -e "sysbus.uart WriteChar 0x41" -e "sleep 1" -e "sysbus.uart WriteChar 0x42" -e "sleep 1" -e "quit"
```

Debugging the ISR is the same GDB flow as Step 6/7: `break UART0_IRQHandler`,
then `continue` — you halt in handler mode on the MSP (`bt` shows
`UART0_IRQHandler`), and the T2 count tells you exactly how many exceptions
executed. `unexpected_exceptions` counting up in the idle line means a vector
went to `Default_Handler` — on real bring-ups that's the classic "wrong IRQ
slot" or "missed revector" bug, caught here in seconds instead of board-lab days.
Step 9 adds register-level eyes on exactly this flow — named IMSC/MIS/RIS and
the NVIC banks in VS Code's PERIPHERALS view.

## 11. Step 9 — Peripheral registers in the debugger (SVD + PERIPHERALS view)

Steps 6–8 watched **C variables**. The question that actually eats bring-up
days sits one level lower: *what does the peripheral say* — the value
`UART_MIS` holds **before** the ISR copies it into `mis`, what `RIS` is
before `ris_after` latches it. Every read the debugger issues travels
through the same Renode model the CPU uses, and at a halt virtual time is
frozen (Step 6) — so the register state you see is exactly what the next
instruction would fetch. No race between halt and display.

### 11.1 Raw-address watch expressions (no extra files)

The PL011 and NVIC are memory-mapped, and the Watch pane accepts any C
expression — so addresses work directly:

| To watch | Watch-pane expression |
|---|---|
| UART masked int status (MIS) | `*(volatile unsigned long *)0x40000040` |
| UART raw int status (RIS) | `*(volatile unsigned long *)0x4000003C` |
| UART interrupt mask (IMSC) | `*(volatile unsigned long *)0x40000038` |
| NVIC enable state (ISER0) | `*(volatile unsigned long *)0xE000E100` |

Values refresh at every halt. Debug Console one-liner — dumps
IMSC/RIS/MIS/ICR (offsets 0x38/0x3C/0x40/0x44) in a single line:

```
-exec x/4wx 0x40000038
```

⚠️ **Trap 1 — the whole string is parsed as C.** The expression reaches gdb
verbatim. A trailing annotation (`... 0x40000040 (MIS)`) or an attempted
label (`..., MIS`) is not valid C, and gdb answers
`<-var-create: unable to create variable object`. The `expression, name`
rename is a VS Code *JavaScript* debugger feature — cortex-debug does not
support it. Enter the plain expression; it doubles as its own label.

⚠️ **Trap 2 — debugger reads have side effects, like any CPU read.** Safe to
watch freely: FR, RIS, MIS, IMSC, every NVIC bank. Not safe: reading **DR
pops the RX FIFO**, and with `fifoSize=1` (hello.repl) one read eats the
character before the ISR gets it. Look at DR once, on purpose — never leave
`*(volatile unsigned long *)0x40000000` parked in the Watch pane.

**Alternative: build with `-g3`.** Swap `-g` for `-g3` in the Step 8 build
command (no other change) and DWARF also carries the `#define`s: `UART_MIS`,
`UART_RIS`, `NVIC_ISER0`... become legal, self-documenting watch expressions
— and in raw gdb, `p/x UART_MIS` works too.

### 11.2 `hello.svd` — a named register tree for a machine that has none

On real silicon the debugger's peripheral window is driven by the vendor's
**SVD file** (CMSIS standard: XML, peripheral → register → bit field). A
platform invented in `hello.repl` has no vendor — so the project writes its
own. `hello.svd` describes exactly the two blocks the firmware talks to,
with bit fields only where `main_irq.c` has them (all addresses
cross-checked against the `#define`s):

- **UART0 @ 0x40000000** — DR, FR, IBRD, FBRD, LCRH, CR, IFLS, IMSC, RIS, MIS, ICR
- **NVIC @ 0xE000E000** — SYST_CSR/RVR/CVR/CALIB (Step 10), ISER0, ICER0, ISPR0, ICPR0, IABR0
- **SCB0 @ 0x40020000** — CTRL, I2C_CTRL, I2C_STATUS, I2C_M_CMD, TX/RX FIFO CTRL/STATUS/WR/RD, INTR_M, INTR_M_MASKED (Step 11 — needs the `hello_i2c.resc` hooks installed, else every register reads 0)
- IMSC/RIS/MIS/ICR: RX=4 / TX=5 · FR: TXFF=5 · CR: UARTEN/TXE/RXE = 0/8/9 · LCRH: WLEN = 6:5
- SYST: ENABLE/TICKINT/CLKSOURCE = 0/1/2 · COUNTFLAG = 16 · CALIB: TENMS = 23:0, SKEW = 30, NOREF = 31
- SCB: MODE = 25:24, ENABLED = 31 · M_CMD: START/ACK/NACK/STOP = 0/2/3/4 · INTR_M: NACK/ACK/STOP = 1/2/4

One key in the launch config activates it (the shipped config already has
it — for every ELF the picker offers):

```json
"executable": "${workspaceFolder}/${input:elfChoice}",
"svdFile": "${workspaceFolder}/hello.svd",
```

| What you get | Details |
|---|---|
| PERIPHERALS view | Run and Debug sidebar, beside VARIABLES/WATCH: `UART0` and `NVIC` trees |
| refresh cadence | every halt — same event as VARIABLES/WATCH |
| bit fields | each register expands (MIS → RXMIS / TXMIS) |
| writes | double-click a writable register (IMSC, CR, ISER0) — the next continue runs with your value |
| write-only regs | ICR shows no readback — matching the data sheet |

Cortex-Debug parses the SVD in VS Code and fetches the values over the same
gdb channel — unchanged with `servertype: external`, i.e. against Renode
exactly as against OpenOCD. (The shipped config points every debug session
— `hello`, `hello_irq`, `hello_tick` — at the same `hello.svd`, so the
trees work in all three.)

The DR warning returns in a sneakier form: the view re-reads every
**expanded** register at each halt — leave `UART0.DR` collapsed or it steals
the T4 injected characters one halt at a time. `hello.svd` even declares the
side effect (`<readAction>`), but views don't enforce it; the discipline is
yours.

### 11.3 Watch the interrupt flow live (exercise)

1. Renode — like Step 7 §8.2, but with the interrupt test ELF:

   ```
   (monitor) mach create
   (machine-0) machine LoadPlatformDescription @hello.repl
   (machine-0) sysbus LoadELF @hello_irq.elf
   (machine-0) showAnalyzer sysbus.uart
   (machine-0) machine StartGdbServer 3333 true
   ```

2. VS Code — F5, pick `hello_irq.elf` in the chooser; `runToEntryPoint` halts at `main`.
3. Set a breakpoint at `main_irq.c:201` — the first line of
   `UART0_IRQHandler`, i.e. *before* `mis = UART_MIS;` executes. F5.

   The PERIPHERALS view now **is** the answer to "what will the copy read":

   | Register | Value while halted in the TX storm | Meaning |
   |---|---|---|
   | `UART0.MIS` | `0x20` | TXMIS — the IRQ is live |
   | `UART0.RIS` | `0x20` | the raw status behind it |
   | `UART0.IMSC` | `0x20` | TXIM armed |
   | `NVIC.ISER0` | `0x1` | the T1 enable, still set |
   | `NVIC.IABR0` | `0x1` | IRQ0 **active** — you are halted in handler mode |

4. F5 through two or three exceptions (MIS/RIS hold `0x20`), then clear the
   breakpoint and F5: the storm tail-chains to completion — 82 exceptions
   cost zero wall-clock time — and the analyzer prints the T2/T3 PASS lines.
5. RX: make sure the core runs into the `WFI` loop (T4 banner printed), then
   click **pause** on the debug toolbar. From the Monitor:

   ```
   (machine-0) sysbus.uart WriteChar 0x41
   ```

   — monitor and gdb share the machine even while halted (Step 7 §8.5). The
   view now separates the three states a live target blurs together:

   | Register | Value | State |
   |---|---|---|
   | `UART0.RIS` / `UART0.MIS` | `0x10` | RX line asserted (RXIM armed) |
   | `NVIC.ISPR0` | `0x1` | pending **latched, not yet served** — the core is frozen |
   | `NVIC.IABR0` | `0x0` | not active — the exception has not executed |

   F5: the pending IRQ wakes the core, the ISR reads DR (MIS drops to 0 —
   the level-interrupt lesson), and main prints the `[T4] RX irq #1` line.

Pending vs. active vs. masked, separated cleanly because *you* choose when
virtual time advances — that is the Renode debugging superpower, with the
same gdb front-end you would point at live silicon.

---

## 12. Step 10 — SysTick: the CPU tick (`hello_tick`)

`main_irq.c` proved the *peripheral* interrupt path (PL011 → NVIC input 0 →
vector slot [16]). `main_tick.c` proves the exception source that lives
**inside the core**: SysTick, vector slot [15] — the "CPU tick" an MCAL
OsTick or an OS heartbeat runs on. No peripheral model is involved: the
registers sit in the System Control Space (SCS) and Renode's
`IRQControllers.NVIC` implements them alongside the NVIC banks. And this
step makes the tick **rate adjustable live**, from both firmware registers
and the Monitor.

Build (only the source/output names differ from Step 2):

```powershell
cd D:\TL_work\work\SimDisp\renode_hello
arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -ffreestanding -nostdlib -O1 -g -T hello.ld main_tick.c -o hello_tick.elf "-Wl,--gc-sections" "-Wl,--build-id=none" "-Wl,-Map=hello_tick.map"
```

Run like the others (same platform):

```
(monitor) s @hello_tick.resc
```

Expected analyzer output (verified on 1.17.1):

```
=== Renode SysTick test (Cortex-M4 + NVIC model) ===
[K0] SYST_CALIB = 0x80400000 -> TENMS=0x00400000 => systick clock = 419 MHz (0x19000000), NOREF=1 -> PASS
[K1] RVR=0x003FFFFF CVR=0 CSR=0x00000007 -> 100 Hz tick armed, one report per 100 ticks
[K2] os_ticks=100 (100 ticks = 1.00 s virt @ 100 Hz), CVR now = 0x003FF2E4, bad_exc=0
[K2] os_ticks=200 (100 ticks = 1.00 s virt @ 100 Hz), ...
```

One report line per virtual second: the ISR increments `os_ticks`, main
sleeps in WFI and prints every 100 ticks. While the core idles in WFI,
virtual time advances at wall-clock pace, so the analyzer heartbeat looks
exactly like a real board printing a 100 Hz OsTick counter.

### 12.1 The tick rate: one formula, two knobs at two layers

```
tick_rate = systick_clock / (RVR + 1)
             = "Frequency"    = "RVR"
```

The two knobs live at different layers of the machine:

- **`RVR` (SYST_RVR @ 0xE000E014)** — *how many counts* the counter must
  count down before firing. A plain SCS register; firmware can read it
  back. Changing it is what an `OsTick_SetPeriod()` reconfig does.
- **`systick_clock`** — *what one count is worth in time*. Not a register
  the CPU can see: it is the clock feeding the counter. Changing it is what
  a **PLL / clock-tree reconfig** does on real silicon.

| | `RVR` write | `sysbus.nvic Frequency <hz>` |
|---|---|---|
| Changes | counts per interrupt | duration of one count |
| Changed by | firmware, or Monitor `sysbus WriteDoubleWord 0xE000E014 <rvr>` | Monitor, live — or `systickFrequency:` in the `.repl` at machine build |
| Real-world analog | OS tick period reconfig (software) | PLL / clock-tree change (hardware) |
| Firmware sees it? | yes — RVR reads back | only indirectly: `SYST_CALIB.TENMS` (= clock/100) changes |
| Verified behavior on 1.17.1 | new value applies at the **next wrap** — ARM semantics, the model matches | the NVIC's own clock — **independent of the CPU clock** in the model |

Why two knobs for one rate: on real Cortex-M, CLKSOURCE=1 means SysTick
counts at the **CPU clock** — reconfig the PLL (power management drops
160 -> 80 MHz) and your OS tick silently halves even though *no SysTick
register changed*: the classic "my timeouts stretched after a clock
change" bug. Renode's model gives the systick its own independent clock
instead, and `Frequency` is exactly that knob. To slow the tick 4x you
either write RVR x4 (the driver did it) or set Frequency /4 (the clock
under the driver did it) — same 25 Hz, different cause, and only the
second one tests the scenario where no register changed but timing
shifted. Corollary: each knob restores with its own command — rewriting
RVR does not undo a clock change, and vice versa.

`hello.repl` sets no `systickFrequency`, so the model default applies:
`50 * 0x800000` = 419,430,400 Hz (verified against the Renode source,
`IRQControllers/NVIC.cs` — the same parameter `stm32f4.repl` pins to
72000000 for its own SoC). `main_tick.c` never hardcodes it: K0 reads
`SYST_CALIB`, where the model reports `TENMS = clock / 100` (= 0x400000)
and `NOREF=1`, then computes `RVR = TENMS - 1` for a 10 ms period —
self-calibrating, so the demo survives a repl that pins a different clock.
(Exact restore value: the K1 period is RVR = 0x003FFFFF — one count
*less* than TENMS = 0x00400000. Writing TENMS as RVR gives 100.00001 Hz:
invisible, but no longer exact.)

### 12.2 Adjust the rate live (the demo)

With the 100 Hz baseline running, from the Monitor, in this order:

| # | Command | Effect (read the `[virt: ...]` deltas between report lines) |
|---|---|---|
| 1 | `sysbus.nvic Frequency 104857600` | clock/4 at unchanged RVR → **25 Hz**: one line per 4 s — the "PLL reconfig slowed my OsTick" scenario |
| 2 | `sysbus WriteDoubleWord 0xE000E014 0x000FFFFF` | RVR/4 at the quarter clock → back to exactly **100 Hz** — the two knobs multiply |
| 3 | `sysbus.nvic Frequency 419430400` | full clock with RVR/4 → **400 Hz**: four lines per second |
| 4 | `sysbus WriteDoubleWord 0xE000E014 0x003FFFFF` | restore the 100 Hz baseline |

Verified deltas: 1.00 s → (clock change: first line lands on a *rescaled
in-flight period*, then 4.00 s steady) → 1.00 s → 0.25 s. Two notes worth
voicing while presenting: a live clock change rescales the current period
and locks cleanly from the next wrap; a live RVR change never disturbs the
current period at all.

### 12.3 The traps (all verified)

- **`CLKSOURCE` is cosmetic in the model** — CSR bit 2 reads 1 and ignores
  writes (the model clocks the systick from the NVIC's own clock, period).
  Real silicon uses it to select CPU vs. external clock.
- **`sysbus.cpu PerformanceInMips` does NOT rescale the tick.** The model
  clocks the CPU and the SysTick independently — the classic "PLL reconfig
  silently changed my OS tick" bug from real hardware cannot happen here
  unless you turn the right knob. On real silicon CLKSOURCE=1 ties the tick
  to the CPU clock; keep `systickFrequency` in the repl in sync with your
  CPU frequency, as `stm32f4.repl` does.
- **`sysbus.nvic SysTickFrequency` does not exist at runtime** (1.17.1
  answers "does not provide a field, method or property"). The live setter
  is `sysbus.nvic Frequency`; the repl parameter is `systickFrequency`.
- **RVR must be written before ENABLE, and RVR=0 never starts** — the model
  logs "enabled but it won't be started as long as the reload value is zero"
  and refuses, exactly the "tick never fires" bring-up bug on real silicon.
- **Write CVR once after programming RVR** (`SYST_CVR = 0`) — without it
  the first period runs on the model's internal 24-bit limit (up to ~40 ms
  at the default clock) before the first wrap installs your RVR.

### 12.4 Watch it in the debugger

`hello.svd` now carries `SYST_CSR/RVR/CVR/CALIB` (SCS offsets 0x10-0x1C),
so the Step 9 PERIPHERALS view works against the tick too: break inside the
WFI loop (main_tick.c:242) or just pause — the NVIC tree shows RVR = 0x003FFFFF,
CVR counting down between halts, CSR = 0x7. Run the live RVR change from
the Monitor while halted: the next F5 shows SYST_RVR = 0x000FFFFF picked
up at the wrap. `break SysTick_Handler` halts in handler mode every 10 ms;
`os_ticks` goes in the Watch pane.

Headless, the whole rate-adjust sequence is the CI/Robot pattern in
miniature — an automated OsTick-period regression test (verified):

```powershell
renode --console --disable-gui -e "s @hello_tick.resc" -e "sleep 2" -e "sysbus.nvic Frequency 104857600" -e "sleep 3" -e "sysbus WriteDoubleWord 0xE000E014 0x000FFFFF" -e "sleep 2" -e "sysbus.nvic Frequency 419430400" -e "sleep 2" -e "quit"
```

Grep the log for `[K2]` and assert the virt deltas: 1.00 s / 4.00 s /
1.00 s / 0.25 s.

### 12.5 Why this matters for SimDisp

For an MCAL audience this IS the OsTick bring-up sequence, compressed into
one file: read the calibration value, compute the period from the actual
clock, program RVR/CVR/CSR, vector exception 15, idle in WFI, watch the
counter — then reprogram the period the way a driver would. On a CYT2B7
the same SCS registers sit behind MCAL's OsTick counter; only the clock
tree feeding them differs. And when the MAX96754 sequence checks need
timestamps (roadmap), this tick is the in-simulation time base to compare
against Renode's own virtual clock.

Presenting (~4 min): baseline (30 s) → `Frequency`/4 (30 s) → RVR/4 (30 s)
→ restore clock for 400 Hz (30 s) → close with the PerformanceInMips trap
as an audience question ("what would you expect on real hardware?").

---

## 13. Step 11 — SCB-style I2C: driving a serial peripheral (`hello_i2c`)

`main_irq.c` proved a peripheral interrupt, `main_tick.c` a core-internal
exception. This step proves the third bring-up fundamental: **MCAL-style
register code driving a serial peripheral** — an I2C master talking to the
mock deserializer at 0x40.

What is reused and what is designed here (the question this step answers):

| Piece | Status on 1.17.1 (verified) |
|---|---|
| I2C bus + slave infrastructure | **reused** — Renode ships dozens of I2C controller models plus `Mocks.DummyI2CSlave`; a basic I2C demo needs zero custom code (like PL011 was enough for the UART) |
| The SCB register interface | **designed by us** — Renode contains zero Infineon/Cypress IP; no SCB model exists anywhere upstream. Offsets and bit positions are taken from Infineon's published `cyip_scb.h` (the SCB IP shared by PSoC 6 and Traveo II, e.g. CYT3DL), not invented |
| Python hooks mechanism | **reused** — `sysbus SetHookBeforePeripheralWrite` / `SetHookAfterPeripheralRead`, the documented way to mock missing blocks (Renode's own Tegra2 platform does this) |
| MAX96754 deserializer model | **later** (roadmap) — it takes the seat the mock occupies now |

### 13.1 The architecture

```
hello.repl:
  scb0: Python.PythonPeripheral @ sysbus 0x40020000   <- SCB register front-end
  i2c0: I2C.STM32F1_I2C @ sysbus 0x40021000           <- the bus (Renode's own)
  i2cdummy: Mocks.DummyI2CSlave @ i2c0 0x40            <- the mock deserializer

hello_i2c.resc:
  include @scb_i2c_model.py                            <- the register model,
                                                          registers itself in
                                                          sys.modules
  sysbus SetHookBeforePeripheralWrite sysbus.scb0 <write hook>
  sysbus SetHookAfterPeripheralRead  sysbus.scb0 <read hook>
```

The register front-end is a bus peripheral whose raw backing reads 0 and
discards writes. All semantics live in `scb_i2c_model.py`: the write hook
runs *before* each CPU write (with `offset`/`value` in scope), the read
hook runs *after* each CPU read and **replaces the value** the backing
would have returned — this hook pair *is* the register map. Both hooks are
two-line scripts that `import scb_i2c_model`; since every Renode Python
engine shares one IronPython engine, the module (and its `STATE`
dictionary) is shared state between the read and write sides — the module
even self-registers into `sys.modules` when `include`d, so no `sys.path`
tricks are needed (Renode's process CWD is the install dir, not your
project folder — `sys.path.append('.')` does not work, verified).

**Why `Python.PythonPeripheral` and not `Memory.MappedMemory` for scb0 —
the trap of this step, verified on 1.17.1:** tlib CPUs take a *native fast
path* through `Memory.MappedMemory` regions that bypasses the bus dispatch
— and with it the hooks. Symptom: Monitor-driven accesses fired the hooks
perfectly, CPU accesses silently wrote raw RAM (register "readbacks" that
were just the last written value, `INTR_M` echoing its own w1c mask).
`Python.PythonPeripheral` is a normal bus peripheral: every CPU access
goes through the dispatch — and the hooks.

### 13.2 The SCB register map and the driver flow

Firmware-facing registers (all offsets and bit positions from
`cyip_scb.h` — the same SCB IP as CYT3DL; porting to real silicon means
changing `SCB0_BASE` alone):

| Register | Offset | Bits the driver uses |
|---|---|---|
| `SCB_CTRL` | 0x000 | MODE=01b (I2C) @24, ENABLED @31 (set last, like PDL) |
| `SCB_I2C_CTRL` | 0x060 | MASTER_MODE @31 |
| `SCB_I2C_STATUS` | 0x064 | BUS_BUSY @0, M_READ @5 |
| `SCB_I2C_M_CMD` | 0x068 | M_START @0, M_ACK @2, M_NACK @3, M_STOP @4 |
| `SCB_TX_FIFO_CTRL` | 0x204 | TRIGGER_LEVEL[7:0], CLEAR @16 |
| `SCB_TX_FIFO_STATUS` | 0x208 | USED[8:0] |
| `SCB_TX_FIFO_WR` | 0x240 | DATA[7:0] |
| `SCB_RX_FIFO_CTRL` | 0x304 | TRIGGER_LEVEL[7:0], CLEAR @16 |
| `SCB_RX_FIFO_STATUS` | 0x308 | USED[8:0] |
| `SCB_RX_FIFO_RD` | 0x340 | DATA[7:0] (pops!) |
| `SCB_INTR_M` | 0xF00 | I2C_NACK @1, I2C_ACK @2, I2C_STOP @4 (w1c) |

The polled master flow in `main_i2c.c` is the PDL sequence: push the
address byte (`addr<<1 | R/W`) to the TX FIFO, `M_CMD = M_START`, push
data bytes, `M_CMD = M_STOP`, then judge `INTR_M`. For reads: push
address|R, `M_START`, poll `RX_FIFO_STATUS.USED`, pop `RX_FIFO_RD`, end
with `M_NACK|M_STOP`.

### 13.3 Build and run

```powershell
cd D:\TL_work\work\SimDisp\renode_hello
arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -ffreestanding -nostdlib -O1 -g -T hello.ld main_i2c.c -o hello_i2c.elf "-Wl,--gc-sections" "-Wl,--build-id=none" "-Wl,-Map=hello_i2c.map"
```

```
(monitor) s @hello_i2c.resc
```

The script primes the mock with three bytes (`scb_i2c_model.prime(0x11,
0x22, 0x33)`), installs the hooks, defines the Monitor command `prime`,
and starts. Expected analyzer output (verified on 1.17.1):

```
=== Renode SCB I2C test (Cortex-M4 + mock deserializer @0x40) ===
[I0] CTRL=0x81000000 (exp 0x81000000), I2C_CTRL=0x80000000 (exp 0x80000000), TX_USED=0x00000000, RX_USED=0x00000000, INTR_M=0x00000000 -> PASS
[I1] write [reg 0x0A, 55 AA]: INTR_M=0x00000014 (exp ACK|STOP=0x14) -> PASS
[I2] read 3: got 0x00000011 00000022 00000033 (exp 11 22 33), INTR_M=0x00000014 -> PASS
[I3] write to 0x41: INTR_M=0x00000012 (exp NACK|STOP=0x12) -> PASS
```

and the Monitor log traces every transaction:

```
scb0: SCB I2C: START write to slave 0x40
scb0: SCB I2C: STOP, wrote [0A 55 AA] to slave 0x40
scb0: SCB I2C: START to unattached slave 0x41 -> NACK   (Warning level)
```

Then the I4 loop prints one read per ~50 ms:

```
[I4] read=0x00000000 bad_exc=0
```

Prime it live from the Monitor and the next line carries your byte:

```
(machine-0) prime 0x77
[I4] read=0x00000077 bad_exc=0
```

### 13.4 Model semantics and deliberate simplifications

- **Write transactions land at M_STOP** — like Renode's own STM32F1_I2C
  model, the accumulated TX bytes are handed to the slave object as one
  `Write()` at STOP. The mock's `DataReceived` event fires there; attach
  your own observer from Python if you want one.
- **Reads pull all primed bytes at M_START** — like hardware clocking
  bytes in while the transfer is open. The data source is a model-owned
  queue (`prime` fills it), *not* the DummyI2CSlave's buffer: Renode's
  dummy pads short reads with zeros and exposes no length, so a
  read-ahead there cannot tell "next byte" from "pad" — the first version
  of this model lost exactly one real byte per transfer (prime 3, read 1
  per transfer: got 1st, lost 2nd, read 3rd; verified, then redesigned).
- **FIFOs persist across M_START/M_STOP**, like real SCB — the driver
  owns `FIFO_CTRL.CLEAR`. Consequence: a per-transfer RX CLEAR discards
  unread received bytes, exactly like clearing a hardware FIFO. Read as
  many bytes as you prime per transfer.
- **No interrupt line** — Python hooks cannot raise NVIC interrupts, so
  the model exposes `INTR_M` as polled flags (SCB drivers support
  polling; a real MCAL sits on `INTR_M_MASKED` the same way). NACK on an
  unattached address works (I3); `M_ACK` without `M_STOP` is ignored; no
  arbitration-loss or timeout modeling.

### 13.5 Watch it in the debugger

`hello.svd` carries an SCB0 tree (CTRL, I2C_CTRL, I2C_STATUS, I2C_M_CMD,
TX/RX FIFO registers, INTR_M...) — F5 with `hello_i2c.elf` picked, break
inside `i2c_master_write` and watch `SCB0.TX_FIFO_STATUS.USED` count up
push by push, or halt at the I4 loop and read `I2C_M` after a
transaction. The gdb/SVD reads pass through the same hooks, so the view
shows *modeled* values. Same trap as `UART0.DR`: `SCB0.RX_FIFO_RD` pops
the FIFO — leave it collapsed in the PERIPHERALS view.

### 13.6 Why this matters for SimDisp

This is the deserializer bring-up path, before the deserializer exists:
the SCB register code is the CYT3DL driver shape (only `SCB0_BASE`
changes on real silicon), the write path already flows to a real Renode
I2C slave object, and the mock's read seat is exactly where the MAX96754
model goes (roadmap). For the sequence checks: Step 10 gave us the
in-simulation time base, this step gives us the I2C driver to timestamp —
the two halves of "was register 0x0A written within the datasheet's
window after unlock?" are now both in place.

Presenting (~8 min): run I0–I3 (2 min, the PASS lines carry the story) →
`prime 0x77` live (1 min) → show `scb_i2c_model.py` next to the SVD tree
(2 min: "the register map IS the SVD") → the MappedMemory fast-path trap
as the closing war story (1 min: "the model was silent until we asked
*who* was bypassing the bus") → the MAX96754 seat as the hand-off to the
roadmap (2 min).

---

## 14. Step 12 — Compare with a ready-made demo

Run a full-blown vendor SoC with a real OS — prebuilt Contiki firmware
auto-downloads, no toolchain needed:

```
(monitor) s @scripts/single-node/stm32f4_discovery.resc
```

Verified on 1.17.1: the analyzer opens on **`sysbus.uart4`** (not the first
UART — this SoC has five), and Contiki 3.x boots in a few seconds of
wall-clock time, ~52 ms of virtual time (the `[host: 0.22s | virt: 0.1ms]`
prefix on every UART line is virtual time made visible again):

```
- Initialize clock_init
- Initialize rtimer
- Initialize buttons
Contiki 3.x started.
 * Ethernet process started
- ETH_BSP_Config done!
 * DHCP IP config started
 * led process started
 * buttons debounce process started
 * UDP server started
```

The firmware ELF (~435 KB) is fetched from the URL inside the `.resc` —
run the demo once before a live session so the download is not part of it.

### 14.1 The file stack — how the board is put together

The script loads `platforms/boards/stm32f4_discovery-kit.repl` — a 3-line
file that composes everything:

```
stm32f4_discovery.resc (33 lines)                           <- the "flash & debug session" script
 └─ stm32f4_discovery-kit.repl (3 lines!)                   <- the board VARIANT — pure composition
     ├─ stm32f4_discovery.repl (10 lines)                   <- the board: UserLED + UserButton on GPIO
     │    └─ platforms/cpus/stm32f4.repl (398 lines)        <- the entire SoC
     ├─ stm32f4_discovery-additional_gpios.repl (8 lines)   <- external LED/button, no board edits
     └─ stm32f4_discovery-bb.repl (12 lines)               <- two Ethernet PHY models
```

- `using "platforms/cpus/stm32f4.repl"` — inheritance: the board file
  starts from the SoC and adds only what the *board* adds (a LED and a
  button wired to GPIO pins — same syntax as `hello.repl` wiring the UART
  to `nvic@0`).
- The kit variant stacks *further* `using` lines on top — extra GPIO
  devices, PHYs — without touching any included file.
- The three layers map 1:1 to your world: **chip file** (what the silicon
  vendor documents: cores, memories, peripherals), **board file** (what the
  eval kit wires around it: LEDs, buttons), **session script** (what the
  debugger does with it).

### 14.2 What to study in `platforms\cpus\stm32f4.repl`

Every `hello.repl` construct reappears unchanged — `@ sysbus <addr>`,
`size:`, `-> nvic@N`, `CPU.CortexM` — scaled from 7 lines to 398. Five
constructs appear that `hello.repl` never needed:

| Construct | Example from the file | Why it matters |
|---|---|---|
| Multi-address registration | `flash_controller @ { sysbus 0x40023C00; sysbus new Bus.BusMultiRegistration { address: 0x1FFFC000; size: 0x100; region: "optionBytes" } }` | one peripheral answering at two addresses — the pattern for a flash controller exposing a separate work-flash/option region |
| IRQ aggregation | `nvicInput23: Miscellaneous.CombinedInput @ none` with `numberOfInputs: 5`, `-> nvic@23` | EXTI lines [5-9] merged into one NVIC input — the same idea as grouped peripheral interrupt lines on Traveo II |
| Pinmux as data | `timer1:` `0 -> gpioPortA#08@01 \| gpioPortE#09@01 \| ...` (plus the reverse `gpioPortA:` blocks) | chip alternate-function tables, written as plain text |
| Per-instance reset values | `gpioPortA:` `modeResetValue: 0xA8000000` | real silicon resets per port differently; the model encodes it |
| `sysbus init:` | `ApplySVD @https://...STM32F40x.svd.gz`, `Tag <0x40021000, 0x40021003> "GPIOE_MODER" 0xFFFFFFFF` | the SVD is fetched at machine-build time, and `Tag` encodes known silicon behaviors so CubeMX-based firmware passes init |

(`bitbandPeripherals`/`bitbandSram` model Cortex-M bit-banding; the NVIC
carries parameters `hello.repl` left at defaults — `priorityMask: 0xF0`,
`systickFrequency: 72000000`.)

### 14.3 Read the boot log — model coverage is visible

The demo prints **warnings** while booting. That is a feature:

```
rcc: Unhandled write to offset 0x4. Unhandled bits: [29] ... Tags: RESERVED
flash_controller: Unhandled write to offset 0x0. Unhandled bits: [9-10] ... Tags: ICEN (0x1), DCEN (0x1)
sysbus: ReadDoubleWord from an unimplemented register SYSCFG:EXTICR3 (0x40013810), returning a value from SVD: 0x0
ethernet: Unhandled write to offset 0x0. Unhandled bits: [9, 11, 14] ... Tags: MACCR.RD ...
```

Every gap in the model announces itself — register name, offending bits,
even the datasheet tag; unimplemented registers are served from SVD reset
values, clearly labeled "from SVD". A misunderstanding on real hardware
fails silently; on a simulation you always know exactly what you are
standing on.

### 14.4 The `.resc` tricks

`stm32f4_discovery.resc` adds three patterns Steps 1–11 never used:
`$bin?=@https://...` (firmware fetched from a URL; `?` keeps it
overridable), `cpu PerformanceInMips 125`, and a Python-generated random
board unique ID written to the OTP area (0x1FFF7A10) inside a `macro` —
the Contiki build reads its serial number from there.

### 14.5 Why this matters for SimDisp

Renode ships **no Infineon/Cypress platforms** (verified on 1.17.1: zero
files matching traveo/cyt/infineon/aurix under `platforms\`) — the chip
file is the gap this project would fill, using nothing but the syntax from
Steps 1–11. And `stm32f4_discovery-additional_gpios.repl` is the exact
pattern the MAX96754 will use: an 8-line file attaching a new peripheral
to an existing board, no included file touched (the roadmap, next section).

### 14.6 Presenting this step (~6 minutes)

| # | Show | Point |
|---|---|---|
| 1 | Run the demo live | prebuilt ELF from URL — no toolchain; note the `host: ... virt: ...` prefixes |
| 2 | `stm32f4_discovery-kit.repl` | a board variant is **three `using` lines** |
| 3 | `stm32f4.repl` next to `hello.repl` | same 4 constructs, 7 → 398 lines, nothing new to learn |
| 4 | The five new constructs (14.2) | 30 s each: multi-address, IRQ aggregation, pinmux-as-data, reset values, SVD+Tags |
| 5 | Boot-log warnings (14.3) | model gaps announce themselves — why sim-first bring-up is faster |
| 6 | `additional_gpios.repl` | the extension pattern the MAX96754 will use |

Closing message: this chip/board/session split is exactly how a CYT2B7
platform would be described — and Renode ships none, so that chip file is
the deliverable that turns this tutorial into the SimDisp bring-up platform.

---

## 15. Roadmap — from Hello World to the MAX96754 simulation

Everything above extends directly to the SimDisp goal (virtual I2C bus +
register-accurate deserializer model, then backlight and TFT):

1. **Done — Step 11.** The I2C controller, the SCB register front-end and
   a mock slave at the deserializer's address (0x40) exist and are
   verified — run `hello_i2c.resc`.
2. **Write the MAX96754 model as a register-accurate Python object and
   give it the mock's seat in `scb_i2c_model.py`**: replace the model-owned
   read queue and the dummy's write path with a Python class (register
   defaults, then lock/status semantics per the datasheet) living in the
   same shared IronPython engine — the SCB front-end and the firmware
   keep working unchanged. (This Renode build has no
   `Python.PythonI2CPeripheral` for attaching a Python slave directly to
   an I2C controller — verified on 1.17.1 — hence the model-seat pattern
   instead of a `@ i2c0 0x40` peripheral.)

   ⚠️ Renode's built-in Python is **IronPython 2** — use old-style
   `print "..."` statements in peripheral scripts.
3. **Sequence checker without writing C** — the mechanism is now
   demonstrated: the Step 11 hooks ARE
   `sysbus SetHookBeforePeripheralWrite <peripheral> "..."`. Extend them
   (or add `sysbus AddWatchpointHook <addr> DoubleWord Read "..."`) to
   timestamp and validate every config write against the datasheet
   power-up / lock windows (the HSIS-ordering checks we discussed).
4. **Deterministic time** means the "config written too early after lock"
   class of bug becomes a repeatable, assertable test — Step 10 provides
   the in-simulation time base, Step 11 the I2C traffic to timestamp —
   and it can run headless in CI (`renode --console`, Robot Framework
   tests).

---

## 16. Reference links

- Docs: https://renode.readthedocs.io
  - Basic tour / machines / loading: `basic/machines.html`
  - Platform description (`.repl`) syntax: `basic/describing_platforms.html`
  - Execution control: `basic/control.html`
  - Python in Renode (peripherals, hooks): `basic/using-python.html`
  - GDB: `debugging/gdb.html`
- VS Code Cortex-Debug extension (external GDB server, launch config reference): https://github.com/Marus/cortex-debug
- Demo scripts in the installation folder: `scripts\single-node\*.resc`
- Platform files: `platforms\cpus\*.repl`, `platforms\boards\*.repl`

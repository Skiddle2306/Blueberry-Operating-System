# 1.4 — Serial Port (COM1) Driver

> **Status:** done   ·   **Arch:** i386 (port I/O is the same on x86_64)
> **Branch / tag:** `main` / —

## 1. Concept

A **serial port** sends data one bit at a time over a single wire. PCs have up to four:
COM1–COM4. Each is driven by a **UART** chip (Universal Asynchronous
Receiver/Transmitter), the **16550** on PCs. You hand it a byte, it shifts the bits out
at an agreed speed (the **baud rate**). Incoming bits are collected into a byte you can read.

We don't have a cable. QEMU **emulates** a 16550, and the Makefile's `-serial stdio`
connects that virtual COM1 to **the terminal `make run` was started from**:

```
serial_write("hello\n") → QEMU's emulated UART at 0x3F8 → your Linux terminal
```

Why an OS wants this so early (before `kprintf`, interrupts, paging):

- **It survives crashes.** A triple fault resets QEMU and the VGA screen is gone. Anything
  already sent over serial is still in the terminal.
- **It can be logged**: scroll back, copy, `-serial file:boot.log`. VGA only has 25 lines.
- **Automated tests** can boot the kernel and check the serial output.
- On real hardware, kernel developers read debug output the same way, via a cable or a
  USB-serial adapter on a second machine.

## 2. How the hardware works

### Port I/O vs. memory-mapped I/O

x86 has **two separate address spaces**:

| | Memory | I/O ports |
|---|---|---|
| Size | up to 4 GiB (32-bit) | 65536 ports (`0x0000`–`0xFFFF`), 8/16/32-bit wide |
| Instructions | `mov` (any C pointer access) | **only** `in` and `out` |
| Example | VGA buffer at `0xB8000` | COM1 at **port** `0x3F8` |

Memory address `0x3F8` and port `0x3F8` are unrelated. C has no syntax for `in`/`out`,
so we need inline assembly (§4).

### The 16550 registers

COM1 base = `0x3F8`. The UART has 8 ports at offsets from the base:

| Offset | DLAB = 0 | DLAB = 1 |
|---|---|---|
| +0 | **Data** (write = send, read = receive) | Divisor latch, low byte |
| +1 | Interrupt Enable (IER) | Divisor latch, high byte |
| +2 | FIFO Control (FCR, write) | |
| +3 | **Line Control** (LCR). Bit 7 = DLAB | |
| +4 | **Modem Control** (MCR) | |
| +5 | **Line Status** (LSR). Bit 5 = transmit holding register empty | |
| +6 | Modem Status | |
| +7 | Scratch | |

**DLAB** (Divisor Latch Access Bit) is a mode switch: while it's 1, ports +0 and +1 are the
baud-rate divisor instead of data/IER. Forgetting to clear it means "sending" a byte
actually changes the baud rate.

### Baud rate

The UART's clock gives a maximum of **115200** baud. The rate is `115200 / divisor`:
divisor 1 = 115200, 3 = **38400** (ours), 12 = 9600. QEMU ignores the speed, but real
hardware on both ends must agree.

### Line Control: the data format

`0x03` = `0000 0011` → 8 data bits (bits 0–1 = `11`), 1 stop bit (bit 2 = 0), no parity
(bits 3–5 = 0), DLAB off (bit 7 = 0). Written as **8N1**, the universal default.

### Modem Control: DTR, RTS, OUT2, LOOP

The serial cable originally connected a computer to a **modem**, with extra on/off signal
wires next to the data wires:

| Signal | Direction | Meaning |
|---|---|---|
| **DTR** Data Terminal Ready | computer → modem | "I'm on and the port is open." |
| **RTS** Request To Send | computer → modem | "I want to send." |
| CTS Clear To Send | modem → computer | "Go ahead." (answer to RTS) |
| DSR Data Set Ready | modem → computer | "I'm on too." (answer to DTR) |

RTS/CTS is **hardware flow control**: the receiver can say "stop, I'm full". The MCR sets
our side of these wires:

```
MCR (COM1 + 4)
bit 0  DTR
bit 1  RTS
bit 2  OUT1  spare output, unused on PCs
bit 3  OUT2  on PCs: connects the UART's interrupt line to the PIC
bit 4  LOOP  loopback mode
bits 5–7     0
```

QEMU ignores DTR/RTS, but setting them is the correct "port is open" state and some real
devices wait for them. OUT2 does nothing until we use serial interrupts (IER is 0).

### Loopback mode

Writing to an I/O port **never fails**. If there's no UART at `0x3F8`, writes go nowhere
and reads usually return `0xFF`. So without a test, init can't tell whether a port exists.

MCR bit 4 (**LOOP**) disconnects the UART from the outside wires and connects its
**output to its own input** internally:

```
Normal:   kernel → UART ─TX→ cable          Loopback:   kernel → UART ─TX─┐
          kernel ← UART ←RX─ cable                      kernel ← UART ←RX─┘
```

Send a known byte, read it back. Same byte → the UART exists and works. The test byte
(`0xAE` = `1010 1110`) mixes 0s and 1s; `0x00`/`0xFF` would be bad choices because a
missing port tends to return exactly those. The cable is disconnected during the test, so
the byte never reaches the terminal.

### Line Status: "can I send?"

LSR bit 5 = **transmitter holding register empty**: the UART can accept another byte.
Writing while it's 0 overwrites a byte that hasn't been sent yet (lost characters).

## 3. Design decisions

| Decision | Alternative | Why |
|---|---|---|
| Polling (busy-wait on LSR bit 5) | Interrupt-driven with a buffer | No IDT yet. Polling is simple and works anywhere, even inside a crash handler. |
| `serial_init` returns `int` (0 = ok) | `void` | The loopback test can fail. 0 = success, non-zero = error is the convention for every init function from now on. |
| `static int serial_ready` flag | Always send | `serial_putchar` on a missing port would spin forever waiting for LSR bit 5. With the flag it returns immediately: safe to call before init or with no COM1. |
| `'\n'` → `"\r\n"` | Send `'\n'` only | Terminals treat `\n` as "down one line" and `\r` as "back to column 0". Without `\r` the output staircases (§6). |
| 38400 baud | 115200 | Common, safe default; irrelevant in QEMU. |
| FIFO on (`0xC7`) | FIFO off | 16-byte buffer in the UART, fewer waits. `0xC7` = enable, clear RX and TX, 14-byte threshold. |
| MCR `0x0B` after the test | `0x0F` (with OUT1) | OUT1 is unused on PCs. The important part is LOOP = 0. |
| `outb`/`inb` as `static inline` in `kernel/arch/i386/cpu.h` | Functions in a `.c` file, or an `.asm` file | Inlined: each becomes a single `in`/`out` instruction. `static` = every `.c` file gets its own copy, no "multiple definition" link errors. Arch folder because it's x86-specific. |
| `-I$(ARCHDIR)` in the Makefile (and `compile_flags.txt` for clangd) | Put `cpu.h` under `kernel/kernel/include` | Keeps architecture code out of the generic tree. |
| Call `serial_init` early in `kernel_main` | After everything else | Serial is the debugging channel for everything that comes after it. |

## 4. Implementation walkthrough

Files: `kernel/arch/i386/cpu.h`, `kernel/kernel/include/kernel/serial.h`,
`kernel/kernel/drivers/serial.c`

### Assembly used here: `cpu.h`

`in`/`out` have no C equivalent, so they're wrapped in GCC **extended inline assembly**:

```c
static inline void outb(uint16_t port, uint8_t val){
    __asm __volatile("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint8_t inb(uint16_t port){
    uint8_t res;
    __asm __volatile("inb %1, %0" : "=a"(res) : "Nd"(port));
    return res;
}
```

The syntax is `asm("template" : outputs : inputs : clobbers)`.

- **AT&T order** is *source, destination*: `outb %al, %dx` = "send AL to port DX".
- `%0`, `%1` refer to the operands in order: outputs first, then inputs.
- `"a"` = put this value in EAX/AX/AL. `out`/`in` only work with the A register.
- `"Nd"` = the port is either an **8-bit immediate** (`N`, only for ports 0–255) or in
  **DX** (`d`). All COM1 ports are above 255, so GCC uses DX.
- `"=a"` = this is an **output** written by the asm, found in AL afterwards. It must be in
  the **first** `:` section. In the inputs section it would mean "load `res` into AL
  before", and `res` would never be written.
- `volatile`: the asm has side effects GCC can't see. Without it GCC may delete an `inb`
  whose result looks unused, or reorder the calls.

Result, from `objdump -d` of a test calling `inb(0x3FD)`:

```
mov  $0x3fd,%edx
in   (%dx),%al
ret
```

### `serial.h`

`int serial_init(void);` · `void serial_putchar(char c);` · `void serial_write(const char *s);`

### `serial.c`

Register offsets are `#define`s like `COM1_LINE_STATUS (COM1+5)`. The parentheses matter:
a macro is text substitution, so without them `COM1_LINE_STATUS * 2` would become
`0x3F8 + 5 * 2`.

**`serial_init`:**

| Step | Port ← value | Purpose |
|---|---|---|
| 1 | IER ← `0x00` | interrupts off (no IDT yet) |
| 2 | LCR ← `0x80` | DLAB on: +0/+1 are now the divisor |
| 3 | +0 ← `3`, +1 ← `0` | divisor 3 → 38400 baud |
| 4 | LCR ← `0x03` | 8N1, **DLAB off** |
| 5 | FCR ← `0xC7` | FIFOs on, cleared, 14-byte threshold |
| 6 | MCR ← `0x0B` | DTR + RTS + OUT2 |
| 7 | MCR ← `0x1E` | RTS + OUT1 + OUT2 + **LOOP** |
| 8 | Data ← `0xAE`, read Data | ≠ `0xAE` → `return 1` (`serial_ready` stays 0) |
| 9 | MCR ← `0x0B` | loopback **off**. Skip this and all output echoes inside the chip. |
| 10 | `serial_ready = 1; return 0;` | |

The order of 2–4 matters: while DLAB = 1, writes to +0 change the baud rate.

**`serial_putchar(c)`:** return if `!serial_ready` → if `'\n'`, send `'\r'` first
(recursive call) → wait while `(inb(LSR) & 0x20) == 0` → `outb(DATA, c)`.

**`serial_write(s)`:** `serial_putchar` for each character until `'\0'`.

## 5. How to test / verify

**Done when:** `kprintf` output appears in the terminal through `-serial stdio`.
`kprintf` is milestone 2.2, so for now: `serial_write("Hello from COM1\n")` appears in the
terminal where `make run` was started. ✅

Observed, with the output captured to a file (`-serial file:…`, `cat -A`):

```
Hello from COM1^M$
```

`^M$` = `\r\n`: the newline conversion works.

- The QEMU window can show it too: **View → serial0**.
- With `make debug`, serial output appears in terminal 1 (QEMU), not in the GDB terminal.
- GDB: `break serial_init`, `c`, `finish` → "Value returned is … = 0". `p serial_ready` → 1.

## 6. What breaks it (experiments)

| Experiment | Result |
|---|---|
| `-serial none` (no UART at `0x3F8`) | Loopback test fails, `serial_init` returns 1, VGA shows `COM1 Failure`. **No hang**, because `serial_putchar` checks `serial_ready` instead of waiting on a port that will never be ready. |
| `if(serial_init())` in `kernel_main` (forgot "0 = success") | VGA printed `COM1 Failure` although the port **worked**, and the terminal stayed empty. |
| `if(serial_ready) return;` (inverted check) | Every character was dropped after a *successful* init. |
| Busy-wait written as `inb(LCR) && 0x20 == 0` | Three bugs: wrong register (+3 instead of +5), `&&` instead of `&`, and `==` binds tighter than `&`/`&&` → `inb(...) && 0` → the loop never waits. Works in QEMU (always ready), loses bytes on real hardware. |
| `inb` with `"a"(res)` as an input and an `int8_t` return | Returns garbage; and even with the right value, `0xAE` as `int8_t` is -82, which never equals 174, so the loopback test always fails. |
| Remove the `'\r'` handling | _(try it)_ Expected: "staircase" output, each line starting where the previous ended. |
| Compare against a different test byte | _(try it)_ Expected: init fails, `COM1 Failure` on VGA. |
| Skip turning loopback off | _(try it)_ Expected: init succeeds, but nothing reaches the terminal. |

## 7. Pitfalls & lessons learned

- **Operator precedence**: `==` binds tighter than `&`, `|`, `^`, `&&`. Always parenthesize
  bit tests: `(x & MASK) == 0`.
- **0 = success** for init functions. `if (init())` reads naturally but means "if it failed".
  Prefer `if (init() == 0)`.
- **Signedness**: hardware bytes are `uint8_t`. A signed byte silently breaks comparisons
  with values ≥ `0x80`.
- **Inline asm constraints**: outputs go in the first `:` section, with `=`.
- Code after `while(1){ hlt }` is unreachable, and GCC doesn't warn about it.
- Macros for register addresses need parentheses.
- A failed driver must fail **safely** (the `serial_ready` flag), not hang.
- A message without a trailing `'\n'` runs into the next one on VGA (`COM1 Failurehello`).
- **TODO / later:**
  - `serial_getchar` (wait on LSR bit 0 "data ready") for input.
  - Interrupt-driven receive once the IDT exists (Phase 3): IER bit 0 + IRQ 4.
  - `kprintf` (2.2) writes to both VGA and serial.

## 8. 64-bit notes

- `in`/`out` and the 16550 are the same in long mode. `cpu.h` works unchanged
  (the constraints are the same in x86_64 GCC).
- Port I/O doesn't go through paging, so the higher-half move doesn't affect this driver.
- Modern machines often have no physical COM port. Debug output then goes through a USB
  adapter, a BMC "serial over LAN", or the port `0xE9` hack in QEMU/Bochs.

## 9. References

- OSDev Wiki: [Serial Ports](https://wiki.osdev.org/Serial_Ports) (init sequence, loopback test),
  [Inline Assembly/Examples](https://wiki.osdev.org/Inline_Assembly/Examples) (`outb`/`inb`)
- GCC manual: Extended Asm, and Machine Constraints (x86: `a`, `d`, `N`)
- National Semiconductor PC16550D datasheet (register descriptions)
- Intel SDM Vol. 1, chapter "Input/Output" (I/O address space), Vol. 2 (`IN`, `OUT`)

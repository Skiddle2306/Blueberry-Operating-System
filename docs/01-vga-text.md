# 1.3 — VGA Text-Mode Driver

> **Status:** done   ·   **Arch:** i386 (the VGA hardware is the same on x86_64)
> **Branch / tag:** `main` / —

## 1. Concept

After `kernel_main` runs, the kernel needs a way to show text. There is no `printf` and no
OS to ask. Instead, we talk to the graphics hardware directly.

GRUB leaves the screen in **VGA text mode 3**: 80 columns × 25 rows, 16 colors. In this mode
the video card reads the characters to display from a fixed block of memory at physical
address **`0xB8000`**. Write two bytes there and a colored character appears on screen.
No commands, no setup. This is called **memory-mapped I/O (MMIO)**: device memory that
looks like normal RAM to the CPU.

The driver's job is to hide that from the rest of the kernel. The kernel calls
`vga_write("hello\n")` and the driver handles cell addresses, colors, line wrapping and
scrolling.

## 2. How the hardware works

### The text buffer

- 80 × 25 = **2000 cells**, each **2 bytes** → 4000 bytes, `0xB8000`–`0xB8F9F`.
- Cells are stored row by row: **index = row × 80 + column**.
- Row 0 is the top line, column 0 the left edge.

```
0xB8000  cell 0    (row 0, col 0)
0xB8002  cell 1    (row 0, col 1)
...
0xB80A0  cell 80   (row 1, col 0)      ← 80 cells × 2 bytes = 0xA0 per row
...
0xB8F9E  cell 1999 (row 24, col 79)
```

### One cell = character + attribute

Each cell is one `uint16_t`. x86 is **little-endian**, so the low byte comes first in
memory:

```
 15  14  12 11      8 7               0
+---+------+---------+-----------------+
| B |  bg  |   fg    |  character      |
+---+------+---------+-----------------+
 \_____ attribute ____/  \_ code page 437 _/

entry     = character | (attribute << 8)
attribute = fg | (bg << 4)
```

- **fg** (bits 8–11): foreground color, 0–15.
- **bg** (bits 12–14): background color, 0–7.
- **B** (bit 15): by default this is **blink**, not the 4th background bit (see §6).
- The character byte is from **code page 437**, not ASCII/UTF-8. 0–127 is mostly ASCII,
  128–255 are box-drawing lines, accented letters, etc. Bytes like 10 (`'\n'`) are glyphs
  too (◙), so control characters must be handled in software.

Example: `'H'` in light grey on black = `0x48 | (0x07 << 8)` = **`0x0748`**.

### The 16 colors

| # | Color | # | Color |
|---|---|---|---|
| 0 | black | 8 | dark grey |
| 1 | blue | 9 | light blue |
| 2 | green | 10 | light green |
| 3 | cyan | 11 | light cyan |
| 4 | red | 12 | light red |
| 5 | magenta | 13 | light magenta |
| 6 | brown | 14 | light brown (yellow) |
| 7 | light grey | 15 | white |

Colors 8–15 are 0–7 with the "bright" bit set. They are only reliably available as
**foreground** colors.

### The hardware cursor (CRT Controller)

The blinking underscore is **not** in the buffer. It's drawn by the VGA **CRT Controller
(CRTC)** from its own registers. The CRTC has ~25 registers but only two I/O ports,
an **index/data pair**:

```
outb(0x3D4, register);   // index port: select a register
outb(0x3D5, value);      // data port:  write to the selected register
```

| CRTC register | Meaning |
|---|---|
| `0x0E` | cursor position, high byte |
| `0x0F` | cursor position, low byte |
| `0x0A` / `0x0B` | cursor shape: start/end scanline, bit 5 of `0x0A` = disable (not used yet) |

The cursor position is the same cell index as the buffer: `row × 80 + column` (0–1999,
needs 11 bits → two 8-bit registers). Unlike the buffer, these are **I/O ports**, so they
need `outb` from `cpu.h` (see [01-serial.md](01-serial.md) §4).

## 3. Design decisions

| Decision | Alternative | Why |
|---|---|---|
| Buffer pointer is `volatile uint16_t * const` | Plain `uint16_t *` | Writes to `0xB8000` have a visible effect the compiler can't see. `volatile` forbids removing or merging them (§6). `const` = the pointer itself never changes. |
| One `uint16_t` per cell | Two separate `uint8_t` writes | One write per cell, and the index math stays simple. |
| Driver state is `static` globals (`vga_row`, `vga_column`, `vga_color`) | Pass a "screen" struct around | There is exactly one screen. `static` keeps them private to `vga.c`. |
| Helpers (`vga_put_at`, `vga_scroll`, `vga_newline`, `vga_update_cursor`) are `static` | Public | The public API stays small: `init`, `set_color`, `putchar`, `write`. |
| Default color light grey on black (`0x07`) | Color 0 | 0 = black on black: invisible text. `0x07` is also what BIOS uses. |
| Scroll by copying rows 1–24 up and clearing row 24 | Keep a ring buffer / change the VGA start address | Simplest correct version. 4000 bytes per scroll is cheap. |
| Cleared cells use the **current** color | Always light grey on black | Simple, but see the yellow background in §6. |
| Cursor updated on every `vga_putchar` | Only at the end of `vga_write` | `vga_putchar` is public (keyboard echo, `kprintf %c`), so it must leave the cursor correct by itself. Optimization in §7. |
| Only `'\n'` is a control character | Also `'\r'`, `'\t'`, `'\b'` | Enough for now. `'\b'` comes with the keyboard (3.5). |

### The invariant

> After every public function returns: **`vga_row < 25` and `vga_column < 80`.**

Every function that moves the position increments first, then checks and fixes immediately:

| Function | How it keeps the invariant |
|---|---|
| `vga_init` | sets row = 0, column = 0 |
| `vga_set_color` | doesn't touch the position |
| `vga_newline` | row + 1 ≤ 25 (since row < 25 on entry); `== 25` → `vga_scroll()` sets 24 |
| `vga_putchar` | column + 1 ≤ 80; `== 80` → `vga_newline()` |
| `vga_write` | only calls `vga_putchar` |

Because of this, `row × 80 + column` is always ≤ 1999: never an out-of-range buffer index
and never an invalid cursor position.

## 4. Implementation walkthrough

Files: `kernel/kernel/include/kernel/vga.h`, `kernel/kernel/drivers/vga.c`

### `vga.h`: the public API

- `enum vga_color`: the 16 colors from §2.
- `void vga_init(void)`: reset position, set default color, clear the screen, cursor to (0,0).
- `void vga_set_color(enum vga_color fg, enum vga_color bg)`: affects **future** characters only.
- `void vga_putchar(char c)`
- `void vga_write(const char *s)`

### `vga.c`

| Function | What it does |
|---|---|
| `vga_make_color(fg, bg)` | `fg \| bg << 4` |
| `vga_make_entry(c, color)` | `c \| color << 8` |
| `vga_put_at(c, color, row, col)` | writes one cell at `row * 80 + col` |
| `vga_scroll()` | copies rows 1–24 to 0–23, fills row 24 with spaces, row = 24 |
| `vga_newline()` | column = 0, row++, scroll if row == 25 |
| `vga_update_cursor()` | `pos = row * 80 + column`; low byte → CRTC `0x0F`, high byte → `0x0E` |
| `vga_init()` | position 0/0, color `0x07`, all 2000 cells = `' '`, update cursor |
| `vga_set_color()` | `vga_color = vga_make_color(fg, bg)` |
| `vga_putchar(c)` | `'\n'` → newline. Otherwise write the cell, column++, wrap at 80. Update the cursor on **both** exit paths. |
| `vga_write(s)` | calls `vga_putchar` until `'\0'` (there is no `strlen` yet) |

`vga_put_at` takes `uint8_t c`: the `char` → `uint8_t` conversion is what makes characters
128–255 (box drawing) work. With a signed `char`, `c | color << 8` would sign-extend and
overwrite the attribute byte.

**Assembly used here:** none directly. The cursor uses `outb` from `cpu.h`
(explained in [01-serial.md](01-serial.md)).

## 5. How to test / verify

**Done when:** text with colors and scrolling at `0xB8000`. ✅

The test function `vga_tests()` (used during development, since removed from `kernel.c`):

1. 30 lines `"Line A"` … `"Line ^"` → more than 25 rows, so it must scroll.
2. 3 lines in different colors.
3. One 100-character line of digits → must wrap at column 80.
4. `"VGA tests done"` without `'\n'`.

Total 36 rows on a 25-row screen. Expected and observed (memory dump of `0xB8000` from a
headless QEMU):

```
 0 |Line L|                  attr=07   ← A–K scrolled away
...
18 |Line ^|                  attr=07
19 |Light red on black|      attr=0c
20 |Light green on blue|     attr=1a
21 |Black on yellow|         attr=e0
22 |0123456789…(80 chars)|   attr=07
23 |01234567890123456789|    attr=07   ← wrapped remainder
24 |VGA tests done|          attr=07
```

GDB checks (`make debug` + `make gdb`):

```
(gdb) x/5xh 0xB8000     # after vga_write("Hello") → 0x0748 0x0765 0x076c 0x076c 0x076f
(gdb) p vga_row         # 24 after the test above
(gdb) p vga_column      # 14 ("VGA tests done" is 14 chars)
```

Cursor check: with nothing printed after `vga_init`, a screenshot shows the only lit pixels
at x 0–8, y 13–14: the underscore at the bottom of cell (0,0) (cells are 9×16 pixels).

**GDB tips learned here:**
- One `next` over `vga_tests()` runs the whole test, so the screen jumps from blank to
  finished. Use `break vga_newline` + `continue` to watch it line by line.
- Breakpoints clicked in the editor (Zed) don't exist in a terminal GDB session. Use
  `break kernel.c:57`, or add them to `Scripts/debug.gdb`.
- `finish` leaves a function (e.g. the 2000-iteration clear loop in `vga_init`).
- With `-O2`, `vga_tests`, `vga_scroll`, `vga_put_at` and the `make_*` helpers are
  **inlined** and don't exist as symbols (`i686-elf-nm build/blueberry.kernel | grep vga`).
  Stepping jumps around and variables may show `<optimized out>`. Use `-Og` when debugging.

## 6. What breaks it (experiments)

| Experiment | Result |
|---|---|
| **Blink bit**: `vga_set_color(BLACK, LIGHT_BROWN)` and never reset it | Attribute `0xE0`: bit 7 = **blink**. Background shows as brown (`0xE & 7` = 6), and the text blinks on and off. Every row cleared by `vga_scroll` after that also gets the brown background, because it uses the current color. Backgrounds 8–15 always do this unless blinking is disabled in the Attribute Controller (ports `0x3DA`/`0x3C0`). |
| `vga_set_color` without assigning the result | No compiler warning (ignoring a return value is legal C). Colors never change. |
| Wrap at the bottom row handled by hand (`column = 0; row++`) **and** then calling `vga_newline()` | Row goes 24 → 25 → 26, `26 != 25` so it never scrolls. All further text goes past cell 2000, off-screen; the display looks frozen. The invariant catches this. |
| `'\n'` not handled | Byte 10 is drawn as a glyph (◙) instead of starting a new line. |
| Remove `volatile` from `vga_buffer` | **In this driver: no difference** at `-O2` (`objdump -d` of `vga.o` identical, both 636 bytes of code). Every write goes to a different cell and the pointer is global, so GCC has no reason to drop any. See the next row for where it matters. |
| Same experiment, minimal: write `0x0741` then `0x0742` to the same cell | With `volatile`: **two** stores. Without: GCC keeps only the last one (`mov %ax,0xb8000` once). For RAM that's correct; for device memory it's a bug. The keyword is about what the compiler is *allowed* to do, not what it does today. |
| 80 characters followed by `'\n'` | _(try it)_ Expected: an empty line. Character 80 already wraps, then `'\n'` moves down again. Many real terminals have the same quirk. |
| Write past cell 2000 (`vga_buffer[2000] = …`) | _(try it)_ Expected: nothing visible. VGA memory continues to `0xBFFFF`, it's just not displayed in this mode. |

## 7. Pitfalls & lessons learned

- **`==` binds tighter than `&` and `&&`.** Not hit here, but in the serial driver; the same
  applies to any bit test on attribute bytes.
- A function that "computes" without assigning (`vga_make_color(fg, bg);`) compiles fine
  and does nothing.
- Do newline logic in **one** place (`vga_newline`). Duplicating it in `vga_putchar` caused
  the row-26 bug.
- Early `return` paths need the same final steps (the cursor update in the `'\n'` branch).
- Test the edges, not just "Hello": bottom-row wrap, exactly 80 characters, more than 25 lines.
- Parameter names `x`/`y` for row/column (in `vga_put_at`) are easy to swap. `row`/`col` is clearer.
- **TODO / possible improvements:**
  - Cursor optimization: a `static vga_putchar_nocursor()` used by both `vga_putchar` and
    `vga_write`, with one `vga_update_cursor()` at the end of each. Today: 4 port writes per
    character; then: 4 per string.
  - `'\b'` (backspace) and `'\t'` for the keyboard milestone.
  - Disable blinking to get 16 background colors.

## 8. 64-bit notes

- The hardware is identical: `0xB8000`, same cell format, same CRTC ports.
- After the higher-half move (4.3 / 9.5), physical `0xB8000` is no longer at virtual
  `0xB8000`. The buffer pointer must use the virtual address it's mapped at
  (e.g. `0xC00B8000`), or the page must be identity-mapped.
- **UEFI boot** has no VGA text mode at all. There you get a linear framebuffer (GOP) and
  draw characters with a bitmap font yourself (Phase 10).

## 9. References

- OSDev Wiki: [Printing To Screen](https://wiki.osdev.org/Printing_To_Screen),
  [Text Mode Cursor](https://wiki.osdev.org/Text_Mode_Cursor),
  [Text UI](https://wiki.osdev.org/Text_UI) (attribute byte, blink)
- OSDev Wiki: [Bare Bones](https://wiki.osdev.org/Bare_Bones) (terminal section)
- FreeVGA project: CRT Controller registers (cursor location `0x0E`/`0x0F`, cursor start/end `0x0A`/`0x0B`)
- Code page 437 character table

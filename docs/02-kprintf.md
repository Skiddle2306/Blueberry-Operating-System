# 2.2 — `kprintf`: Formatted Kernel Output

> **Status:** done   ·   **Arch:** generic
> **Branch / tag:** `feature/kprintf` / `m2.2-kprintf`

## 1. Concept

Until now the kernel could only print fixed strings (`vga_write("hello")`). To print a
**number**, something has to turn the value `42` (one 32-bit integer) into the
characters `'4' '2'`. That's what `printf` does in user space. There's no libc here,
so the kernel gets its own: **`kprintf`**.

```c
kprintf("multiboot magic = %p, info struct at %p\n", (void *)magic, (void *)mbi_addr);
```

The first argument is the **format string**. Ordinary characters are copied to the
output. A `%` starts a **conversion** that takes the next argument and prints it in the
requested way.

| Spec | Argument | Prints |
|---|---|---|
| `%d` | `int` | signed decimal: `-42` |
| `%u` | `unsigned int` | unsigned decimal: `4294967295` |
| `%x` | `unsigned int` | hex, lowercase: `beef` |
| `%p` | pointer | `0x` + 8 hex digits: `0x00107014` |
| `%s` | `const char *` | the string (`(null)` for NULL) |
| `%c` | `int` (a character) | one character |
| `%%` | — | a literal `%` |

Between `%` and the letter there can be **flags** and a **width**: `%5d` (at least
5 characters, padded with spaces), `%05d` (padded with zeros), `%-5d` (left-aligned).

Every character `kprintf` prints goes to **both** the VGA screen and COM1. From now on
this is the kernel's one output function. `panic()` (2.3), exception handlers (3.2) and
everything after use it.

## 2. How it works underneath: variadic functions and the calling convention

There is no hardware in this milestone. The "machine detail" that matters is **how
arguments are passed**.

### The i386 cdecl stack

`kprintf` takes a **variable** number of arguments (`...`). On i386 (the cdecl calling
convention, used by GCC for 32-bit code) the caller pushes **every** argument onto the
stack, **right to left**, then `call` pushes the return address:

```
kprintf("x = %d, s = %s", 42, "hi");

higher addresses
  ┌──────────────────┐
  │ pointer to "hi"  │  esp+12   3rd argument
  │ 42               │  esp+8    2nd argument
  │ pointer to fmt   │  esp+4    1st argument: the only one with a NAME
  │ return address   │  esp      ← esp when kprintf starts
  └──────────────────┘
lower addresses
```

Right to left means the first argument always sits at the same place (`esp+4`), however
many follow it. That's what makes variadic functions possible at all.

The function **only knows `fmt` by name**. It finds the others by walking up the stack,
and **only the format string says what type each one is and how many there are**.
Nothing at run time checks this:

- `kprintf("%s", 42)`: 42 gets used as a pointer, so it reads memory at address 42.
- `kprintf("%d %d", 1)`: the second `%d` reads whatever is on the stack after the `1`.

To see the layout yourself in GDB:
```
(gdb) break kprintf
(gdb) c
(gdb) x/4wx $esp          # return addr, fmt, 1st value, 2nd value
(gdb) x/s *(char **)($esp+4)   # the format string
```

### `<stdarg.h>`: walking the arguments portably

GCC provides `<stdarg.h>` even with `-ffreestanding`. It's macros only, no library code:

| Name | What it does | Roughly, on i386 |
|---|---|---|
| `va_list ap` | a cursor over the unnamed arguments | a `char *` into the stack |
| `va_start(ap, fmt)` | put the cursor just after the last named parameter | `ap = (char *)&fmt + 4` |
| `va_arg(ap, T)` | read the next argument as type `T`, move the cursor | `*(T *)ap`, then `ap += 4` |
| `va_end(ap)` | done; must pair with `va_start` | nothing on i386 |

The "roughly" column is only a mental model. The real macros are compiler built-ins
(`__builtin_va_arg`); always use them, never pointer arithmetic.

### Default argument promotion

Arguments passed through `...` are **promoted**: `char`, `short` and `bool` become `int`;
`float` becomes `double`. On the stack, a `'k'` occupies a full 4-byte `int`. So:

- `%c` must be read with `va_arg(ap, int)` and then cast to `char`.
- `va_arg(ap, char)` is **undefined behaviour**. GCC knows that and compiles it into a
  crash (§6).

## 3. Design decisions

| Decision | Alternative | Why |
|---|---|---|
| Split into `kvprintf(fmt, va_list)` + a 4-line `kprintf(fmt, ...)` | Everything in `kprintf` | A variadic function can't forward its `...` to another variadic function, but it **can** pass a `va_list`. `panic(fmt, ...)` in 2.3 needs to print its message through the same formatter. |
| One output sink `kputc` → VGA + serial | Call the drivers everywhere | Adding an output later (log buffer, framebuffer console) means changing one function. |
| `'\n'` → `"\r\n"` left to `serial_putchar` | Convert in `kputc` | The serial driver already does it (1.4), and VGA doesn't want `\r`. |
| `__attribute__((format(printf, 1, 2)))` on `kprintf` | Nothing | GCC checks every call against the format string at **compile time** (§5, §6). It costs nothing at run time. |
| 32-bit values only, no `%ld`/`%lld`/`%o`/`%X` | Full `printf` | Everything in the kernel is 32-bit for now. 64-bit values arrive in 2.4 (memory map); add `%llx` then if needed. |
| `%p` is always `0x` + 8 zero-padded digits | Honour width/flags | Addresses line up in columns, and their length is fixed by the architecture. |
| Unknown conversions printed as-is (`%q` → `%q`) | Skip them, or stop | A wrong format should never crash the kernel or hide output. |
| No lock around output | Spinlock | Only one thread of execution exists. Needed in Phase 5, when two threads (or a thread and an IRQ) could print at once and mix their characters. |
| `kprintf` returns `void` | Return the number of characters | Nothing needs the count yet. |
| `klib_selftest` PASS lines stay on `serial_write`; the summary uses `kprintf` | All lines on `kprintf` | 25 PASS lines would fill the 25-line VGA screen. The summary (with counts) goes to both. |

## 4. Implementation walkthrough

Files:
- `kernel/kernel/include/kernel/kprintf.h`: the prototypes and the `format` attribute
- `kernel/kernel/lib/kprintf.c`: everything below
- `kernel/kernel/kernel.c`: boot messages now use `kprintf`
- `kernel/kernel/lib/klib_test.c`: the summary line now uses `kprintf("... %d ...")`

No assembly in this milestone.

### Helpers (all `static`, so private to the file)

| Function | Job |
|---|---|
| `kputc(c)` | `vga_putchar(c)` + `serial_putchar(c)` |
| `kputs(s)` | `kputc` each character until `'\0'` |
| `kpad(c, count)` | print `count` copies of `c`. `count <= 0` prints nothing, so callers don't need to check for negatives |
| `printstr(s, width, left)` | padding = `width - strlen(s)`; spaces before (right-aligned) or after (left-aligned). Used by `%s` and `%c`. This is the first real user of `strlen` from 2.1 |
| `printnum(value, base, width, pad, left, negative)` | the number printer, below |

### `printnum`: number → characters

**Step 1: digits come out backwards.** `value % base` is the lowest digit;
`value / base` removes it:

```
value = 42, base 10
  42 % 10 = 2  → buf[0] = '2'     42 / 10 = 4
   4 % 10 = 4  → buf[1] = '4'      4 / 10 = 0  → stop
buf = "24", len = 2  → print from buf[len-1] down to buf[0]: "42"
```

`digits[value % base]` with `digits = "0123456789abcdef"` handles base 10 and 16 with
the same code. `buf` is 32 bytes: the most digits a `uint32_t` can have (base 2).

This is a **do-while**, not a `while`: the body must run at least once, or the value 0
produces no digits at all (§6).

**Step 2: padding.** `padding = width - (len + (negative ? 1 : 0))`. The width is a
**minimum**: `%2d` of `12345` still prints all five digits (`padding` is negative, and
`kpad` prints nothing).

**Step 3: output order.** Where the `-` goes depends on the padding character:

| Case | Order | `-42`, width 6 |
|---|---|---|
| right-aligned, spaces | spaces → `-` → digits | `"   -42"` |
| right-aligned, zeros | `-` → zeros → digits | `"-00042"` |
| left-aligned (`-` flag) | `-` → digits → spaces | `"-42   "` |

Left-aligned always pads with spaces: C ignores the `0` flag when `-` is present
(GCC even warns about `%-05d`).

### `kvprintf`: the format parser

A loop over `fmt`. Anything that isn't `%` goes straight to `kputc`. After a `%`, three
parts are read **in this order**:

```
 %   0-    12    d
 │   │     │     └── 3. conversion character
 │   │     └──────── 2. width: digits, width = width*10 + (c - '0')
 │   └────────────── 1. flags: any mix of '0' and '-'
 └────────────────── start of a conversion
```

The order resolves the ambiguity of `0`: in `%05d` the first `0` is read as a flag,
before width parsing starts; in `%10d` the `0` is part of the width.

The conversion `switch`:

| Case | Reads | Notes |
|---|---|---|
| `d` | `int` | Negative: magnitude computed as `0u - (uint32_t)v`, **not** `-v`. For `INT_MIN` (−2147483648), `-v` would be +2147483648, which doesn't fit in an `int`: signed overflow, undefined behaviour. In unsigned arithmetic the same operation is well defined (wraps mod 2³²) and gives exactly 2147483648. |
| `u`, `x` | `unsigned int` | base 10 / 16 |
| `p` | `void *` | `"0x"` + `printnum(..., 16, 8, '0', ...)`. The cast goes through `uintptr_t`, the integer type that's as wide as a pointer. |
| `s` | `const char *` | NULL → `"(null)"` |
| `c` | **`int`** | promoted (§2). Put in a 2-byte string so `printstr` can pad it. |
| `%` | — | prints `%` |
| `'\0'` | — | The format **ended right after `%`** (`"abc%"`). `return`. Without this, the loop's `i++` steps **past the terminator** and keeps reading memory (§6). |
| other | — | print `%` and the character |

`kprintf` itself is just: `va_start(args, fmt)`, `kvprintf(fmt, args)`, `va_end(args)`.

## 5. How to test / verify

**Done when:** prints to both VGA and serial. ✅

### Same output on both devices

Normal boot. The serial log (`-serial file:/tmp/k.log`, PASS lines left out):

```
Blueberry OS booting
multiboot magic = 0x2badb002, info struct at 0x00010000
klib: self-test start
klib: all 25 tests passed
```

VGA, checked without looking at the window: dump the text buffer from the QEMU monitor
and decode every second byte (the even bytes are characters, the odd bytes colours):

```
(qemu) pmemsave 0xb8000 4000 build/vga.bin
```

Use a **relative** path. The monitor parses `4000 /home/...` as the expression
"4000 divided by home" and fails with `invalid char 'h' in expression`.

```
Blueberry OS booting
multiboot magic = 0x2badb002, info struct at 0x00010000
klib: all 25 tests passed
```

Same text (VGA doesn't get the serial-only `self-test start` / PASS lines). The magic
is `0x2BADB002`, the value GRUB must pass in EAX. That check is milestone 2.4.

### Format test table

Each call wrapped in `[` `]` so padding is visible. All match:

| Call | Output |
|---|---|
| `kprintf("[%d]", 42)` | `[42]` |
| `kprintf("[%d]", 0)` | `[0]` |
| `kprintf("[%d]", -42)` | `[-42]` |
| `kprintf("[%d]", -2147483647 - 1)` | `[-2147483648]` |
| `kprintf("[%5d]", 42)` | `[   42]` |
| `kprintf("[%-5d]", 42)` | `[42   ]` |
| `kprintf("[%05d]", 42)` | `[00042]` |
| `kprintf("[%05d]", -42)` | `[-0042]` |
| `kprintf("[%2d]", 12345)` | `[12345]` |
| `kprintf("[%u]", 0xFFFFFFFF)` | `[4294967295]` |
| `kprintf("[%x]", 0xBEEF)` | `[beef]` |
| `kprintf("[%08x]", 0xBEEF)` | `[0000beef]` |
| `kprintf("[%p]", (void *)0x100000)` | `[0x00100000]` |
| `kprintf("[%s]", "hi")` | `[hi]` |
| `kprintf("[%6s]", "hi")` | `[    hi]` |
| `kprintf("[%-6s]", "hi")` | `[hi    ]` |
| `kprintf("[%s]", (char *)0)` | `[(null)]` |
| `kprintf("[%c%c]", 'o', 'k')` | `[ok]` |
| `kprintf("[%3c]", 'x')` | `[  x]` |
| `kprintf("[100%%]")` | `[100%]` |
| `kprintf("[%q]")` | `[%q]` |
| `kprintf("[%-05d]", 42)` | `[42   ]` |
| `kprintf("[%p]", &some_global)` | `[0x00107014]`; `i686-elf-nm` shows `00107014 b some_global` ✓ |

(`-2147483647 - 1` because the literal `-2147483648` is "minus applied to
2147483648", and 2147483648 doesn't fit in an `int`.)

### The compiler checks formats too

With the `format` attribute, the deliberately wrong calls in the table produce
warnings at **compile time**:

```
warning: unknown conversion type character ']' in format     (%q: GCC reads q as a length modifier)
warning: '0' flag ignored with '-' flag in gnu_printf format
warning: spurious trailing '%' in format
warning: format '%d' expects a matching 'int' argument
warning: format '%s' expects argument of type 'char *', but argument 2 has type 'int'
```

The normal build has none of these.

## 6. What breaks it (experiments)

Test calls:
`kprintf("c=[%c%c] zero=[%d] min=[%d] five=[%d]\n", 'o', 'k', 0, -2147483647 - 1, 5)`,
`kprintf("abc%")`, `kprintf("|after\n")`, `kprintf("two=[%d %d]\n", 1)`,
`kprintf("s42=[%s]\n", 42)`, `kprintf("end\n")`.

Correct code prints:
```
c=[ok] zero=[0] min=[-2147483648] five=[5]
abc|after
two=[1 0]
s42=[]
end
```

| Change | What happened |
|---|---|
| `va_arg(args, char)` for `%c` | **Compile-time warning:** `'char' is promoted to 'int' when passed through '...'` / `note: if this code is reached, the program will abort`. GCC replaced that code path with a **`ud2`** instruction ("undefined instruction"; it's in the disassembly). At run time the output stops at `c=[`: `ud2` raises exception #6 (#UD), there's no IDT yet, so the CPU triple-faults, and with `-no-reboot` QEMU just stops. Undefined behaviour here isn't "a wrong value", it's a dead machine. |
| `-v` instead of `0u - (uint32_t)v` | INT_MIN **still printed correctly**. The CPU wraps on overflow, and GCC didn't happen to exploit the UB here. It's still a bug: a different GCC version or flag may optimise based on "`-v` can't overflow". "It works" doesn't prove "it's correct". |
| `while` instead of `do-while` in `printnum` | `zero=[]`: 0 printed as nothing. Also `two=[1 ]`, because the garbage value there was 0 too. |
| Removed the `case '\0'` check | `kprintf("abc%")` printed `abc%`, then a NUL byte, then **`|after`, the text of the *next* string literal**, before the `kprintf("|after\n")` call itself printed it again. `i++` stepped over the terminator and the loop kept reading `.rodata`, where the compiler had put the next literal right after it. A classic buffer over-read. |
| Removed the `format` attribute | All five compile-time warnings **disappeared**, and the output was identical. The bugs are still there; you just aren't told any more. |
| `kprintf("%d %d", 1)` (too few arguments) | `two=[1 0]`. The second `%d` read the next 4 bytes on the stack, which happened to be 0. `va_arg` has no way of knowing that the arguments have run out. |
| `kprintf("%s", 42)` | `s42=[]`. The integer 42 was used as an address. Paging is off, so address `0x2A` is real RAM: part of the BIOS interrupt vector table. The QEMU monitor shows `xp /4bx 0x28` → `0x57 0xd9 0x00 0xf0`, so the byte at `0x2A` is `0x00`, an empty string. With paging (Phase 4) the same bug is a page fault. |

## 7. Pitfalls & lessons learned

- **Promotion:** `%c` is read as `int`. GCC turns `va_arg(ap, char)` into a deliberate crash.
- **Signed overflow is UB**, even when the CPU would wrap. `0u - (uint32_t)v` is the
  well-defined way to get the magnitude of any `int`, including `INT_MIN`.
- **Zero needs a do-while.** "Produce digits until the value is 0" produces nothing for 0.
- **Stop on `'\0'` wherever you advance the index more than once per iteration.** A loop
  that does `i++` inside its body can step over the terminator the loop condition checks for.
- **The format string is the only type information.** Wrong or missing arguments are not
  detected at run time. The `format` attribute moves the check to compile time. Never
  silence those warnings, and never pass an untrusted string as `fmt`: write
  `kprintf("%s", s)`, not `kprintf(s)`.
- **Clangd/IDE auto-imports:** the editor inserted `#include <__stdarg_va_list.h>`, an
  internal **clang** header. `i686-elf-gcc` doesn't have it. Only include `<stdarg.h>`.
- **Remember `va_end`** after every `va_start` (it does nothing on i386, but not
  everywhere).
- **QEMU monitor paths** are parsed as expressions: use relative paths with `pmemsave`.
- **TODO / later:**
  - `%llx`/`%llu` when 64-bit values show up (2.4 memory map).
  - A spinlock around output (Phase 5).
  - `ksnprintf` into a buffer (shell, `/proc`-style files) by making the sink a parameter.

## 8. 64-bit notes

- **The calling convention is completely different.** The System V x86_64 ABI passes
  the first 6 integer/pointer arguments in **registers** (`rdi, rsi, rdx, rcx, r8, r9`),
  not on the stack. So `va_list` becomes a struct that tracks a register save area plus
  the stack overflow area, and the §2 "walk up the stack" picture no longer holds.
  **The code doesn't change**, because `<stdarg.h>` hides all of it. That's exactly why we
  never do pointer arithmetic on `va_list`.
- `%p` must print 16 hex digits; change the fixed width from `8` to
  `sizeof(void *) * 2` (or `2 * sizeof(uintptr_t)`).
- `printnum` should take a `uint64_t`/`uintmax_t`, with `%lx` for `long` (64-bit on x86_64).
- Normally an x86_64 variadic function also saves the SSE registers (where `double`
  arguments arrive). The kernel is built with `-mno-sse` (Phase 9.3), so GCC doesn't
  generate those saves, and `kprintf` must never get `%f`/`double` support in the kernel.

## 9. References

- C11 standard §7.16 (`<stdarg.h>`), §7.21.6.1 (`fprintf`: flags, width, conversions),
  §6.5.2.2 (default argument promotions)
- System V i386 ABI (cdecl) and System V AMD64 ABI §3.5.7 (variable argument lists)
- GCC manual: Common Function Attributes → `format`; `-Wformat`
- OSDev Wiki: [Printing To Screen](https://wiki.osdev.org/Printing_To_Screen),
  [Calling Conventions](https://wiki.osdev.org/Calling_Conventions)
- QEMU monitor docs: `pmemsave`, `xp`

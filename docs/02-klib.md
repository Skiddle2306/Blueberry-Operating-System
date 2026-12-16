# 2.1 — Kernel Runtime Library: `string.h`

> **Status:** done   ·   **Arch:** generic
> **Branch / tag:** `feature/klib` / `m2.1-klib`

## 1. Concept

A normal C program gets `memset`, `memcpy`, `strlen` and the rest from **libc**, which
sits on top of an operating system. We *are* the operating system: there is no libc
under us, and `-nostdlib` makes sure none gets linked in. So the kernel needs its own
small **runtime library**: the handful of functions everything else is built on.

`-ffreestanding` tells GCC the standard library may not exist. Only a few headers are
still guaranteed, because they contain only types and macros, no code:
`<stddef.h>`, `<stdint.h>`, `<stdarg.h>`, `<stdbool.h>`, `<limits.h>`, `<float.h>`.
`string.h` is **not** one of them. Its functions need real code, which we write here.

### Why this is required, not optional

Even with `-ffreestanding`, GCC assumes `memset`, `memcpy`, `memmove` and `memcmp` exist,
and **emits calls to them on its own**:

| You write | GCC may generate |
|---|---|
| `struct regs r = other;` (large struct) | `call memcpy` |
| `char buf[256] = {0};` | `call memset` |
| a loop that copies or clears an array (at `-O2`) | `call memcpy` / `call memset` |

Without these functions, the link fails with `undefined reference to 'memcpy'` the first
time one of those patterns appears. That's why the names must be **exactly** the
standard ones.

## 2. How the hardware works

There's nothing hardware-specific here. The relevant "hardware fact" is how C sees memory:
**a flat array of bytes**, each with an address.

### `void *` → `unsigned char *`

The functions take `void *` ("an address, type unknown"). You can't index a `void *`,
because C doesn't know the element size. Every function first casts it:

```
void *dst  ──cast──▶  unsigned char *p      p[i] = the byte at address dst + i
```

Why `unsigned char` specifically:
- It is exactly **1 byte**, so `p[i]` steps one byte at a time.
- It is **unsigned** (0–255). This matters for `memcmp` (§4).
- C allows character pointers to read or write the bytes of **any** object
  ("strict aliasing" exception), so the cast is legal for any memory.

### Overlap: the reason `memmove` exists

Two regions **overlap** when they share bytes:

```
          src: [ 0 1 2 3 4 ]
buffer:  1 2 3 4 5 6 7 8 9
                dst: [ 2 3 4 5 6 ]     memmove(m+2, m, 5): dst is AHEAD of src
```

Copying from front to back here writes into source bytes that haven't been read yet (§4).

## 3. Design decisions

| Decision | Alternative | Why |
|---|---|---|
| Byte-at-a-time loops | Copy 4 bytes (`uint32_t`) at a time, or `rep movsb` inline asm | Simple, obviously correct, portable to x86_64 unchanged. Speed doesn't matter yet; optimise later if profiling says so. |
| Standard names (`memcpy`, not `kmemcpy`) | Kernel-prefixed names | GCC's implicit calls use the standard names (§1). |
| Header at `include/kernel/string.h` | `include/string.h` | Matches the existing `kernel/vga.h`, `kernel/serial.h` style. Keeps the name free for a user-space libc in Phase 8. |
| `restrict` on `memcpy` only | Also on `memmove` | `restrict` = "these don't overlap". That is exactly what `memmove` must **not** assume. |
| `memmove` checks `d < s` / `d > s` | Always copy via a temporary buffer | No heap yet, and the size is unbounded. The direction trick needs no extra memory. |
| Self-test runs at **every boot**, reports on serial | Host-side unit tests with the system `gcc` | Tests the *real* code, compiled with the *real* cross compiler and flags, on the *real* target. Costs microseconds. |
| `klib_selftest` returns the failure count | `void` | Lets the caller react later, e.g. `panic` once 2.3 exists. |

## 4. Implementation walkthrough

Files:
- `kernel/kernel/include/kernel/string.h`: the 5 prototypes
- `kernel/kernel/lib/string.c`: the implementations
- `kernel/kernel/include/kernel/klib_test.h`, `kernel/kernel/lib/klib_test.c`: the self-test
- `kernel/kernel/kernel.c`: calls `klib_selftest()` after a successful `serial_init()`

No assembly in this milestone.

### `memset(dst, c, n)` → returns `dst`
Cast `dst` to `unsigned char *`. Store `(unsigned char)c` into `n` bytes. `c` is `int`
for historical reasons; only its low byte is used, so `memset(buf, 0x1FF, n)` writes `0xFF`.

### `memcpy(dst, src, n)` → returns `dst`
Byte `i` of `src` → byte `i` of `dst`, front to back. `src` is `const` (read only).
Undefined if the regions overlap.

### `memmove(dst, src, n)` → returns `dst`

| Case | Direction | Why it's safe |
|---|---|---|
| `d == s` | do nothing | copying onto itself changes nothing |
| `d < s` (dst behind) | front → back | each write hits a byte already read |
| `d > s` (dst ahead) | back → front | each write hits a byte already read |

The wrong way, `memmove(m+2, m, 5)` on `"123456789"`, copying front to back:

```
index:   0 1 2 3 4 5 6 7 8
start:   1 2 3 4 5 6 7 8 9
i=0:     1 2 1 4 5 6 7 8 9    wrote over index 2 — an unread source byte!
i=1:     1 2 1 2 5 6 7 8 9
i=2:     1 2 1 2 1 6 7 8 9    s[2] is now '1', not '3': reading our own output
...
result:  1 2 1 2 1 2 1 8 9    ✗   (expected 1 2 1 2 3 4 5 8 9)
```

Back to front, every source byte is read before it gets overwritten:

```
i=4: 1 2 3 4 5 6 5 8 9
i=3: 1 2 3 4 5 4 5 8 9
i=2: 1 2 3 4 3 4 5 8 9
i=1: 1 2 3 2 3 4 5 8 9
i=0: 1 2 1 2 3 4 5 8 9    ✓
```

**The backward loop** runs `i` from `n` down to `1` and uses index `i - 1`. The "obvious"
`for (size_t i = n - 1; i >= 0; i--)` never ends: `size_t` is unsigned, so `0 - 1` wraps
to `4294967295`, and `i >= 0` is always true. (With `n == 0` it would also start at
`4294967295`.)

### `memcmp(a, b, n)` → `<0`, `0`, `>0`
At the first byte that differs, return `pa[i] - pb[i]`. Return 0 if all `n` bytes match.
Both are `unsigned char`, promoted to `int` before subtracting, so the result is in
−255..255 and can't overflow.

Why unsigned matters, comparing `0xFF` with `0x01`:

| bytes read as | `0xFF` is | `0xFF - 0x01` | verdict |
|---|---|---|---|
| `char` (signed on i686) | −1 | −2 | "less" ✗ |
| `unsigned char` | 255 | 254 | "greater" ✓ |

### `strlen(s)` → `size_t`
Count bytes until `'\0'`; the terminator itself isn't counted. No terminator means it
keeps reading whatever memory follows. With paging (Phase 4) that can be a page fault.

### The self-test (`klib_test.c`)

- `static int failures` counts failed checks.
- `static void check(const char *name, int condition)` prints `PASS name` or `FAIL name`
  on serial and increments `failures` on failure.
- Helper: `all_bytes(buf, from, to, val)` returns whether every byte in `[from, to)` is `val`.
- One `test_<function>()` per function, then a summary line. On failure the summary is
  also printed in **white on red on VGA**, so it can't be missed.
- There's no `kprintf` yet, so each line is built from several `serial_write` calls.
  After 2.2: print the failure count with `%d`.

| Function | What is checked |
|---|---|
| `memset` | fills all bytes · returns `dst` · uses only the low byte of `c` · writes exactly `[dst, dst+n)`, nothing before or after |
| `memcpy` | copies · returns `dst` · nothing past `n` · `n = 0` copies nothing |
| `memmove` | forward overlap · backward overlap · same pointer · no overlap · returns `dst` |
| `memcmp` | equal · less · greater · ignores bytes after `n` · `n = 0` · **unsigned comparison** |
| `strlen` | `""` · `"a"` · `"hello"` · stops at the first `'\0'` |

## 5. How to test / verify

**Done when:** unit-tested with a small self-test at boot. ✅

`make run`, or headless with the output in a file:

```
qemu-system-i386 -cdrom build/blueberry.iso -serial file:/tmp/klib.log -display none -no-reboot
```

Observed (25 checks):

```
Hello from COM1
klib: self-test start
PASS memset fills every byte
PASS memset returns dst
...
PASS memmove forward overlap (dst > src)
...
PASS memcmp compares bytes as unsigned
...
PASS strlen stops at the first NUL
klib: all tests passed
```

### Is the test really calling *our* functions?

GCC knows what `strlen("hello")` and `memcmp("abc","abd",3)` return and could compute
the answer **at compile time** instead of calling our code. The test would then pass even
with a broken `string.c`. `-ffreestanding` implies `-fno-builtin`, which should prevent
this. Checked by listing the call relocations in the object file:

```
i686-elf-objdump -dr build/kernel/kernel/lib/klib_test.o \
  | grep -oE 'R_386_PC32\s+\w+' | awk '{print $2}' | sort | uniq -c
```

```
     11 memcmp
      5 memcpy
      4 memmove
      6 memset
      4 strlen
    ...
```

Every test call is a real call. The break-it experiments (§6) confirm it too: a broken
`string.c` makes the tests fail.

### Did GCC turn a loop into a call to itself?

```
i686-elf-objdump -d build/kernel/kernel/lib/string.o | grep -E '^[0-9a-f]+ <|call'
```

Only the five function labels appear and there are **no `call` instructions**, so no
recursion (see §7).

## 6. What breaks it (experiments)

Each bug was put into `string.c` on purpose, booted, and then reverted:

| Bug introduced | Failed checks | Lesson |
|---|---|---|
| `memmove`: swapped the directions (`d > s` copies forward) | forward overlap **and** backward overlap | Both directions matter; each overlap case needs its own test. |
| `memmove`: always copy forward (behaves like `memcpy`) | forward overlap only | Exactly the `1 2 1 2 1 2 1 8 9` corruption from §4. The backward case still passes, so a test with only one overlap direction would miss this. |
| `memcmp`: `const char *` instead of `const unsigned char *` | unsigned comparison only | All-ASCII tests can't see this bug. You need a byte ≥ `0x80`. |
| `memset`: loop `i <= n` (off by one) | "does not write past n" only | Without the guard bytes after the range, this one-byte overflow would go unnoticed and quietly corrupt whatever follows the buffer. |
| `strlen`: returns `len + 1` (counts the `'\0'`) | all 4 strlen checks | |

On every failure, the VGA screen showed the red `klib: TESTS FAILED (see serial)` line.

## 7. Pitfalls & lessons learned

- **GCC can compile your `memset` into a call to `memset`.** At `-O2` the loop-distribution
  pass (`-ftree-loop-distribute-patterns`) recognises "loop that stores one value into an
  array" and replaces it with a `memset` call. Inside `memset` that recursion never ends,
  so the stack overflows and the machine crashes. Checked (§5): it doesn't happen with the
  current GCC and flags. If it ever does (new GCC, different `-O` level), add
  `-fno-tree-loop-distribute-patterns` to `CFLAGS`.
- **`size_t` is unsigned.** Counting down needs `i > 0` / `i - 1`, not `i >= 0`.
- **Signed `char`.** Raw bytes are compared as `unsigned char`.
- **Keep `const`.** Casting `const void *src` to plain `unsigned char *` compiles, but
  throws away the compiler's check that we never write to the source.
- **A test that can't fail is worthless.** Break the code on purpose and confirm the
  test catches it (§6). Also check that the compiler isn't computing the answers for you (§5).
- **Test the edges:** `n = 0`, the empty string, bytes ≥ `0x80`, and the bytes *just
  outside* the range you wrote.
- `string.h`'s include guard is `STRING_H`. A more specific `KERNEL_STRING_H` would avoid a
  clash if a user-space `string.h` ever shares an include path (Phase 8).
- **TODO / later:** `strcmp`, `strncmp`, `strchr` (command line parsing in 2.4, the shell
  in 8.3). Faster word-sized copies if profiling ever shows `memcpy` matters.

## 8. 64-bit notes

- The code is unchanged: it only uses `size_t` and byte pointers, and `size_t` becomes
  64-bit automatically.
- The x86_64 kernel is built with `-mno-sse` (Phase 9.3). GCC must not vectorise these
  loops with SSE registers, because the kernel won't save or restore them.
- Faster versions on x86_64 usually use `rep movsb` / `rep stosb`, which are fast on modern CPUs (ERMS).

## 9. References

- C11 standard §7.24 (String handling): exact semantics and return values
- GCC manual: `-ffreestanding`, `-fno-builtin`, "Other Builtins" (which functions GCC
  assumes exist), `-ftree-loop-distribute-patterns`
- OSDev Wiki: [Meaty Skeleton](https://wiki.osdev.org/Meaty_Skeleton) (libk),
  [Bare Bones](https://wiki.osdev.org/Bare_Bones) ("memcpy and friends")
- `man 3 memmove`, `man 3 memcmp`

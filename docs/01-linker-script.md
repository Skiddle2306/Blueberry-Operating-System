# 1.2 — The Linker Script

> **Status:** done (final check: explain every line without looking)   ·   **Arch:** i386
> **Branch / tag:** `main` / —

## 1. Concept

The compiler and assembler produce **object files** (`.o`). Each has sections (`.text`,
`.data`, …) whose addresses aren't decided yet, and references to symbols in other files
(`call kernel_main`). The **linker** merges all objects into one executable and decides
**where in memory everything goes**.

For normal Linux programs the linker uses a built-in default layout. A kernel needs a
specific one:

- loaded at **1 MiB** (the free memory above the BIOS area),
- **Multiboot header first**, so GRUB finds it in the first 8 KiB,
- the entry point set to **`_start`**.

The linker script (`-T linker.ld`) gives that layout.

## 2. How it works

### Input sections → output sections

```
boot.o                      kernel.o
├ .multiboot ─┐             ├ .text ───────┐
├ .text ──────┤             ├ .rodata.* ─┐ │
└ .bss ───┐   │             └ .bss ──┐   │ │
          │   ▼                      │   │ ▼
          │  blueberry.kernel        │   │
          │  0x100000 .text  = [.multiboot][boot .text][kernel .text]
          │  0x10?000 .rodata= [all .rodata]   ◄─┘
          └► 0x10?000 .bss   = [boot .bss (stack)][kernel .bss] ◄┘
```

`*(.text)` means "the `.text` **input** section from every object file". On the left of the
`:` is the **output** section name.

### The location counter `.`

`.` is the address where the next byte will go. `. = 1M;` sets it to `0x100000`, and every
section after that is placed upward from there.

### VMA vs. LMA

- **VMA** (Virtual Memory Address): the address the code *runs* at.
- **LMA** (Load Memory Address): the address it's *loaded* to.

They're the same for us (`objdump -h` shows both as `00100000`). They'll differ in
milestone 4.3 (higher-half kernel: runs at `0xC0100000`, loaded at `0x100000`).

## 3. Design decisions

| Decision | Alternative | Why |
|---|---|---|
| `. = 1M` | `0` or another address | Below 1 MiB is the IVT, BIOS data, VGA, and ROM (see 00-boot-process §2.3) |
| `.multiboot` *inside* `.text`, first | A separate output section placed first | Simpler. Both work as long as it's first in the file. |
| `KEEP(*(.multiboot))` | Plain `*(.multiboot)` | Nothing references the header, so `--gc-sections` (if ever enabled) would delete it as unused |
| `ALIGN(4K)` on each section | Packed tightly | Paging uses 4 KiB pages. Aligned sections can later get their own permissions (code read-only, data non-executable). |
| Wildcards `.text.*`, `.rodata.*` … | Only `.text`, `.rodata` | GCC emits `.text.startup`, `.rodata.str1.1`, … with `-O2`. Without wildcards they'd be placed wherever the linker chooses. |
| `*(COMMON)` in `.bss` | — | Older compilers put uninitialized globals in a `COMMON` pseudo-section. This is a harmless safety net. |

## 4. Implementation walkthrough

File: `kernel/arch/i386/linker.ld`

```ld
ENTRY(_start)               /* ELF header "entry point" = address of _start; GRUB jumps there */

SECTIONS
{
    . = 1M;                 /* start placing at 0x100000 */

    .text ALIGN(4K) : {
        KEEP(*(.multiboot)) /* header FIRST → file offset 0x1000, within GRUB's 8 KiB search */
        *(.text .text.*)    /* all code */
    }

    .rodata ALIGN(4K) : {
        *(.rodata .rodata.*)   /* const data, string literals */
    }

    .data ALIGN(4K) : {
        *(.data .data.*)       /* initialized globals */
    }

    .bss ALIGN(4K) : {
        *(COMMON)
        *(.bss .bss.*)         /* zero-initialized globals + our 16 KiB stack; no file space */
    }
}
```

`.bss` has the `ALLOC` flag but no `CONTENTS`. The file only records "16 KiB here, zero it",
and GRUB zeroes the memory. That's why the stack doesn't make the kernel 16 KiB bigger.

## 5. How to test / verify

**Done when:** you can explain every line, and `objdump -h` matches it.

```sh
i686-elf-objdump -h build/blueberry.kernel
i686-elf-nm -n build/blueberry.kernel        # symbols sorted by address
```

Observed:
```
Idx Name    Size      VMA       LMA       File off  Algn
  0 .text   00000023  00100000  00100000  00001000  2**4    ← at 1 MiB; header at file offset 4 KiB (< 8 KiB ✓)
  1 .bss    00004000  00101000  00101000  00002000  2**4    ← 4K-aligned; 0x4000 = 16 KiB stack, ALLOC only
```
```
00100010 T _start          ← after the 12-byte header, padded to 16
0010001c t _start.hang
00100020 T kernel_main
00101000 b stack_bottom
00105000 b stack_top       ← stack_bottom + 0x4000
```
`.rodata` and `.data` are missing because they're empty. The linker drops empty output sections.

## 6. What breaks it (experiments)

| Experiment | Result |
|---|---|
| Removed `. = 1M` | `.text` VMA = `0x00000000`. `grub-file` still passed and GRUB **still booted it** (EIP ended at `0x21`), but it loaded our code over the real-mode IVT and BIOS data area. A passing test doesn't mean the kernel is correct. |
| Put `.multiboot` after `.text` + 9 KiB of padding | `grub-file --is-x86-multiboot` fails, so the build fails: the header is beyond GRUB's 8 KiB search window |
| Removed `KEEP` | No change today, because we don't use `--gc-sections`. It matters once we do. |

## 7. Pitfalls & lessons learned

- The order of sections in `boot.asm` is irrelevant. Only the linker script decides placement.
- `ENTRY()` doesn't make code run first in the file. It only fills the ELF entry field.
  The header-first rule is enforced by the *order* inside `.text`.
- The linker silently places any section you forgot to list (an "orphan section")
  somewhere it chooses. Use wildcards to catch GCC's variants.

## 8. 64-bit notes

- The higher-half x86_64 kernel links at `0xFFFFFFFF80000000` (`-mcmodel=kernel`), with
  `AT()` to set a low LMA, so VMA ≠ LMA.
- The 32→64 trampoline code must run at its *physical* address, so it needs its own
  low-address section.

## 9. References

- GNU ld manual: [Linker Scripts](https://sourceware.org/binutils/docs/ld/Scripts.html)
  (SECTIONS, location counter, KEEP, Input Section Wildcards, VMA/LMA)
- OSDev Wiki: [Linker Scripts](https://wiki.osdev.org/Linker_Scripts), [Bare Bones](https://wiki.osdev.org/Bare_Bones)

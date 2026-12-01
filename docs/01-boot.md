# 1.1 — Multiboot Header, `_start`, Stack → `kernel_main`

> **Status:** done   ·   **Arch:** i386
> **Branch / tag:** `main` / —

## 1. Concept

GRUB jumps to our kernel's entry point in 32-bit protected mode, but C code can't run yet:
**there is no stack** (ESP is undefined, see [00-boot-process.md](00-boot-process.md) §2.6).
C needs a stack for return addresses, local variables, and arguments.

So the very first code must be a few lines of assembly that:
1. tell GRUB "I'm a Multiboot kernel" (the header),
2. set up a stack,
3. call the C function `kernel_main`,
4. halt forever if `kernel_main` ever returns.

After this, everything is C.

## 2. How the hardware works

### The i386 stack

- `ESP` points to the **top** item on the stack. The stack **grows downward**:
  `push x` = `ESP -= 4; [ESP] = x`.
- So `ESP` must start at the **highest** address of the stack memory (`stack_top`).
- `call f` = `push <return address>; jmp f`. `ret` pops it back.

### The cdecl calling convention (how C functions get arguments)

Arguments are pushed **right to left**, so the first argument ends up closest to the return address:

```
After `push ebx; push eax; call kernel_main`:

0x105000  ← stack_top (ESP before the pushes)
0x104ffc  ebx = mbi_addr   ← 2nd argument   [esp+8]
0x104ff8  eax = magic      ← 1st argument   [esp+4]
0x104ff4  return address (0x10001c, i.e. .hang)   ← ESP on entry to kernel_main
```

That's why `eax` is pushed **last**: it becomes the **first** parameter, `magic`.

### Multiboot header

See [00-boot-process.md](00-boot-process.md) §2.5: magic `0x1BADB002`, flags, checksum,
4-byte aligned, in the first 8 KiB.

## 3. Design decisions

| Decision | Alternative | Why |
|---|---|---|
| 16 KiB stack in `.bss` | Pick a fixed address like `0x90000` | `.bss` lets the linker place it with no overlap risk, and it takes no space in the file. 16 KiB is plenty until we have threads. |
| Stack 16-byte aligned (`align 16`) | 4-byte | The i386 System V ABI (as GCC uses it) expects 16-byte stack alignment. |
| Pass `magic` and `mbi_addr` to `kernel_main` | Store them in globals from asm | Normal C arguments: no extra asm, and visible in GDB. |
| `cli; hlt; jmp .hang` | Just `hlt` | `hlt` waits for the next interrupt. An NMI can still wake the CPU even with `cli`, so we loop back. |
| `kernel_main` loops on `hlt` itself | Return to `_start` | Keeps the CPU inside our C code (good for GDB). Returning isn't meaningful: there's no OS to return to. |
| FLAGS = ALIGN \| MEMINFO | No flags | We'll want page-aligned modules (Phase 6) and the memory map (milestone 2.4). |

## 4. Implementation walkthrough

Files: `kernel/arch/i386/boot.asm`, `kernel/kernel/kernel.c`

### `boot.asm`: the only assembly so far (and why it can't be C)

C needs a valid stack before its first instruction, so the code that **creates** the
stack can't be C. The Multiboot header is raw data at a fixed position, which is also
simpler in asm.

```nasm
section .bss
    align 16
    stack_bottom:
        resb 16384          ; reserve 16 KiB, uninitialized (zeroed by GRUB, no file space)
    stack_top:              ; label AFTER the block = highest address

section .multiboot
align 4                     ; Multiboot: header must be 4-byte aligned
    MAGIC    equ 0x1BADB002
    FLAGS    equ (1 << 0) | (1 << 1)   ; bit0 ALIGN modules on 4 KiB, bit1 MEMINFO
    CHECKSUM equ -(MAGIC + FLAGS)      ; magic + flags + checksum == 0 (mod 2^32)
    dd MAGIC                ; dd = "define doubleword" (4 bytes)
    dd FLAGS
    dd CHECKSUM

section .text
    global _start           ; export for the linker (ENTRY(_start))
    extern kernel_main      ; defined in kernel.c

_start:
    mov esp, stack_top      ; 1. we now own a stack
    push ebx                ; 2. arg 2: Multiboot info struct address (from GRUB)
    push eax                ;    arg 1: magic 0x2BADB002 (from GRUB)
    call kernel_main        ; 3. enter C
.hang:                      ; 4. if C ever returns: halt forever
    cli                     ;    interrupts off
    hlt                     ;    sleep until an interrupt (only NMI can arrive)
    jmp .hang               ;    …and if one does, halt again
```

`equ` defines assembler constants only. It emits no bytes; the `dd` lines do.
The order of sections in this file doesn't matter. The **linker script** decides the final layout.

### `kernel.c`

```c
#include <stdint.h>

void kernel_main(uint32_t magic, uint32_t mbi_addr) {
    (void)magic;      // used in milestone 2.4
    (void)mbi_addr;
    while (1) {
        __asm__ volatile ("hlt");
    }
}
```

- `void`, not `int`: nothing receives a return value.
- `<stdint.h>` is allowed with `-ffreestanding`. It only contains type definitions.
- `(void)x;` silences `-Wextra`'s "unused parameter" warning.
- `volatile` stops the compiler from removing or moving the `hlt` (it has no visible output).

## 5. How to test / verify

**Done when:** `kernel_main` runs (check in GDB) and then `hlt` loops. ✅

```sh
make debug     # terminal 1
make gdb       # terminal 2 → "Breakpoint 1, kernel_main (magic=732803074, mbi_addr=65536)"
```

Then `p/x magic` → `0x2badb002`, `x/3xw $esp` → `0x0010001c 0x2badb002 0x00010000`
(return address, magic, mbi_addr: exactly the stack diagram in §2).

## 6. What breaks it (experiments)

| Experiment | Result |
|---|---|
| Checksum `+ 1` | Build fails at `grub-file --is-x86-multiboot` (GRUB would print "no multiboot header found") |
| Removed `mov esp, stack_top` | Still reached `kernel_main`, on GRUB's leftover stack at ESP ≈ `0x7fef4`. It works only by luck (undefined per spec), and that memory will later be handed out as free RAM. |
| Defined `main` instead of `kernel_main` in C | Link error: `undefined reference to 'kernel_main'` (`extern` in asm must match the C name) |

## 7. Pitfalls & lessons learned

- "Push the stack" is the wrong mental model. You **reserve** memory and point ESP at its **top**.
- Argument order: last pushed = first parameter.
- A label after `resb` marks the *end* of the block. Use that one for ESP.
- An empty `section .data` in `boot.asm` is harmless but pointless.
- **Possible improvement:** at the `call`, ESP is `stack_top - 8`, which is not 16-byte aligned.
  `sub esp, 8` before the pushes would satisfy GCC's alignment expectation. It doesn't matter
  until SSE or aligned locals show up.

## 8. 64-bit notes

- x86_64 passes the first arguments in **registers** (`rdi`, `rsi`, …), not on the stack.
- GRUB can't jump into 64-bit code with Multiboot 1. `_start` will be 32-bit code that
  builds page tables and enables long mode first (milestone 9.2), then calls `kernel_main`.
- `.hang` stays the same.

## 9. References

- Multiboot 1 spec §3.1 (header), §3.2 (machine state)
- OSDev Wiki: [Bare Bones](https://wiki.osdev.org/Bare_Bones) (uses GAS; ours is the NASM equivalent),
  [Stack](https://wiki.osdev.org/Stack), [Calling Conventions](https://wiki.osdev.org/Calling_Conventions)
- System V i386 ABI: function calling sequence

# Blueberry OS — Learning Roadmap

The goal is to understand each part of an operating system by building it yourself,
in order, using as little assembly as possible and writing C for everything else.
It starts on **32-bit x86 (i686)** and moves to **64-bit (x86_64)** after the core
OS concepts are working.

---

## Guiding principles

1. **One concept per milestone.** Every milestone adds one idea you can test. Don't move
   on until the "Done when" check passes and you have written the doc for it.
2. **Debuggability comes first.** Serial output, `panic()`, and GDB are set up *before*
   the hard parts (interrupts, paging) because those parts fail silently.
3. **Assembly only where C can't do the job.** Each assembly file should be small and
   explained line by line. Everything else is C (plus short inline-asm wrappers).
4. **Keep architecture code separate from day one.** All CPU-specific code lives in
   `kernel/arch/i386/`. When we switch to 64-bit we add `kernel/arch/x86_64/`
   instead of rewriting the kernel.
5. **Document as you build, not afterwards.** Each milestone has its own doc in
   `docs/` (template: [`docs/TEMPLATE.md`](docs/TEMPLATE.md)).

### Where assembly is unavoidable (the whole list)

| Where                    | Why C can't do it                                         | Approx. size |
|--------------------------|-----------------------------------------------------------|--------------|
| `boot.asm` entry point   | No stack exists yet, so C can't run                       | ~30 lines    |
| GDT reload               | Reloading CS needs a far jump                             | ~15 lines    |
| ISR/IRQ stubs            | Must save *all* registers and use `iret`                  | ~60 lines (macros) |
| Context switch           | Swaps stack pointers and callee-saved registers           | ~20 lines    |
| Entering user mode       | Builds an `iret` frame for ring 3                         | ~15 lines    |
| Long-mode trampoline (64-bit) | Turns on PAE/LME/paging before 64-bit code can run   | ~80 lines    |

Everything else (`in`/`out`, `cr0`/`cr3`, `lidt`, `cli`/`sti`, `hlt`) goes in one
header, `arch/.../cpu.h`, as `static inline` C functions that use inline asm.

### Toolchain (already installed)

- `i686-elf-gcc` / `i686-elf-ld` — 32-bit cross compiler (`~/Projects/os-toolchain-i686`)
- `x86_64-elf-gcc` — 64-bit cross compiler (`~/Projects/os-toolchain`)
- `nasm` — for `.asm` files. It uses Intel syntax, which is easier to read than GAS.
- `qemu-system-i386` / `qemu-system-x86_64`, `grub-mkrescue`, `gdb`

---

## Phase 0 — Foundations (no code yet, or very little)

**Learn:** how a PC boots (firmware → bootloader → kernel), real mode vs. protected mode,
what a cross compiler is and why the host `gcc` is the wrong one, what "freestanding"
means (`-ffreestanding -nostdlib`, no libc), the ELF file format, and the Multiboot spec.

| #   | Milestone          | Done when                                                                 | Doc |
|-----|--------------------|---------------------------------------------------------------------------|-----|
| 0.1 | Project layout + one `Makefile` | `make` builds and `make run` starts QEMU (one Makefile, no chain of shell scripts) | `docs/00-build-system.md` |
| 0.2 | GDB workflow       | `make debug` runs QEMU with `-s -S`; GDB attaches and stops at `kernel_main` | `docs/00-debugging.md` |

> Tip: write `docs/00-boot-process.md` explaining BIOS → GRUB → Multiboot → your code
> *before* writing that code. Explaining something first shows you what you don't yet understand.

---

## Phase 1 — Booting and first output (32-bit)

**Learn:** the Multiboot header, what state GRUB leaves the CPU in (protected mode,
paging off, flat segments set up by GRUB), why you need a stack before C, and what the
linker script decides (load address, section layout, `_start`).

| #   | Milestone                 | Done when                                          | Doc |
|-----|---------------------------|----------------------------------------------------|-----|
| 1.1 | Multiboot header + `_start` → stack → `kernel_main` | `kernel_main` runs (check in GDB) and then `hlt` loops | `docs/01-boot.md` |
| 1.2 | Linker script             | You can explain every line; `objdump -h` matches it | `docs/01-linker-script.md` |
| 1.3 | VGA text-mode driver      | Text with colors and scrolling at `0xB8000`         | `docs/01-vga-text.md` |
| 1.4 | Serial port (COM1) driver | `kprintf` output appears in your terminal through `-serial stdio` | `docs/01-serial.md` |

**Why serial this early?** Once you have interrupts or paging, a crash can wipe the screen.
Serial output still appears in your terminal, and you can save it to a log file.

---

## Phase 2 — Kernel runtime library

**Learn:** what a C program needs when there's no OS under it, and how variadic functions work.

| #   | Milestone                                   | Done when                                    | Doc |
|-----|---------------------------------------------|----------------------------------------------|-----|
| 2.1 | `string.h`: `memset/memcpy/memmove/memcmp/strlen` | Unit-tested with a small self-test at boot | `docs/02-klib.md` |
| 2.2 | `kprintf` (`%d %u %x %p %s %c %%`, width/padding) | Prints to both VGA and serial             | `docs/02-kprintf.md` |
| 2.3 | `panic()` + `assert()`                      | Prints the message, file, and line, then halts with interrupts off | `docs/02-panic.md` |
| 2.4 | Parse the Multiboot info struct             | Prints the memory map, boot loader name, and command line | `docs/02-multiboot-info.md` |

---

## Phase 3 — CPU tables and interrupts (32-bit)

This is where your current branch name (`feature/gdt`) fits.

**Learn:** segmentation and why modern OSes keep it "flat", privilege rings, descriptors,
the IDT, exceptions vs. hardware IRQs vs. software interrupts, the 8259 PIC, and the PIT.

| #   | Milestone                       | Done when                                                              | Doc |
|-----|---------------------------------|------------------------------------------------------------------------|-----|
| 3.1 | **GDT** (null, kcode, kdata; ucode/udata come later) | Your GDT loaded; `info registers` in QEMU shows your selectors | `docs/03-gdt.md` |
| 3.2 | **IDT + CPU exceptions (0–31)** | `int $3` and dividing by zero print a register dump and the exception name | `docs/03-idt-exceptions.md` |
| 3.3 | **PIC remap + IRQ handling**    | IRQs mapped to vectors 32–47; EOI handled; spurious IRQs ignored        | `docs/03-pic-irq.md` |
| 3.4 | **PIT timer**                   | Tick counter at 100 Hz; `sleep_ms()` works                              | `docs/03-pit.md` |
| 3.5 | **PS/2 keyboard**               | Scancodes become ASCII and appear on screen; Shift and Caps Lock work   | `docs/03-keyboard.md` |

**Why exceptions come before memory:** when paging goes wrong (it will) you'll see a
page-fault handler output with `CR2` instead of QEMU silently triple-faulting and rebooting.

---

## Phase 4 — Memory management

**Learn:** physical vs. virtual memory, page tables, the TLB, higher-half kernels,
and how a heap allocator works.

| #   | Milestone                          | Done when                                                       | Doc |
|-----|------------------------------------|-----------------------------------------------------------------|-----|
| 4.1 | Physical memory manager (bitmap)   | `pmm_alloc()`/`pmm_free()` 4 KiB frames; kernel and reserved areas never handed out | `docs/04-pmm.md` |
| 4.2 | Paging (identity map first)        | Paging enabled; a page-fault handler prints `CR2` and the error code | `docs/04-paging.md` |
| 4.3 | Higher-half kernel (`0xC0000000`)  | Kernel linked high and running there; low identity map removed  | `docs/04-higher-half.md` |
| 4.4 | Virtual memory manager             | `vmm_map(virt, phys, flags)` / `vmm_unmap`; recursive mapping or a temporary-map window to edit page tables | `docs/04-vmm.md` |
| 4.5 | Kernel heap (`kmalloc`/`kfree`)    | A free-list allocator that grows using the VMM; a stress test passes | `docs/04-heap.md` |

---

## Phase 5 — Multitasking

**Learn:** what a "process" or "thread" actually is (saved registers plus a stack plus
an address space), context switching, scheduling, race conditions, and locks.

| #   | Milestone                        | Done when                                                   | Doc |
|-----|----------------------------------|-------------------------------------------------------------|-----|
| 5.1 | Kernel threads + `switch_to()`   | Two threads take turns printing when they call `yield()` (cooperative) | `docs/05-context-switch.md` |
| 5.2 | Preemptive round-robin scheduler | The PIT triggers task switches; a thread with an infinite loop no longer stops the others | `docs/05-scheduler.md` |
| 5.3 | Sleeping, blocking, thread exit  | `sleep()`, wait queues, and an idle task                    | `docs/05-blocking.md` |
| 5.4 | Synchronization                  | Spinlocks and IRQ-save locks, a mutex, and a semaphore; the keyboard buffer is a proper producer/consumer | `docs/05-sync.md` |

---

## Phase 6 — User mode

**Learn:** ring 3, the TSS and why the CPU needs it, system calls, per-process
address spaces, and loading ELF executables.

| #   | Milestone                       | Done when                                                        | Doc |
|-----|---------------------------------|------------------------------------------------------------------|-----|
| 6.1 | TSS + user GDT entries          | `esp0` updated on each context switch                            | `docs/06-tss.md` |
| 6.2 | Jump to ring 3                  | A tiny user function runs; a privileged instruction triggers a #GP | `docs/06-usermode.md` |
| 6.3 | System calls (`int 0x80`)       | `write`, `exit`, `getpid` work; user pointers are validated       | `docs/06-syscalls.md` |
| 6.4 | Per-process address spaces      | Each process has its own page directory; the kernel half is shared | `docs/06-address-spaces.md` |
| 6.5 | ELF loader                      | A separately compiled user program loaded as a GRUB module runs  | `docs/06-elf-loader.md` |

---

## Phase 7 — Files and storage

**Learn:** the "everything is a file" abstraction, VFS layers, block devices, and on-disk formats.

| #   | Milestone                     | Done when                                               | Doc |
|-----|-------------------------------|---------------------------------------------------------|-----|
| 7.1 | initrd (USTAR tar as a GRUB module) | `ls` and `cat` work on files inside the initrd     | `docs/07-initrd.md` |
| 7.2 | VFS layer                     | `open/read/write/close/readdir` work through a file-descriptor table; console is a device file | `docs/07-vfs.md` |
| 7.3 | ATA PIO disk driver           | Reads and writes sectors on a QEMU disk image           | `docs/07-ata.md` |
| 7.4 | FAT16 (or ext2) read-only → read/write | Files you create on the host are readable in Blueberry | `docs/07-filesystem.md` |

---

## Phase 8 — A usable userland

| #   | Milestone                         | Done when                                          | Doc |
|-----|-----------------------------------|----------------------------------------------------|-----|
| 8.1 | `fork` (copy-on-write optional), `exec`, `wait` | A process can start a child and wait for it | `docs/08-process-syscalls.md` |
| 8.2 | Small user-space libc + `crt0`    | User programs are written in normal C against your libc | `docs/08-userspace-libc.md` |
| 8.3 | Shell                             | Runs programs from disk, with simple built-ins (`cd`, `ls`, `echo`) | `docs/08-shell.md` |

**Tag this `v1.0-i386`.** At this point you have a complete small 32-bit OS.

---

## Phase 9 — Moving to 64-bit (x86_64)

**Learn:** long mode, 4-level paging, the canonical address rule, the x86_64 calling
convention and red zone, and `syscall`/`sysret`.
The goal is to **add `arch/x86_64/`**, not rewrite the kernel. If Phases 1–8 kept the
arch code separate, most generic code (scheduler, VFS, heap, drivers) carries over.

| #   | Milestone                                   | Done when                                            | Doc |
|-----|---------------------------------------------|------------------------------------------------------|-----|
| 9.1 | Audit: find every `uint32_t` that should be `uintptr_t`/`size_t` | The 32-bit build still works after the cleanup | `docs/09-portability.md` |
| 9.2 | Multiboot2 + 32→64 trampoline (PAE, PML4, EFER.LME, 64-bit GDT) | `kernel_main` runs in long mode | `docs/09-long-mode.md` |
| 9.3 | Build flags: `-mcmodel=kernel -mno-red-zone -mno-sse` | You can explain why each flag is needed | `docs/09-x86_64-abi.md` |
| 9.4 | 64-bit IDT/ISRs (16-byte gates, IST stacks) | Exceptions and IRQs work again                       | `docs/09-idt64.md` |
| 9.5 | 4-level paging VMM; higher half at `0xFFFFFFFF80000000` | Everything from Phase 4 works again           | `docs/09-paging64.md` |
| 9.6 | 64-bit TSS, context switch, `syscall`/`sysret` | User programs run as 64-bit ELF files             | `docs/09-syscall64.md` |

Optional alternative: boot through the **Limine** bootloader, which starts you directly in
long mode. It's easier, but you skip learning the trampoline. Do 9.2 by hand at least once.

---

## Phase 10 — Beyond (choose what interests you)

- APIC/IOAPIC instead of the PIC; HPET/APIC timer
- ACPI table parsing; SMP (bringing up other CPU cores) and per-CPU data
- PCI enumeration → AHCI/NVMe, virtio drivers
- Framebuffer graphics (VBE/GOP) and a bitmap font console
- Networking: e1000 or virtio-net → Ethernet/ARP/IP/UDP
- UEFI boot

---

## Workflow for every milestone

1. **Read** the relevant OSDev Wiki and Intel SDM sections. Write down questions.
2. **Write the doc skeleton first** (concept, hardware details, your planned design).
3. **Implement** in the smallest steps you can test in QEMU.
4. **Break it on purpose** (bad selector, unmapped page) and write down what happens.
5. **Finish the doc**: design decisions, pitfalls you hit, how to test it.
6. **Commit** on a `feature/<milestone>` branch → merge to `main` → tag (e.g. `m3.1-gdt`).

## Core references

- OSDev Wiki — <https://wiki.osdev.org> (Bare Bones, GDT Tutorial, Interrupts, Paging, Higher Half)
- Intel® 64 and IA-32 SDM, Vol. 3 (System Programming) — the definitive source
- *Operating Systems: Three Easy Pieces* (Arpaci-Dusseau) — theory for Phases 4–7
- xv6 (MIT 6.1810) source and book — a small Unix-like OS you can read alongside your own
- Multiboot / Multiboot2 specifications (GNU)

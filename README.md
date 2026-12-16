# Blueberry OS

A hobby x86 operating system written in C, with as little assembly as possible. I'm
building it one milestone at a time to learn how each part of an OS works. It starts on
32-bit x86 (i686) and will move to x86_64 once the core concepts work. The full plan is
in [ROADMAP.md](ROADMAP.md).

## Status

| Phase | Milestone | State |
|---|---|---|
| 0 | Boot process, cross-compiler toolchain, build system, GDB workflow | ✅ done |
| 1.1 | Multiboot header, `_start`, stack, `kernel_main` (booted by GRUB) | ✅ done |
| 1.2 | Linker script | ✅ done |
| 1.3 | VGA text-mode driver (`0xB8000`, hardware cursor via CRTC ports) | ✅ done |
| 1.4 | Serial (COM1) driver for debug output | ✅ done |
| 2 | Kernel runtime library (`kprintf`, string/memory functions, `panic`) | ⏳ next |
| 3 | GDT, IDT, interrupts, PIC/PIT, keyboard | planned |
| 4 | Physical and virtual memory (paging, heap) | planned |
| 5–9 | Multitasking, user mode, file system, userland, x86_64 | planned |

Each finished milestone has a write-up in [`docs/`](docs/).

## Layout

```
boot/grub/grub.cfg         GRUB menu entry
kernel/arch/i386/          CPU-specific code: boot.asm, linker.ld, cpu.h (inb/outb)
kernel/kernel/kernel.c     kernel_main
kernel/kernel/drivers/     vga.c, serial.c
Scripts/debug.gdb          GDB setup for remote debugging under QEMU
docs/                      one document per milestone
```

## Build and run

Requirements: an `i686-elf` GCC/binutils cross-compiler (built from source; see
`docs/00-build-system.md`), `nasm`, `grub-mkrescue`, `qemu-system-i386` and `gdb`.

```bash
make          # build the kernel
make iso      # build a bootable GRUB ISO
make run      # boot it in QEMU (serial output goes to the terminal)
make debug    # start QEMU paused, waiting for GDB
make gdb      # attach GDB using Scripts/debug.gdb
make clean
```

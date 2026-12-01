# 0.1 — Project Layout and Build System

> **Status:** done   ·   **Arch:** i386 (structured for x86_64 later)
> **Branch / tag:** `main` / —

## 1. Concept

An OS kernel can't be built like a normal program:

- The **host compiler** (`gcc` on Linux) produces programs *for Linux*. It assumes libc,
  a dynamic loader, and the Linux ABI, and none of those exist when our kernel runs.
  We use a **cross compiler**, `i686-elf-gcc`, which targets a bare 32-bit x86 machine
  with no OS.
- The output is not run directly. It goes into a **bootable ISO** with GRUB, and QEMU
  boots that ISO like a real PC would.

One `Makefile` handles the whole pipeline. `make` is a **dependency graph**: each
target lists what it's built from, and `make` rebuilds only the targets whose inputs changed.

## 2. How the tools work

### 2.1 The pipeline

```
kernel/arch/i386/boot.asm ──nasm──► build/kernel/arch/i386/boot.o ─┐
kernel/kernel/kernel.c ──i686-elf-gcc──► build/kernel/kernel/kernel.o ─┤
                                                                       ├─ld (linker.ld)─► build/blueberry.kernel (ELF)
                                                                       │                       │ grub-file check
                                                                       │                       ▼
                               boot/grub/grub.cfg ─────────────────────┴──► build/isodir/ ─grub-mkrescue─► build/blueberry.iso
                                                                                                                  │
                                                                                                    qemu-system-i386 -cdrom
```

### 2.2 The dependency graph `make` sees

```
run ─► blueberry.iso ─► blueberry.kernel ─► boot.o ─► boot.asm
             │                 │         └► kernel.o ─► kernel.c (+ headers via .d files)
             │                 └► linker.ld
             └► grub.cfg
```

Edit `kernel.c` → only `kernel.o`, the kernel, and the ISO are rebuilt.
Edit `linker.ld` → relink only. Run `make` twice → `Nothing to be done`.

### 2.3 Make concepts used

| Concept | Example | Meaning |
|---|---|---|
| Rule | `target: prerequisites` + TAB-indented recipe | "To build target from these files, run this" |
| Pattern rule | `$(BUILD)/%.o: %.c` | One rule for every C file; `%` matches the same stem on both sides |
| `$@` | `build/kernel/kernel/kernel.o` | The target |
| `$<` | `kernel/kernel/kernel.c` | The first prerequisite |
| `$(dir $@)` | `build/kernel/kernel/` | Folder of the target (for `mkdir -p`) |
| `:=` | `CC := i686-elf-gcc` | Assign once, immediately |
| `?=` | `ARCH ?= i386` | Assign only if not already set, so `make ARCH=x86_64` can override it |
| `$(shell find …)` | `$(shell find kernel/kernel kernel/arch/i386 -name '*.c')` | List matching files in all subfolders, so new folders need no Makefile change |
| `$(patsubst …)` | `%.c` → `$(BUILD)/%.o` | Turn source paths into object paths |
| `.PHONY` | `all iso run debug gdb clean` | Targets that are commands, not files |
| `.DELETE_ON_ERROR` | — | If a recipe fails, delete its half-built target |
| `-include` | `-include $(OBJS:.o=.d)` | Include the dependency files if they exist; ignore them if they don't |

## 3. Design decisions

| Decision | Alternative | Why |
|---|---|---|
| **One** Makefile | The OSDev "meaty skeleton" (several Makefiles + shell scripts + sysroot) | One file you can read top to bottom. The old layout spread one idea over 8 scripts. |
| All output in `build/`, mirroring the source tree | `.o` files next to sources | `make clean` = `rm -rf build`. No generated files to accidentally commit. Two `kernel.c` files in different folders can't collide. |
| `ARCH ?= i386` → `kernel/arch/$(ARCH)/` | Hard-coded paths | Phase 9 adds `kernel/arch/x86_64/` without rewriting rules |
| NASM (Intel syntax) | GAS (AT&T syntax, `boot.S`) | Easier to read: `mov esp, stack_top` vs `movl $stack_top, %esp` |
| `grub-file` check right after linking | Find out when QEMU doesn't boot | A broken Multiboot header fails *the build*, with a clear cause |
| ISO + `-cdrom` | `qemu -kernel` | Tests the real GRUB boot path |

### Project layout

```
Makefile
ROADMAP.md
boot/grub/grub.cfg        GRUB menu config (copied into the ISO)
kernel/
  arch/i386/              ALL CPU-specific code lives here
    boot.asm              Multiboot header, stack, _start
    linker.ld             memory layout of the kernel
  kernel/                 architecture-independent kernel code (all subfolders are built)
    kernel.c              kernel_main
    drivers/              device drivers (vga.c, …)
    include/kernel/       kernel headers (-Ikernel/kernel/include → #include <kernel/vga.h>)
Scripts/debug.gdb         GDB startup script (see 00-debugging.md)
compile_flags.txt         same flags for the editor's clangd (include path, freestanding, i686 target)
docs/                     one doc per milestone
build/                    generated — gitignored
```

## 4. Implementation walkthrough

File: `Makefile`

### Targets

| Command | What it does |
|---|---|
| `make` / `make all` | Build `build/blueberry.kernel` and check it with `grub-file` |
| `make iso` | Kernel + `build/blueberry.iso` |
| `make run` | Everything, then boot in QEMU |
| `make debug` | Boot in QEMU frozen, waiting for GDB (see [00-debugging.md](00-debugging.md)) |
| `make gdb` | Start GDB connected to QEMU |
| `make clean` | Delete `build/` |

### Flags, and why each one is needed

**Compiler (`CFLAGS`)**

| Flag | Why |
|---|---|
| `-ffreestanding` | There is no OS and no hosted libc. GCC stops assuming `main` is the entry point and that `printf`/`memcpy` etc. behave like the standard library. Only the freestanding headers (`<stdint.h>`, `<stddef.h>`, `<stdbool.h>`, `<stdarg.h>`, …) are available. |
| `-std=gnu11` | C11 plus GNU extensions (`__asm__`, `__attribute__`) |
| `-O2` | Optimize. It makes GDB stepping jumpier; switch to `-O0` temporarily if that gets confusing. |
| `-g` | Debug info (DWARF), which lets GDB show C source lines and variables |
| `-Wall -Wextra` | Extra warnings. In a kernel, a warning is often a real bug. |
| `-Ikernel/kernel/include` | Lets us write `#include <kernel/vga.h>` |
| `-MMD -MP` | Writes a `.d` file per object listing the headers it included, so editing a header rebuilds its users. `-MP` avoids errors when a header is deleted. |

**Assembler (`ASFLAGS`)**

| Flag | Why |
|---|---|
| `-f elf32` | Output 32-bit ELF objects so they can be linked with GCC's objects |
| `-g -F dwarf` | DWARF debug info, so GDB can show lines of `boot.asm` |

**Linker (`LDFLAGS`, `LDLIBS`)**: we link through `i686-elf-gcc`, which calls `ld`.

| Flag | Why |
|---|---|
| `-T linker.ld` | Use our memory layout (load at 1 MiB, header first) instead of the default one for user programs |
| `-nostdlib` | Don't link libc or the C startup files (`crt0.o`, `crti.o`…). `boot.asm` is our startup code. |
| `-lgcc` | GCC's small helper library (e.g. 64-bit division on a 32-bit CPU). GCC may emit calls to it even if we never call it ourselves. It must come **after** the objects. |

### The ISO

```
build/isodir/
  boot/
    blueberry.kernel      ← our ELF
    grub/grub.cfg         ← menu: multiboot /boot/blueberry.kernel
```

`grub-mkrescue` (which uses `xorriso`) adds GRUB itself and makes the folder a bootable
ISO. Its output is very long. Only the last line, `completed successfully`, matters.

`grub.cfg`:
```
set timeout=0        # boot immediately (-1 = wait forever)
set default=0        # first menu entry
menuentry "blueberry" {
    multiboot /boot/blueberry.kernel    # 'multiboot' = use the Multiboot 1 protocol
}
```

## 5. How to test / verify

**Done when:** `make` builds and `make run` starts QEMU. ✅

```sh
make clean && make iso      # everything builds, grub-file passes
make                        # second time: "Nothing to be done for 'all'"
touch kernel/kernel/kernel.c && make   # only kernel.o recompiles + relink
make run                    # QEMU opens, GRUB boots the kernel
```

In QEMU: **Ctrl+Alt+2** → `info registers` → `EAX=2badb002`, `HLT=1`. **Ctrl+Alt+1** to go back.

## 6. What breaks it (experiments)

| Experiment | What happened |
|---|---|
| Comment after a value: `ARCH ?= i386    # comment` | `make: *** kernel/arch/i386: Is a directory. Stop.` The spaces before `#` become part of the value, so `$(ARCHDIR)/linker.ld` turns into two words: `kernel/arch/i386` and `/linker.ld`. **This bug really happened during setup.** |
| Wrong Multiboot checksum | `grub-file` exits with an error → `make: *** Deleting file 'build/blueberry.kernel'`. `.DELETE_ON_ERROR` removed the bad file, so the next `make` tries again instead of saying "up to date". |
| Old toy Makefile: `hello.o:` with no prerequisites | Editing `hello.c` did *not* rebuild. `make` only knows what you list as a prerequisite. |
| Recipe indented with spaces | `missing separator`. Recipes must start with a TAB. |

## 7. Pitfalls & lessons learned

- **Never put comments on the same line as a variable value.** Put them on the line above.
- **TABs, not spaces**, in recipes.
- `grub-mkrescue` needs `xorriso` (and `mtools` for EFI images) installed, otherwise it fails with confusing errors.
- The link order of objects doesn't matter for layout. The **linker script** decides it.
  But `-lgcc` must come after the objects that need it.
- `build/` is gitignored, so generated files never get committed (the old repo committed `sysroot/` and `isodir/`).

## 8. 64-bit notes

- `make ARCH=x86_64` will select `kernel/arch/x86_64/`. `CC`, `QEMU`, and some flags also need to
  change per arch. Plan: move them into an `ifeq ($(ARCH),x86_64)` block.
- x86_64 needs extra flags: `-mcmodel=kernel -mno-red-zone -mno-sse -mno-mmx -mno-sse2`
  (see milestone 9.3), and NASM `-f elf64`.

## 9. References

- GNU Make manual: <https://www.gnu.org/software/make/manual/> (Automatic Variables, Pattern Rules, Phony Targets)
- OSDev Wiki: [GCC Cross-Compiler](https://wiki.osdev.org/GCC_Cross-Compiler),
  [Why do I need a Cross Compiler?](https://wiki.osdev.org/Why_do_I_need_a_Cross_Compiler%3F),
  [Bare Bones](https://wiki.osdev.org/Bare_Bones), [Libgcc](https://wiki.osdev.org/Libgcc)
- GCC manual: `-ffreestanding`, `-MMD`

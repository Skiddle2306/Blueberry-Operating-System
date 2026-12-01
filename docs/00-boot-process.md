# 0 — The Boot Process (BIOS → GRUB → Multiboot → `_start`)

> **Status:** done   ·   **Arch:** i386
> **Branch / tag:** `main` / —

## 1. Concept

When you press the power button, the CPU knows nothing: not your OS, not the disk,
not even how much RAM there is. Booting is a **chain of programs**, where each one
is just smart enough to load the next one:

```
Power on → CPU reset → BIOS firmware → GRUB (bootloader) → _start (boot.asm) → kernel_main (C)
           └──────────── real mode, 16-bit ────────────┘   └──── protected mode, 32-bit ────┘
                                                 GRUB switches modes here ↑
```

Blueberry uses **GRUB** as the bootloader and the **Multiboot 1** standard as the contract
between GRUB and the kernel. That means we don't write a bootloader. Our code starts
running in 32-bit protected mode, with the kernel already loaded at 1 MiB.

## 2. How the hardware works

### 2.1 Stage 1: CPU reset

After power-on (or a reset) every x86 CPU, 64-bit ones included:

1. Starts in **real mode**, the 16-bit mode of the 1978 8086, kept for backward compatibility.
2. Executes the instruction at the **reset vector**, physical address `0xFFFFFFF0`,
   which the motherboard maps to the firmware ROM chip.

You can see this in GDB: right after `make debug` + `make gdb` connect, GDB shows
`0x0000fff0 in ?? ()`. That's the CPU frozen at the reset vector (CS base `0xFFFF0000` + IP `0xFFF0`).

| | Real mode | Protected mode |
|---|---|---|
| Register size | 16-bit | 32-bit |
| Addressable memory | 1 MiB | 4 GiB |
| Address calculation | `segment × 16 + offset` | through descriptors in the **GDT** |
| Memory protection | none | privilege rings 0–3 |
| BIOS services (`int 0x10` …) | available | **not available** |

Example real-mode address: `0x07C0:0x0000` → `0x07C0 × 16 + 0x0000` = `0x7C00`.
The largest address you can form is `0xFFFF:0xFFFF` = `0x10FFEF`, roughly 1 MiB. That's why the
first megabyte of a PC is special.

### 2.2 Stage 2: BIOS

The BIOS is firmware in ROM. Under QEMU it's **SeaBIOS**. It:

1. Runs **POST** (Power-On Self Test): finds the RAM and sets up basic hardware (VGA, keyboard controller).
2. Builds tables for later code to read, such as the **memory map** (usable vs. reserved RAM).
3. Finds a boot device and loads a small piece of it into RAM:
   - **Hard disk:** loads the first 512-byte sector (the **MBR**) to `0x7C00` and jumps there.
     The sector must end with `0x55 0xAA`.
   - **CD (our case, `-cdrom`):** follows the **El Torito** standard. A boot catalog on
     the disc points to the boot image to load.

### 2.3 The first megabyte of memory

```
0x00000000 ┌───────────────────────────────────┐
           │ Real-mode IVT, BIOS data area     │
0x00007C00 │ ← MBR boot sector is loaded here  │
           │ usable low memory                 │
0x0009FC00 ├───────────────────────────────────┤
           │ EBDA (Extended BIOS Data Area)    │
0x000A0000 ├───────────────────────────────────┤
           │ VGA memory (0xB8000 = text mode)  │
0x000C0000 ├───────────────────────────────────┤
           │ Video BIOS, BIOS ROM              │
0x00100000 ├───────────────────────────────────┤ ← 1 MiB: our kernel goes HERE
           │ free RAM …                        │
```

That's why the linker script says `. = 1M`: below 1 MiB everything is crowded with
BIOS data, video memory, and ROM.

### 2.4 Stage 3: GRUB

GRUB loads in stages because the first piece has to fit in a tiny boot area:

1. A small first stage (loaded by the BIOS) loads the rest of GRUB.
2. Full GRUB has filesystem drivers, reads `boot/grub/grub.cfg`, and shows the menu.
3. Our `grub.cfg` says `multiboot /boot/blueberry.kernel`, so GRUB:
   - searches the **first 8 KiB** of the file for the **Multiboot header**,
   - reads the **ELF program headers** and copies each segment to its address (1 MiB),
   - collects boot information (memory map, command line, modules) into the
     **Multiboot info struct**,
   - switches the CPU into **32-bit protected mode**,
   - jumps to the ELF **entry point** (`ENTRY(_start)` in the linker script).

### 2.5 The Multiboot 1 header

Three 32-bit values, **4-byte aligned**, somewhere in the **first 8192 bytes** of the file:

```
offset  field      value in Blueberry
+0      magic      0x1BADB002
+4      flags      0x00000003   (bit 0 ALIGN: page-align modules; bit 1 MEMINFO: give me memory info)
+8      checksum   0xE4524FFB   (= -(magic + flags), so magic + flags + checksum = 0 mod 2^32)
```

The checksum shows GRUB that these 12 bytes really are a header and not random data
that happens to contain `0x1BADB002`.

### 2.6 Stage 4: CPU state when `_start` runs

This is what the Multiboot spec guarantees. Everything later in the OS builds on it.

| State | Value | Consequence for Blueberry |
|---|---|---|
| Mode | 32-bit protected mode, **paging off** | Addresses are physical addresses (until Phase 4) |
| `EAX` | `0x2BADB002` | Proof that a Multiboot loader started us |
| `EBX` | physical address of the Multiboot info struct | Passed to `kernel_main` (used in 2.4). Observed: `0x10000` |
| `CS` | 32-bit code segment, base 0, limit 4 GiB | Works, but it's GRUB's segment → load our own GDT in 3.1 |
| `DS/ES/FS/GS/SS` | data segments, base 0, limit 4 GiB | Same as above |
| `GDTR` | may point to memory we overwrite | We must not rely on it → milestone 3.1 |
| `IDTR` | undefined | No interrupt handlers → keep interrupts off until 3.2 |
| `EFLAGS.IF` | 0 (interrupts disabled) | Nothing can interrupt us yet |
| A20 line | enabled | We can use memory above 1 MiB |
| **`ESP`** | **undefined** | **No stack, so C cannot run yet.** That's why `boot.asm` exists |

## 3. Design decisions

| Decision | Alternative | Why |
|---|---|---|
| Use GRUB | Write our own bootloader | A bootloader (disk drivers, ELF parsing, mode switch) is a whole project. GRUB lets us start at the interesting part. |
| Multiboot **1** | Multiboot 2 | Simpler header and info struct. We switch to Multiboot 2 for 64-bit (milestone 9.2). |
| Legacy BIOS boot (QEMU default) | UEFI | Matches Multiboot 1, and we see the classic boot chain. UEFI is in Phase 10. |
| Boot from an ISO (`-cdrom`) | `qemu -kernel` | `-kernel` skips GRUB entirely. The ISO tests the same path a real machine would use. |

## 4. Implementation walkthrough

This is a concept doc. The code is described in:
- [`00-build-system.md`](00-build-system.md): how the ISO is made
- [`01-boot.md`](01-boot.md): `boot.asm` (header, stack, `_start`)
- [`01-linker-script.md`](01-linker-script.md): why the kernel ends up at 1 MiB

## 5. How to test / verify

```sh
make debug      # terminal 1
make gdb        # terminal 2
```

| GDB command | Observed | Proves |
|---|---|---|
| (first line after connecting) | `0x0000fff0 in ?? ()` | CPU starts at the reset vector in real mode |
| `p/x magic` | `0x2badb002` | GRUB booted us as a Multiboot kernel |
| `p/x mbi_addr` | `0x10000` | GRUB put the info struct at 64 KiB |
| `x/3xw 0x100000` | `0x1badb002 0x00000003 0xe4524ffb` | Our header sits at 1 MiB |

## 6. What breaks it (experiments)

| Experiment | Result |
|---|---|
| Checksum off by one | `grub-file --is-x86-multiboot` fails, so the build fails (see 00-build-system) |
| Header placed after 9 KiB of code | `grub-file` fails: GRUB only searches the first 8 KiB |
| Removed `mov esp, stack_top` | **Still worked**, with ESP ≈ `0x7ff00` (GRUB's old stack). It ran only by luck: the spec says ESP is undefined, and GRUB's stack lives in memory we'll later treat as free. |
| Removed `. = 1M` (kernel linked at 0) | **Still booted**: GRUB loaded the code at address 0 and EIP ended at `0x21`. It overwrote the real-mode IVT and BIOS data area, which we'll need when we read BIOS data. The broken kernel worked, so a passing test doesn't prove the kernel is correct. |

## 7. Pitfalls & lessons learned

- "It boots" is not the same as "it's correct". Two of the experiments above worked by accident.
  Rely on the **spec's** guarantees, not on what happens to work in QEMU.
- GRUB's protected-mode setup is borrowed. The GDT and stack are GRUB's until we replace them.
- BIOS interrupts (`int 0x10` to print, etc.) are real-mode only. Once GRUB has switched
  to protected mode, we write to hardware directly (VGA at `0xB8000`, serial ports).

## 8. 64-bit notes

- Multiboot 1 can only start us in **32-bit** mode. For x86_64 we either:
  - use **Multiboot 2** + our own 32→64-bit trampoline (enable PAE, build a PML4,
    set `EFER.LME`, enable paging, far-jump to 64-bit code), see milestone 9.2, or
  - use the **Limine** bootloader, which starts the kernel directly in long mode.
- UEFI firmware skips real mode completely and loads a PE executable.

## 9. References

- Multiboot 1 specification: <https://www.gnu.org/software/grub/manual/multiboot/multiboot.html>
  (sections 3.1 "OS image format" and 3.2 "Machine state")
- OSDev Wiki: [Boot Sequence](https://wiki.osdev.org/Boot_Sequence),
  [Real Mode](https://wiki.osdev.org/Real_Mode), [Memory Map (x86)](https://wiki.osdev.org/Memory_Map_(x86)),
  [Multiboot](https://wiki.osdev.org/Multiboot)
- Intel SDM Vol. 3A, §9.1 "Initialization overview" (processor state after reset)

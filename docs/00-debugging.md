# 0.2 — GDB Debugging Workflow

> **Status:** done   ·   **Arch:** i386
> **Branch / tag:** `main` / —

## 1. Concept

A kernel can't be debugged like a normal program. There's no OS under it to run `gdb ./program`.
Instead, **QEMU acts as the debug target**: it has a built-in GDB server that can
pause the virtual CPU, read and write its registers and memory, and set breakpoints.
GDB connects to it over TCP, the same way it would debug a program on another machine.

This is set up now, before the hard parts, because interrupts and paging (Phases 3–4)
tend to fail **silently**: the screen stays black or QEMU reboots. GDB lets you see why.

## 2. How it works

```
Terminal 1                          Terminal 2
┌──────────────────────┐            ┌───────────────────────────┐
│ make debug           │            │ make gdb                  │
│ QEMU, CPU frozen at  │◄── TCP ────│ GDB: loads symbols from   │
│ power-on (-S), GDB   │   :1234    │ build/blueberry.kernel,   │
│ server on :1234 (-s) │            │ connects, break, continue │
└──────────────────────┘            └───────────────────────────┘
```

- **`-s`** = `-gdb tcp::1234`. QEMU listens for GDB on port 1234.
- **`-S`**: don't start the CPU. It waits frozen at the reset vector until GDB says `continue`.
  Without it, the kernel would be long past `kernel_main` before GDB connected.
- **Symbols come from the ELF, not from QEMU.** QEMU only knows raw addresses. GDB maps
  `0x100020` ↔ `kernel_main` ↔ `kernel.c:7` using the debug info from `-g` (C) and
  `-g -F dwarf` (NASM). That's why `file build/blueberry.kernel` is the first command.
- Breakpoints are handled inside QEMU, so they work even before paging, interrupts, or any OS
  support exists.

## 3. Design decisions

| Decision | Alternative | Why |
|---|---|---|
| Two terminals (`make debug` + `make gdb`) | One target that backgrounds QEMU | Simple. QEMU's window and serial output stay visible, and each can be closed on its own. |
| Commands in `Scripts/debug.gdb` | A `.gdbinit` in the project root | GDB refuses to auto-load a local `.gdbinit` unless you whitelist it (`auto-load safe-path`). `-x file` always works. |
| `-no-reboot` on all QEMU runs | Default (reboot on triple fault) | A crash stops QEMU instead of rebooting in a loop, so the state can be inspected. |
| Keep `-O2` | `-O0` | Debug the code we actually run. Switch to `-O0` temporarily if stepping gets confusing. |

## 4. Implementation walkthrough

### `Makefile`

```make
QEMUFLAGS := -cdrom $(ISO) -serial stdio -no-reboot

debug: $(ISO)
	$(QEMU) $(QEMUFLAGS) -s -S

gdb: $(KERNEL)
	gdb -q -x Scripts/debug.gdb
```

### `Scripts/debug.gdb`

```gdb
file build/blueberry.kernel      # load symbols (names, line numbers) from our ELF
target remote localhost:1234     # connect to QEMU's GDB server
break kernel_main                # stop when C code starts
continue                         # let the frozen CPU run
```

Paths are relative to the project root, because `make` runs GDB from there.
The system `gdb` works. It reads the ELF header and switches to i386 automatically,
so no cross-gdb is needed.

### `kernel.c`: made debuggable

```c
void kernel_main(uint32_t magic, uint32_t mbi_addr) {
    (void)magic; (void)mbi_addr;
    while (1) { __asm__ volatile ("hlt"); }
}
```

`kernel_main` loops on `hlt` instead of returning, so after a `Ctrl+C` the CPU is
inside our C function.

## 5. How to test / verify

**Done when:** `make debug` runs QEMU with `-s -S`, and GDB attaches and stops at `kernel_main`. ✅

```sh
make debug     # terminal 1
make gdb       # terminal 2
```

Observed output:
```
0x0000fff0 in ?? ()
Breakpoint 1 at 0x100020: file kernel/kernel/kernel.c, line 7.

Breakpoint 1, kernel_main (magic=732803074, mbi_addr=65536) at kernel/kernel/kernel.c:7
7	        __asm__ volatile ("hlt");
```
(`732803074` = `0x2badb002`, `65536` = `0x10000`)

### Command cheat sheet

| Command | Meaning |
|---|---|
| `c` | continue |
| `Ctrl+C` | pause the CPU wherever it is |
| `n` / `s` | next line / step into (C) |
| `si` / `ni` | step one instruction / step over a call (asm) |
| `bt` | backtrace (who called whom) |
| `p/x var` | print in hex |
| `info registers` (`i r`) | all registers; `i r esp eip` for specific ones |
| `x/3xw 0x100000` | examine memory: 3 words, hex |
| `x/10i $eip` | disassemble the next 10 instructions |
| `break _start` / `b *0x100010` | break on a symbol / on an address |
| `tui enable` | split view with source code |
| `q` | quit GDB (close QEMU separately) |

### Useful checks right now

| Command at `kernel_main` | Observed | Meaning |
|---|---|---|
| `bt` | `#1 0x0010001c in _start () at kernel/arch/i386/boot.asm:28` | Called from our asm. GDB knows the asm line thanks to `-F dwarf` |
| `p/x magic` | `0x2badb002` | GRUB's Multiboot magic, passed via `push eax` |
| `p/x $esp` | `0x104ff4` | Inside our 16 KiB stack (`stack_top` = `0x105000`) |
| `x/3xw $esp` | `0x0010001c 0x2badb002 0x00010000` | The stack: return address, `magic`, `mbi_addr` |
| `x/3xw 0x100000` | `0x1badb002 0x00000003 0xe4524ffb` | Multiboot header at 1 MiB |

## 6. What breaks it (experiments)

**ESP at `_start` vs. `kernel_main`.** With `break _start`, ESP = `0x7ff00`. That's
GRUB's leftover stack: `_start`'s first instruction (`mov esp, stack_top`) hasn't run yet.
At `kernel_main`, ESP = `0x104ff4`. Difference from `stack_top` (`0x105000`): 12 bytes =
`push ebx` (4) + `push eax` (4) + the return address pushed by `call` (4). That matches
`x/3xw $esp` above.

**Removed `mov esp, stack_top`.** It still reached `kernel_main` (ESP = `0x7fef4`, still
on GRUB's stack), and `magic` was still correct. Bugs like this go unnoticed until something
else overwrites that memory. GDB is the tool that shows it.

## 7. Pitfalls & lessons learned

- If GDB says `Connection refused`, start `make debug` first.
- If GRUB's `timeout=-1` is set, you have to press Enter in the QEMU window after `continue`,
  or the breakpoint is never hit.
- After editing code: rebuild (`make debug` does it) **and** restart GDB so it reloads the
  symbols. Old symbols + new binary = breakpoints in the wrong place.
- With `-O2`, GDB may print `<optimized out>` or jump between lines. That's normal.
- `0x0000fff0 in ?? ()`: `??` because no symbol exists for BIOS code. It's not an error.

## 8. 64-bit notes

- In long mode, use `set architecture i386:x86-64`. Because the CPU switches modes
  during boot (16 → 32 → 64-bit), GDB can get confused by the register size. Common fix:
  connect after the switch, or use hardware breakpoints (`hbreak`) on 64-bit code.
- `-s -S` and the script work the same way otherwise.

## 9. References

- QEMU docs: [GDB usage](https://www.qemu.org/docs/master/system/gdb.html)
- OSDev Wiki: [Kernel Debugging](https://wiki.osdev.org/Kernel_Debugging),
  [QEMU and GDB in long mode](https://wiki.osdev.org/QEMU_and_GDB_in_long_mode)
- GDB manual: `x` command, remote debugging (`target remote`)

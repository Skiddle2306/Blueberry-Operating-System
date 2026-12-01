# ============================================================
#  Blueberry OS — GDB startup script
#  Used by: make gdb   (run `make debug` in another terminal first)
#
#  GDB runs these lines in order, exactly as if you typed them.
#  Paths are relative to the project root (where make runs gdb).
# ============================================================

# Load symbols (function names, source line numbers) from our kernel.
# QEMU only knows raw memory and registers; the names come from this ELF.
file build/blueberry.kernel

# Connect to QEMU's built-in GDB server (QEMU flag -s = port 1234).
target remote localhost:1234

# Stop as soon as our C code starts.
break kernel_main

# QEMU was started frozen (-S); let the CPU run until the breakpoint.
continue

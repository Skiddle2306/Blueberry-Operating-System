# <Milestone number> — <Feature name>

> **Status:** planned | in progress | done   ·   **Arch:** i386 | x86_64 | generic
> **Branch / tag:** `feature/<name>` / `m<N.N>-<name>`

## 1. Concept
What is this, and why does an OS need it? Explain it as if to someone who knows C but not OS internals.

## 2. How the hardware works
Registers, data structures, and bit layouts (draw diagrams). Cite the Intel SDM section / OSDev page.

```
 63        56 55  52 51  48 47        40 39               16 15                0
+------------+------+------+------------+-------------------+------------------+
|            |      |      |            |                   |                  |
+------------+------+------+------------+-------------------+------------------+
```

## 3. Design decisions
What I chose, the alternatives, and why. (e.g. "bitmap PMM instead of a free stack because…")

## 4. Implementation walkthrough
- Files: `kernel/arch/i386/...`, `kernel/...`
- Main functions and what they do
- **Assembly used here** (if any) — explained line by line and why it can't be written in C

## 5. How to test / verify
QEMU flags, GDB commands, expected output. Include the "Done when" check from the roadmap.

## 6. What breaks it (experiments)
Things I broke on purpose and what happened (triple fault? #GP? garbage output?).

## 7. Pitfalls & lessons learned

## 8. 64-bit notes
What changes in x86_64 (for use in Phase 9).

## 9. References

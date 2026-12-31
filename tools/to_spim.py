#!/usr/bin/env python3
"""Convert llc MIPS output into a SPIM-compatible assembly file.

Strips GNU assembler directives and comments, renames LLVM local labels,
remaps $1 ($at) to $26 ($k0), normalizes 3-operand teq traps from sdiv,
and appends SPIM syscall runtime helpers for COOL.
"""

import re
import sys


RUNTIME_HELPERS = [
    "",
    "# --- COOL SPIM Runtime Helpers ---",
    "__cool_out_int:",
    "\tli $v0, 1",
    "\tsyscall",
    "\tjr $ra",
    "\tnop",
    "",
    "__cool_out_char:",
    "\tli $v0, 11",
    "\tsyscall",
    "\tjr $ra",
    "\tnop",
    "",
    "__cool_in_int:",
    "\tli $v0, 5",
    "\tsyscall",
    "\tjr $ra",
    "\tnop",
    "",
    "__cool_alloc:",
    "\tli $v0, 9",
    "\tsyscall",
    "\tjr $ra",
    "\tnop",
    "",
    "__cool_abort:",
    "\tli $v0, 10",
    "\tsyscall",
    "\tjr $ra",
    "\tnop",
]


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: to_spim.py <llc-output.s>", file=sys.stderr)
        return 1

    with open(sys.argv[1], "r", encoding="utf-8") as f:
        lines = f.read().splitlines()

    out = [".text", ".globl main"]

    for raw in lines:
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue

        # Drop LLVM's end-of-function bookkeeping label, e.g. $func_end0:
        if line.startswith("$func_end"):
            continue

        # Rename LLVM's basic-block labels and local labels.
        line = line.replace("$BB", "BB").replace(".L", "L")

        # LLVM uses $1 as its assembler temporary, but SPIM reserves $1 ($at).
        line = re.sub(r"\$1(?![0-9])", "$26", line)

        # SPIM rejects 3-operand `teq $r1, $r2, 7` emitted by llc after `sdiv`.
        line = re.sub(r"^(teq\s+\$\w+\s*,\s*\$\w+)\s*,\s*\d+$", r"\1", line)

        # Keep labels (including renamed labels), drop all GNU directives.
        if line.startswith(".") and not line.endswith(":"):
            continue

        out.append(line)

    out.extend(RUNTIME_HELPERS)
    sys.stdout.write("\n".join(out) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
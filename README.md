# COOL-to-MIPS32 Compiler (`coolc`)

A C++17 compiler for **COOL (Classroom Object-Oriented Language)** extended with 1D integer arrays (`Int[]`). It parses COOL source files using Flex and Bison, performs full 5-pass semantic analysis and type checking, emits global-free **LLVM IR**, and lowers to **MIPS32** assembly executable on **SPIM**—demonstrated with an object-oriented **Conway's Game of Life** simulation.

## Architecture & Pipeline

```text
.cl source
   │
   ▼  Flex (src/lexer.l)
Tokens
   │
   ▼  Bison 3.8 C++ Variant Parser (src/parser.yy -> src/ast.hpp)
Abstract Syntax Tree (AST)
   │
   ▼  5-Pass SymbolTable & TypeChecker (src/semantic.cpp)
Typed AST (Expr::computed_type)
   │
   ▼  Global-Free LLVM IR Generator (src/codegen.cpp)
LLVM IR (.ll)
   │
   ▼  llc (-march=mips -mcpu=mips32 -relocation-model=static -O0)
Raw MIPS32 Assembly (.raw.s)
   │
   ▼  SPIM Translator & Syscall Runtime (tools/to_spim.py)
SPIM-Compatible MIPS32 (.s) ──▶ spim
```

## Key Engineering Highlights

* **Zero-Conflict LALR(1) Grammar with `Int[]` Arrays:** Factored array indexing into an `array_access` non-terminal and added precedence directives (`LET_PREC`, `NEW_PREC`) so `a[i]`, `a[i] <- v`, and `new Int[n]` parse with **0 shift/reduce and 0 reduce/reduce conflicts** under `bison -Wcounterexamples`.
* **Spec-Compliant Front-End:** Supports nested `(* ... *)` comments, COOL Section 10.2 string escapes, right-recursive `let` desugaring, implicit `self` dispatch normalization, and line-numbered diagnostics.
* **5-Pass Semantic Analyzer:** Preloads COOL built-ins (`Object`, `IO`, `Int`, `String`, `Bool`), detects inheritance cycles via 3-color traversal, enforces exact method override signatures, validates `SELF_TYPE` subtyping and Least Upper Bound (`lub`) joins, and enforces strict `Int[]` type rules.
* **SPIM-Safe, Global-Free LLVM IR Backend:**
  * **Uniform `i32` Value Model:** Represents integers, booleans, `void` (`0`), arrays, and object references uniformly as 32-bit values on MIPS32, casting to opaque `ptr` at heap accesses.
  * **Entry-Block `alloca` Hoisting:** Eliminates `phi` nodes and prevents stack growth inside loops.
  * **Length-Prefixed Arrays:** `new Int[n]` allocates `(n + 1) * 4` bytes via SPIM `sbrk` (word 0 = length, words `1..n` = zero-initialized elements).
  * **Prefix-Compatible Objects & Vtable-Free Dispatch:** Objects store `[class_tag | attr_1 | ... | attr_k]` in ancestor-to-child order. Dynamic dispatch devirtualizes unoverridden methods directly and uses `icmp eq` branch chains (avoiding LLVM `switch` jump tables and `.rodata` `%hi`/`%lo` relocations) when overrides exist.
  * **Inline String Printing:** Unrolls `IO.out_string` literals into character syscalls so the final assembly stays pure `.text`.

## Prerequisites (Ubuntu / WSL)

```bash
sudo apt update
sudo apt install -y g++ flex bison llvm spim python3 make
```

Tested with **GNU Bison 3.8**, **Flex 2.6**, **GCC (C++17)**, **LLVM 18 (`llc`)**, and **SPIM**.

## Quick Start

### Build the Compiler
```bash
make
```

### Run the Full Test Suite (Semantic + End-to-End SPIM)
```bash
make test
```

### Run Conway's Game of Life on SPIM
```bash
# Interactive mode (enter any integer seed at the prompt)
make demo

# Scripted mode with a fixed seed
make demo SEED=42
```

### Inspect Typed AST or Generated LLVM IR
```bash
./build/coolc --dump-ast examples/game_of_life.cl
./build/coolc examples/game_of_life.cl > build/out.ll
```

## Sample Output (`make demo SEED=42`)

```text
Enter random seed:
=== Generation 0 (Live: 48) ===
+---------------------+
| # . # . # # # # # . |
| . . . . # . # # . . |
| . # . . # . . . # . |
| . # # . . # # . # . |
| . # # . # . . # # # |
| # . . . # # # . # # |
| # # . . . # . . # # |
| . # . . . . . . . # |
| # # # # . # # . # . |
| # # # . . # . . . . |
+---------------------+
=== Generation 1 (Live: 42) ===
+---------------------+
| . . . # # . . . # . |
| . # . . # . . . . . |
| . # # # # . . . # . |
| # . . . # # # . . . |
| . # . # . # . . . . |
| . # # # . # . . . . |
| # # . . # # # # . . |
| . . . . # # # # . # |
| . . . # # # # . . . |
| # . . # # # # . . . |
+---------------------+
... (evolves through Generation 5)
```

## Test Coverage

* **Semantic Suite (`tests/semantic/`):** Verifies valid `Int[]` and OOP/inheritance/`SELF_TYPE` programs alongside 5 negative cases (inheritance cycles, bad array index type, unsupported `String[]`, mismatched method argument type, and assigning to `self`).
* **End-to-End SPIM Suite (`tests/e2e/`):**
  * `phase3a`: CLI input, `Int[]` allocation/zero-init/length, arithmetic/division, `let` shadowing, `isvoid`, and ASCII rendering.
  * `phase3b`: Multi-class inheritance, `SELF_TYPE` method chaining, `new SELF_TYPE`, dynamic dispatch overrides, static dispatch (`@Parent.m()`), and formal parameter reassignment.
  * `blinker`: 5x5 Conway's Game of Life Blinker oscillator verifying exact `Horizontal -> Vertical -> Horizontal` neighbor-counting and double-buffering behavior.

## License

MIT License — see [LICENSE](LICENSE).
#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

COOLC="build/coolc"
TMP="build/test_out"
mkdir -p "$TMP"

run_spim_test() {
    local name="$1"
    local src="$2"
    local expected_file="$3"
    local input_file="${4:-}"

    "$COOLC" "$src" > "$TMP/${name}.ll"
    llc -march=mips -mcpu=mips32 -relocation-model=static -O0 \
        "$TMP/${name}.ll" -o "$TMP/${name}.raw.s"

    if grep -qE '%hi|%lo|\.rodata' "$TMP/${name}.raw.s"; then
        echo "FAIL [$name]: unexpected relocation or .rodata in MIPS output"
        exit 1
    fi

    python3 tools/to_spim.py "$TMP/${name}.raw.s" > "$TMP/${name}.s"

    local actual
    if [ -n "$input_file" ]; then
        actual="$(spim -file "$TMP/${name}.s" < "$input_file" | sed '1,/^Loaded:/d')"
    else
        actual="$(spim -file "$TMP/${name}.s" | sed '1,/^Loaded:/d')"
    fi

    local expected
    expected="$(cat "$expected_file")"

    if [ "$actual" = "$expected" ]; then
        echo "PASS [e2e] $name"
    else
        echo "FAIL [e2e] $name"
        echo "--- Expected ---"
        echo "$expected"
        echo "--- Actual ---"
        echo "$actual"
        exit 1
    fi
}

echo "=== 1. Semantic Analysis Tests ==="
for f in tests/semantic/valid_*.cl; do
    if "$COOLC" --dump-ast "$f" > /dev/null; then
        echo "PASS [semantic-valid] $(basename "$f")"
    else
        echo "FAIL [semantic-valid] $(basename "$f")"
        exit 1
    fi
done

for f in tests/semantic/err_*.cl; do
    if "$COOLC" --dump-ast "$f" > /dev/null 2>&1; then
        echo "FAIL [semantic-invalid] $(basename "$f") should have been rejected"
        exit 1
    else
        echo "PASS [semantic-invalid] $(basename "$f")"
    fi
done

echo ""
echo "=== 2. End-to-End LLVM -> MIPS32 -> SPIM Tests ==="
run_spim_test "phase3a" "tests/e2e/phase3a/test_3a.cl" "tests/e2e/phase3a/expected.txt" "tests/e2e/phase3a/input.txt"
run_spim_test "phase3b" "tests/e2e/phase3b/test_3b.cl" "tests/e2e/phase3b/expected.txt" "tests/e2e/phase3b/input.txt"
run_spim_test "blinker" "tests/e2e/blinker/test_blinker.cl" "tests/e2e/blinker/blinker_expected.txt"

echo ""
echo "ALL TESTS PASSED!"
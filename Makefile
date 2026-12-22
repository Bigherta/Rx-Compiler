.DEFAULT_GOAL := test

include config.mk

PYTHON ?= python3
VERBOSE ?= false
# Directory paths below tests, joined with ':'; separate selections with ','.
FILTER ?=
# Optional single stage: semantic, ir, codegen, or optimization.
STAGE ?=
COMPILE_TIMEOUT ?= 30
# RUN_TIMEOUT overrides the per-input defaults in scripts/test.py.
ifneq ($(origin RUN_TIMEOUT),undefined)
export RUN_TIMEOUT
endif

# Export commands as data, so shell quoting survives Make's recipe expansion.
export RX_TEST_BUILD = $(BUILD)
export RX_TEST_SEMANTIC = $(SEMANTIC)
export RX_TEST_IR = $(IR)
export RX_TEST_CODEGEN = $(CODEGEN)
export RX_TEST_RUN = $(RUN)
export RX_TEST_PREPARE_RUN ?= $(PREPARE_RUN)
export FILTER STAGE CLANG COMPILE_TIMEOUT VERBOSE

.PHONY: test test-inliner runtime
test:
	@$(PYTHON) scripts/test.py

# Run the usual I/O checks and also verify which calls survive in the IR.
FILECHECK ?= FileCheck-22
test-inliner: override export FILTER := custom:codegen:function-inliner
test-inliner: export RX_TEST_IR = $(IR) && $(FILECHECK) {source} --input-file={output}
test-inliner: test

# Regenerate and commit this assembly after changing vendor/runtime/runtime.c.
# The OJ C++ build image has no Clang or RV32 cross compiler.
runtime:
	$(CLANG) --target=riscv32-unknown-elf -march=rv32im -mabi=ilp32 \
		-O2 -fno-builtin -S vendor/runtime/runtime.c -o vendor/runtime/runtime.s

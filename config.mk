# Fill in these five commands. See README-EN.md or README-ZH.md for details.

# Used for local IR lowering/regenerating runtime.s, not inside OJ BUILD.
CLANG ?= clang-22

# Optional: build your compiler once before testing. Leave empty if prebuilt.
# {runtime} will be linked into every program.
# Write shared runtime assembly there if your IR/CODEGEN output references it.
# Large frontend/IR translation units need substantial memory; opt in to parallelism.
RX_BUILD_JOBS ?= 1
BUILD = cmake -S . -B target/oj-build -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER=g++-14 \
    -DRX_FAST_BUILD=ON -DRX_USE_SYSTEM_ANTLR=ON && \
    cmake --build target/oj-build --target rx_compiler -j$(RX_BUILD_JOBS) && \
    cp vendor/runtime/runtime.s {runtime}

# Required for semantic tests: exit 0 to accept {source}, 1 to reject it.
SEMANTIC = ./target/oj-build/src/rx_compiler --check {source}

# Required for IR tests: write RV32 LLVM IR to {output} (.ll).
IR = ./target/oj-build/src/rx_compiler --emit-ir {source} -o {output}

# Required for codegen/optimization tests: write RV32IM assembly to {output} (.s).
CODEGEN = ./target/oj-build/src/rx_compiler {source} -o {output}

# Build REIMU before timing individual runs. A custom RUN can supply its own
# PREPARE_RUN if it also needs a setup step.
ifeq ($(origin RUN),undefined)
PREPARE_RUN ?= xmake f -y -P vendor/REIMU -m release -o target/reimu && \
    xmake -y -P vendor/REIMU reimu
# Run the assembly with the BUILD runtime in REIMU.
RUN = xmake run -P vendor/REIMU reimu --memory=256M --stack=1M \
    -f {output},{runtime} -o {stdout} -p {profile} 1>&2
endif

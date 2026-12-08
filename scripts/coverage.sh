#!/usr/bin/env bash
# Run a regression stage locally or in CI, then report handwritten code.
set -euo pipefail

cd "$(dirname "$0")/.."
PYTHON=${PYTHON:-python3}
stage=${1:-semantic}
case "$stage" in
  semantic)
    default_filter=official:semantic,custom
    coverage_sources='src/(Frontend|AST)/'
    ;;
  ir)
    default_filter=
    coverage_sources='src/(Frontend|AST|IR)/'
    ;;
  codegen)
    default_filter=official:codegen,custom:codegen
    coverage_sources='src/(Frontend|AST|IR|backend)/'
    ;;
  optimization)
    default_filter=official:optimization,custom
    coverage_sources='src/(Frontend|AST|IR|backend|Optimization)/'
    ;;
  *)
    echo "Usage: $0 [semantic|ir|codegen|optimization]" >&2
    exit 2
    ;;
esac

build_dir=target/coverage-build
report_dir=target/coverage
fast_build=OFF
build_command=
if [[ "$stage" != semantic ]]; then
  build_dir+="-$stage"
  report_dir+="-$stage"
  fast_build=ON
  runtime_copy='cp vendor/runtime/runtime.s {runtime}'
  build_command=${BUILD:-"$runtime_copy"}
fi

cmake -S . -B "$build_dir" \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++-14 \
  -DRX_USE_SYSTEM_ANTLR=OFF -DRX_FAST_BUILD="$fast_build" -DRX_ENABLE_COVERAGE=ON
cmake --build "$build_dir" --target rx_compiler -j2

# Each report describes this test run, not accumulated results from older runs.
find "$build_dir" -type f -name '*.gcda' -delete

compiler="./$build_dir/src/rx_compiler"
make_args=(
  "PYTHON=$PYTHON" "STAGE=$stage" "FILTER=${FILTER:-$default_filter}"
  "BUILD=$build_command"
  "SEMANTIC=$compiler --check {source}"
  "IR=$compiler --emit-ir {source} -o {output}"
  "CODEGEN=$compiler {source} -o {output}"
)
if [[ -n "${RUN:-}" ]]; then
  make_args+=("RUN=$RUN")
fi
test_status=0
make test "${make_args[@]}" || test_status=$?

# Generate a partial report even when a regression test fails; keep its exit code.
mkdir -p "$report_dir"
"$PYTHON" -m gcovr "$build_dir" \
  --gcov-executable gcov-14 \
  --root . \
  --filter "$coverage_sources" --filter 'src/main\.cpp$' \
  --exclude 'src/Frontend/ASTPrinter\.(cpp|hpp)$' \
  --exclude-throw-branches --exclude-unreachable-branches \
  --html-details "$report_dir/index.html" \
  --txt "$report_dir/branches.txt" --txt-metric branch \
  --json-summary "$report_dir/summary.json" \
  --print-summary

exit "$test_status"

# Rx 编译器

Rx 编译器课程项目仓库。仓库包含 Rx 语言的 ANTLR 文法与生成的 C++ Parser、Rust `rx` crate、官方测试框架以及 REIMU RV32IM 模拟器子模块。

## 项目结构

| 路径 | 说明 |
| --- | --- |
| `crates/rx/` | Rust `rx` crate 的源码。 |
| `grammar/` | Rx 语言的 ANTLR lexer/parser 文法。 |
| `src/Parser/` | 从文法生成的 C++ Lexer、Parser、Visitor 和 Listener 接口。 |
| `docs/parser.md` | Parser C++ 接口用法与错误处理说明。 |
| `tests/official/` | 官方测试用例（Git 子模块）；`tests/custom/` 可放置本地测试。 |
| `tests/custom/ir/` | 由 `make test` 统一执行的自定义 IR 用例、输入输出及清单。 |
| `scripts/test.py` | 测试运行器；由根目录 `make test` 调用。 |
| `vendor/REIMU/` | REIMU 模拟器（Git 子模块）。 |
| `config.mk` | 测试运行器调用的构建、语义检查、IR、代码生成和执行命令。 |

## 获取子模块

克隆仓库后初始化子模块：

```sh
git submodule update --init --recursive
```

## 构建 Parser 库

项目使用 CMake 构建静态库 `rx_parser`，并通过 `vendor/antlr4-cpp` 提供 ANTLR C++ runtime：

```sh
cmake -S . -B build
cmake --build build
```

构建默认使用 GCC 14、C++26 和 CMake 3.28 或更新版本。使用方式、入口规则、parse tree 遍历以及错误处理详见 [`docs/parser.md`](docs/parser.md)。文法定义位于 [`grammar/`](grammar/)。

OJ 的 `BUILD` 配置启用 `RX_USE_SYSTEM_ANTLR=ON`，直接链接评测环境预装的 ANTLR C++ runtime，不编译 `vendor/antlr4-cpp`。配置时会打印库版本和路径；当前生成代码要求 runtime 为 **4.13.x**，缺少开发包或版本不兼容时会立即报错，不会退回耗时的源码构建。非标准安装位置可通过 `RX_ANTLR_INCLUDE_DIR` 和 `RX_ANTLR_LIBRARY` 指定。

本地默认仍使用随仓库携带的 runtime；也可显式设置 `-DRX_USE_SYSTEM_ANTLR=OFF`。`RX_FAST_BUILD=ON` 可降低编译器自身的构建耗时。

## 运行测试

测试命令在 [`config.mk`](config.mk) 中配置，根目录 Makefile 调用 Python 测试运行器。`SEMANTIC` 使用 `--check` 仅做前端检查；`IR` 使用 `--emit-ir` 输出 LLVM IR；`CODEGEN` 使用本项目编译器默认输出 RV32IM 汇编。两种输出模式都支持 `-o`；省略时分别写入 `IR.ll` 和 `rx.s`。默认 `BUILD` 链接系统 ANTLR runtime。本地若使用上述 `build` 目录中的随仓库 runtime 构建产物，可运行 `make test BUILD= SEMANTIC='./build/src/rx_compiler --check {source}' FILTER=official:semantic STAGE=semantic`。

运行测试前，需要准备 Python 3 和 xmake；IR 测试还需要 `clang-22`。REIMU 首次构建命令如下：

```sh
xmake f -y -P vendor/REIMU -m release -o target/reimu
xmake -y -P vendor/REIMU
```

运行全部测试：

```sh
make test
```

常用筛选方式：

```sh
make test FILTER=official:semantic
make test FILTER=custom
make test STAGE=ir
make test STAGE=codegen
make test VERBOSE=true
```

`FILTER` 使用冒号分隔目录层级，多个选择用逗号分隔；`STAGE` 可设为 `semantic`、`ir`、`codegen` 或 `optimization`。其他选项（如编译和运行超时）可在 [`Makefile`](Makefile) 中查看。

### 自有后端的 IR 测试

IR 测试统一使用 [`tests/custom/ir/`](tests/custom/ir/README.md) 下的
`.rx`、输入输出文件和 `manifest.json`，不再需要单独运行专项 Python 脚本：

```sh
make test FILTER=custom:ir
make test FILTER=custom:ir:array-ir STAGE=ir
make test FILTER=custom:ir:struct-equality-ir STAGE=ir
```

本目录精简保留 200 个重点 IR 用例；语义拒绝测试由已有前端测试集负责。
也可以显式限定 IR 阶段：

```sh
make test FILTER=custom:ir STAGE=ir
```

此命令使用本项目编译器生成独立的 `.ll` 文件，再通过 `clang-22` 将其编译为 RV32IM 汇编，最后在 REIMU 中执行并比较标准输出。IR 语法或 LLVM 类型错误、REIMU 执行失败、超时、输出不匹配都会使测试失败；不会调用参考 Rust 编译器替代 IR 生成。

本地 `tests/custom/` 清单扩展支持 `"stage": "ir"`，用例必须设置 `compilation_success: true` 并提供至少一组 `io`；空输出使用空 `.out` 文件。已有 `codegen` 用例仍自动派生出同名 IR 用例，不需要修改官方子模块的清单或 Schema。所有 IR 用例复用测试运行器中同一条 Clang/REIMU 流程。`make test STAGE=ir` 会同时选择官方 IR 用例，后端未完成时预期仍有失败。

## 分支覆盖率

覆盖率构建需要 GCC、与其版本匹配的 `gcov` 和 Python 3。它不修改 C++ 源码，也不影响 `config.mk` 中的 OJ 构建；`RX_ENABLE_COVERAGE` 默认关闭。

```sh
python3 -m venv target/coverage-venv
target/coverage-venv/bin/python -m pip install -r scripts/requirements-coverage.txt
PYTHON=target/coverage-venv/bin/python bash scripts/coverage.sh
PYTHON=target/coverage-venv/bin/python bash scripts/coverage.sh ir
PYTHON=target/coverage-venv/bin/python bash scripts/coverage.sh codegen
PYTHON=target/coverage-venv/bin/python bash scripts/coverage.sh optimization
```

脚本为每个阶段使用独立的构建目录，以 `-O0 --coverage` 构建并清除旧计数，再执行该阶段的回归测试。语义报告统计手写的前端，IR 报告再加入 `src/IR/`，Codegen 报告再加入 `src/backend/`，Optimization 报告还统计 `src/Optimization/`。四种报告均排除 AST 打印器、ANTLR runtime、生成的 Parser 和标准库，并过滤异常抛出和不可达分支。运行依赖与对应阶段的普通测试相同。

- `target/coverage/index.html`：逐文件、逐行查看覆盖情况和未执行的分支；打开前保留同目录下所有文件。
- `target/coverage/branches.txt`：每个文件的分支覆盖率。
- `target/coverage/summary.json`：机器可读的覆盖率汇总。

IR、Codegen 和 Optimization 的报告文件名相同，分别写到 `target/coverage-ir/`、`target/coverage-codegen/` 和 `target/coverage-optimization/`。GitHub Actions 独立运行四个阶段，将报告与测试日志上传到 `semantic-coverage`、`ir-test-logs`、`codegen-test-logs` 和 `optimization-test-logs`。Optimization 默认选择官方优化测试及所有自定义目录中声明为 `optimization` 的用例，并保存 REIMU cycles、逐输入 profile 和 `optimization-cycles.json`。测试失败仍会生成已有覆盖率，且保留失败状态。目前不设覆盖率门槛。

## Rx 语言参考

- [Rx 语言规范](https://acmclasscourse-2025.github.io/rx-compiler-specification/)
- `references/`：课程参考资料

# 自定义 IR 测试

本目录有 **27 个独立 IR 用例**。运行器用本项目编译器生成 LLVM IR，再由
`clang-22` 生成 RV32IM 汇编，最后在 REIMU 中执行并逐字节比较标准输出。

## 运行

在仓库根目录执行：

```sh
make test FILTER=custom:ir STAGE=ir
make test FILTER=custom:ir:array-ir
make test FILTER=custom:ir:cfg-pressure
make test FILTER=custom:ir:vec-clone-ir VERBOSE=true
make test FILTER=custom STAGE=ir
```

最后一条还会跑从 `custom:codegen` 自动派生的 47 个 IR 用例。
`FILTER` 选择目录前缀，不支持文件名。

需要 CMake、GCC 14、Python 3、`clang-22`、xmake 和已构建的 REIMU。
REIMU 首次构建：

```sh
xmake f -y -P vendor/REIMU -m release -o target/reimu
xmake -y -P vendor/REIMU
```

默认 `BUILD` 构建本项目编译器，并将已提交的 `vendor/runtime/runtime.s` 复制为共享运行时。
该汇编由产品 `runtime.c` 生成；修改 C 文件后运行 `make runtime` 并提交更新。
不要直接设置 `BUILD=` 来跳过它，否则每次运行新建的运行时文件为空。
命令模板在 `config.mk`；日志、原始 IR、汇编和实际输出位于 `target/tests/run-*/`。

## 按问题定位

| 目录 | 检查点 |
| --- | --- |
| `array-ir/` | 零长度和 4096 元素重复初始化的副作用、下标修改原数组、提前返回、多维和引用元素比较 |
| `cfg-pressure/` | 大量合流块、深层短路、嵌套和连续的带值循环 |
| `control-flow-ir/` | 操作数求值顺序、分支中途返回、短路轨迹、`break` 的值再次跳转、`continue` 后重算条件 |
| `scalar-ir/`、`unit-ir/` | 整数极值、移位量掩码、回绕运算、Unit 实参的副作用 |
| `method-call-ir/` | 同名方法、返回值再借用、接收者与实参求值顺序及中途返回 |
| `struct-expr-ir/`、`struct-equality-ir/` | 乱序初始化、临时字段借用、空结构体、递归树的深克隆与比较、相互递归比较 |
| `clone-ir/`、`vec-clone-ir/` | 零长度字段、多层引用、嵌套 Box、三字节元素的克隆与移除、带填充的元素和同名固有方法 |
| `vec-equality-ir/` | 两个空向量、共享 128 个元素的前缀、第 129 个元素不同及修正后相等 |
| `vec-mutation-ir/` | 扩容后克隆、清空再填、可变引用移动、接收者求值顺序和固定操作序列回放 |

`randomized_reference_model.in` 首项为操作数，之后每两个整数表示一次操作：
`0 x` 追加 `x`，`1 i` 移除下标 `i`。每步用固定数组核对移除值、长度和全部元素。
失配时输出负的操作序号（从 1 开始），成功时输出最终长度和首、中、末元素。

清单使用 `"stage": "ir"`、`"compilation_success": true` 和至少一组 `io`。
无输入用 `"input": null`，空输出用空 `.out`。预期值应独立于待测编译器计算。
例如克隆用例会修改副本并输出原值，从而发现错误共享；这些行为测试不直接断言
LLVM 指令数量、辅助函数调用图、指针身份、容量或分配器内部状态。

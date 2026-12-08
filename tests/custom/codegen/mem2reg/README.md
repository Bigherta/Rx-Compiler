# Mem2reg 回归

9 个源码用例通过 `codegen` 清单同时覆盖自有汇编后端和自动派生的 IR 阶段，
共 18 项测试。预期输出按源码语义独立计算，不从待测编译器生成。

| 用例 | 检查点 |
| --- | --- |
| `replacement_chain` | 单次初始化的替换链、参数与常量汇合 |
| `straight_line` | 顺序读写、同块多次 store、跨槽替换链 |
| `branch_isolation` | 单侧赋值保留初值、兄弟分支使用正确的旧值 |
| `loop_exit` | 零次、一次、多次循环，以及出口的循环携带值 |
| `iterated_frontier` | 条件更新、迭代支配边界、continue 和 break |
| `parallel_phi` | 多个循环 φ 的并行拷贝、非入口临时变量 |
| `bool_phi` | i8 布尔 φ 与 i32 循环计数器 |
| `escaped_slot` | 地址逃逸槽保留，与可提升槽共存 |
| `existing_and_pruned_phi` | 原有表达式 φ 的输入替换、兄弟分支隔离、覆盖后不需要的 φ |

使用已构建的编译器运行，`BUILD` 仍需复制产品运行时：

```sh
make test 'BUILD=cp vendor/runtime/runtime.s {runtime}' \
  FILTER=custom:codegen:mem2reg
```

单独检查 IR 或汇编可分别加 `STAGE=ir`、`STAGE=codegen`。
失败日志按统一规则保存在 `target/tests/run-*/`。
该目录同时被 IR 和 codegen CI 的默认筛选覆盖。

仅输出正确不足以证明进行了提升，还应检查输出 IR：

- `straight_line::compute` 不再包含标量 alloca/load/store。
- `loop_exit::sum` 包含两个 i32 φ，且没有内存形式的循环变量。
- `bool_phi::toggle` 的布尔循环 φ 类型为 i8。
- `escaped_slot::compute` 保留 `escaped` 的 alloca，提升 `promoted`。
- `existing_and_pruned_phi::overwritten` 不需要 φ，最终返回 99。
- `parallel_phi::swap_loop` 的非入口 `old_x` 可保留内存形式。

若本机提供 LLVM 工具，还可对生成的文件运行
`opt-22 -passes=verify -disable-output case.ll`，
直接检查定义支配使用、φ 的前驱与类型等 SSA 约束。

# Mem2reg 回归

4 个源码用例通过 `codegen` 清单同时覆盖自有汇编后端和自动派生的 IR 阶段，
共 8 项测试。另有[内联专项测试](../README.md#函数内联)覆盖二次提升和地址逃逸。

| 用例 | 检查点 |
| --- | --- |
| `iterated_frontier` | 条件更新、迭代支配边界、continue 和 break |
| `parallel_phi` | 两个 i32 交换值、i8 布尔 φ 与 i32 循环计数器 |
| `pointer_phi` | 分支合流后的数组寻址、循环交换指针、取址后传参的引用槽 |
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

- `parallel_phi::swap_loop` 的布尔循环 φ 类型为 i8。
- `pointer_phi::update` 的 GEP 使用 `phi ptr` 结果作为基址；`rotate` 在循环头用两个 `phi ptr` 交换指针。`read` 内联后，`saved` 的 `alloca ptr` 应消失，直接通过 φ 结果读取整数。
- [`escaped-pointer::compute`](../function-inliner/escaped-pointer.rx) 在 `add` 内联后提升 `promoted`，保留传给 `bump` 的 `escaped` 栈槽。
- `existing_and_pruned_phi::overwritten` 不需要 φ，最终返回 99。

若本机提供 LLVM 工具，还可对生成的文件运行
`opt-22 -passes=verify -disable-output case.ll`，
直接检查定义支配使用、φ 的前驱与类型等 SSA 约束。

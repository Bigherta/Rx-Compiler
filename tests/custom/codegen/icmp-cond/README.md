# 比较结果与条件分支

从 `tests/unit/icmp_cond.cpp` 迁移为 Rx 端到端回归，统一使用清单运行：

```sh
make test 'BUILD=cp vendor/runtime/runtime.s {runtime}' \
  FILTER=custom:codegen:icmp-cond
```

3 个源码用例自动覆盖 IR 和自有汇编后端，共 6 项测试。

| 原 C++ 测试 | Rx 覆盖 |
| --- | --- |
| `icmp_ne`、`icmp_ne_zero_first`、`trunc` | `boolean_comparisons`：条件取真、两种操作数顺序 |
| `icmp_eq`、`icmp_eq_zero_first`、`icmp_ne_one` | `boolean_comparisons`：比较 false/true 时正确反转条件 |
| `shared_zext` | `shared_result`：同一比较结果用于分支及布尔合流 |
| `function_scope` | `function_scope`：跨函数同名局部值和参数相互独立 |
| `trunc_plain_i8` | `function_scope`：合法 bool 参数的两种取值 |

测试检查可观察行为，不再断言特定 zext/trunc 指令或精确的 DCE 结果。
任意非规范 i8 值以及直接复用同一优化器实例属于手写 IR/API 测试，
无法由合法 Rx 源码等价表达；本迁移不宣称保留这些白盒断言。

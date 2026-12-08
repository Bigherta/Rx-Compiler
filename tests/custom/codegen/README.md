# 自定义汇编后端测试

用例采用 `tests/official/codegen` 的清单格式：`manifest.json` 为每份 `.rx`
指定输入和预期输出，无输入时使用 `"input": null`。测试用本项目的后端生成
RV32IM 汇编，在 REIMU 中运行，并逐字节比较标准输出。

## 运行

首次运行前先构建 REIMU：

```sh
xmake f -y -P vendor/REIMU -m release -o target/reimu
xmake -y -P vendor/REIMU
```

然后在仓库根目录运行：

```sh
make test FILTER=custom:codegen STAGE=codegen
```

默认会构建编译器并复制运行时。已有编译器时，可以用
`'BUILD=cp vendor/runtime/runtime.s {runtime}'` 跳过构建并保留运行时。

运行器会为 `codegen` 清单自动派生 `ir` 阶段。选择 `STAGE=codegen` 只跑汇编后端；
省略 `STAGE` 则也会通过 `--emit-ir` 和 Clang 运行派生的 IR 测试。
失败日志、汇编和实际输出保存在 `target/tests/run-*/`。

## 覆盖范围

| 用例 | 覆盖重点 |
| --- | --- |
| `empty.rx` | 空函数、无值返回 |
| `arithmetic.rx` | 加、减、乘、取负；常量和 SSA 操作数组合 |
| `immediates.rx` | 加减立即数在 -2049、-2048、-2047、2047、2048、2049 附近的选择 |
| `bitwise.rx` | AND、OR、XOR、按位取反及立即数边界 |
| `division.rx` | 有符号、无符号除法和余数；负数、高位及最小有符号数 |
| `shifts.rx` | 左移、算术右移、逻辑右移；移位量 0、1、31 和 33 |
| `memory.rx` | 局部变量、指针值、引用返回及通过引用间接读写 |
| `bool-memory.rx` | 布尔值的直接和间接字节读写；相邻整数哨兵 |
| `calls.rx` | 零、一、二、八参数调用、a0–a7、嵌套调用、返回值和返回地址 |
| `integer-comparison/` | 整数六种比较的 `0/1` 结果；有符号与无符号顺序、相等边界、最高位和比较立即数 |
| `icmp-cond/` | 比较结果跨块使用、布尔条件及共享结果；替代 C++ 比较转换夹具的行为回归 |
| `mem2reg/` | 替换链、分支隔离、循环 φ、布尔提升、地址逃逸及活跃性剪枝 |
| `unconditional-jump/` | 嵌套循环与 `break` 产生的无条件跳转 |
| `control-flow/` | 不含 `phi` 的条件分支、循环、`break` 和 `continue` |
| `phi-scalar/` | 标量 `phi`：整数、布尔和地址；无条件边、条件短路边、多个前驱及单前驱 |
| `gep/` | 动态索引嵌套数组和 Vec；按字节、字和整行寻址；字节写入不改变邻居 |
| `insertvalue/` | 构造数组和结构体：嵌套值、引用、填充对齐及零大小字段 |
| `extractvalue/` | 派生相等比较：提取标量、引用、嵌套和零大小数组，以及偏移 2047、2048 的子数组 |
| `aggregate-calls/` | 大数组按值传参、实参求值时修改原值、嵌套调用返回独立副本、零大小参数和返回值 |
| `phi-aggregate/` | `if` 和带值 `break` 合并结构体、大数组及零大小数组 |
| `large-frame/` | 不同数量的栈参数、空与非空聚合参数、边界字节及调用后仍存活的局部值 |

只跑某一类用例时，可指定例如 `FILTER=custom:codegen:large-frame`。
端到端用例检查 Rx 的可观察行为；具体指令、栈槽位置、同一合流块内多个 `phi`
的并行复制等手写 IR 或汇编断言已随 C++ 单测移除。

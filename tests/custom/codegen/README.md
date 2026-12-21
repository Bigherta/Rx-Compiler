# 自定义汇编后端测试

本目录有 **53 个用例**，采用 `tests/official/codegen` 的清单格式：`manifest.json` 为每份 `.rx`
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
| `immediates.rx` | 加减立即数在 -2049、-2048、-2047、2047、2048、2049 附近的选择 |
| `bitwise.rx` | AND、OR、XOR、按位取反及立即数边界 |
| `division.rx` | 有符号、无符号除法和余数；负数、高位及最小有符号数 |
| `shifts.rx` | 左移、算术右移、逻辑右移；移位量 0、1、31 和 33 |
| `memory.rx` | 局部变量、指针值、引用返回及通过引用间接读写 |
| `bool-memory.rx` | 布尔值的直接和间接字节读写；相邻整数哨兵 |
| `sdiv-power-of-two/` | 负数除以 2 的幂时向零取整、余数符号、掩码的立即数边界 |
| `integer-comparison/` | 整数六种比较的 `0/1` 结果；有符号与无符号顺序、相等边界、最高位和比较立即数 |
| `icmp-cond/` | 比较结果跨块使用、与布尔常量比较时的条件反转、分支与合流共享结果 |
| `branch-fusion/` | 同一组高位输入的有符号与无符号分支、跨块比较、独立及共享谓词 |
| `cfg-cleanup/` | 短路副作用、不可达循环、结果相同但副作用不同的分支 |
| [`mem2reg/`](mem2reg/README.md) | 循环 φ 的并行拷贝、布尔和指针提升、地址逃逸及活跃性剪枝 |
| `tail-recursion/` | 深层尾递归、参数交换与重置、无参递归、嵌套调用、递归返回后的写入和跨栈帧引用 |
| `source-main-calls/` | 用户定义的 `__rx_source_main` 与源码入口互相调用，返回后继续使用参数 |
| `live-intervals/` | 丢弃返回值的调用仍须读取输入、未使用的尾递归参数、零长度数组合流 |
| `register-allocator/` | 24～26 个活跃值的分配与溢出、分支空洞中的寄存器复用、循环回边的寄存器与栈槽轮换、跨调用保值、互递归的破坏集合传播和取址局部变量 |
| `control-flow/` | 常量条件、无 `else` 的分支及提前返回 |
| `phi-scalar/` | 多路 `if` 和 `break` 合流、单前驱、短路右侧 `return`、`break` 或 `continue` |
| `gep/` | 动态索引嵌套数组和 Vec；按字节、字和整行寻址；字节写入不改变邻居 |
| `insertvalue/` | 构造数组和结构体：嵌套值、引用、填充对齐及零大小字段 |
| `extractvalue/` | 派生相等比较：提取标量、引用、嵌套和零大小数组，以及偏移 2047、2048 的子数组 |
| `aggregate-calls/` | 大数组按值传参、实参求值时修改原值、嵌套调用返回独立副本、零大小参数和返回值 |
| `phi-aggregate/` | `if` 和带值 `break` 合并结构体、大数组及零大小数组 |
| `large-frame/` | 不同数量的栈参数、空与非空聚合参数、边界字节及调用后仍存活的局部值 |

单独运行寄存器分配回归，或同时运行三组后端用例的 IR 和汇编测试：

```sh
make test FILTER=custom:codegen:register-allocator STAGE=codegen
make test FILTER=custom:codegen:tail-recursion,custom:codegen:live-intervals,custom:codegen:register-allocator
```

这些用例通过 Rx 程序的输出验证行为，不直接断言 CFG 结构、活跃区间端点、
具体寄存器与溢出对象，也不逐条检查汇编打印格式。

# oj-shaker-X

`oj-shaker-X`（命令名 `ojx`）把完整的 C++23 OJ 程序及其源码可见依赖
切成单个可提交文件。产物只允许标准 C++/C 头，不再依赖项目
include 路径、第三方头、对象文件或外部二进制库。

它不是整文件 include 装载器。当前主路径是：**真实预处理选分支，
词法级声明分段，符号/宏闭包选依赖，隔离编译做门禁**。

## 当前能力

- 读取 `compile_commands.json` 的 `arguments` 或 POSIX `command` 字段；
- 遵守工作目录、`-D/-U`、`-I/-iquote/-isystem` 和强制 include；
- 由真实编译器处理宏 include、条件 include、include guard、循环和
  故意重复的 X-macro 文件；
- 忽略注释、普通/原始字符串中的伪符号，按平衡括号切分 C++ 声明；
- 从 `main`、可观测全局初始化和保守根出发，递归保留可达声明；
- 递归切分 namespace 内部，仅为保留声明重建最小 namespace 包装；
- 保守保留同名重载集，不靠字符串猜测重载解析；
- 对函数/对象宏建立递归闭包，删除未使用 include guard 和配置宏；
- 从保留代码的 STL 符号反推直接标准头，再用严格编译验证；
- 拒绝 `bits/stdc++.h`、系统 API 头、编译器私有头、builtin、扩展类型和 pragma；
- 删除外部 include/link 参数后，以 `-pedantic-errors` 隔离编译并链接；
- 输出 include 边、声明/宏保留理由、来源区间、配置指纹、文件哈希和许可证；
- `explain --why` 同时支持声明可达路径和 include 路径；
- 验证失败时不覆盖上一份有效产物。

当前首个真实库验收是 NitoriSTL v3 的 `nreverse(nrange(4))`：在当前
库版本中从 170 个声明段保留 8 个，标准头从 52 个缩到 5 个，
生成文件约 3.2 KiB，并通过 `-std=c++23 -pedantic-errors` 编译与运行。

## 构建

```bash
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

或：

```bash
cmake -S . -B build/dev -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/dev
ctest --test-dir build/dev --output-on-failure
```

## 生成提交文件

```bash
build/dev/ojx shake \
  --entry src/main.cpp \
  --compdb build/compile_commands.json \
  --output submission.cpp \
  --vendor-root third_party
```

`--vendor-root` 可重复。第三方目录被构建系统通过 `-isystem` 加入时，
必须显式授权；否则非标准 system header 会被拒绝。

没有编译数据库时，`ojx` 退回 `c++ -std=c++23`，仅适合无额外宏和
include 路径的入口：

```bash
build/dev/ojx shake --entry main.cpp --output submission.cpp
```

成功后同时得到产物和证据包：

```text
submission.cpp
submission.cpp.map.json
```

`.map.json` 不需提交到 OJ。

## 解释依赖

```bash
build/dev/ojx explain \
  --entry src/main.cpp \
  --compdb build/compile_commands.json \
  --vendor-root third_party \
  --why nrange
```

```text
declaration dependency: nrange
  [root] src/main.cpp:3-8 defines main [entry point main]
    -> nrange => third_party/view.hpp:62-64 defines nrange [referenced symbol nrange]
```

## 单独审计

```bash
build/dev/ojx audit submission.cpp
```

`audit` 只做静态标准性检查；`shake` 还会执行隔离编译和链接门禁。

## 明确边界

- C++ Modules 和 PCH；
- 只有 `.a/.so/.dll`、没有源码的依赖；
- 需要独立实现 `.cpp` 的多翻译单元库；
- 自动把 POSIX、CUDA、OpenMP 等 API 改写成 STL；
- 任意宏配置都有效的“全分支万能包”；
- 需要完整 C++ AST 才能区分的精确重载选择；
- 对所有输入的形式化语义等价证明。当前保证是具体配置下的词法闭包
  + 编译/链接门禁，关键 fixture 另做差分运行。

详见 [semantic contract](docs/contract.md)、[architecture](docs/architecture.md) 和
[testing](docs/testing.md)。

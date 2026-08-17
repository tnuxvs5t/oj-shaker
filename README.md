# oj-shaker-X

`oj-shaker-X`（命令名 `ojx`）把完整的 C++23 OJ 程序及其源码可见依赖
切成单个可提交文件。产物只允许标准 C++/C 头，不再依赖项目
include 路径、第三方头、对象文件或外部二进制库。语言层默认执行 ISO
严格审计；竞赛环境可显式选择具体编译器配置，保留 `__int128`、builtin
等已由该配置验证的扩展。

它不是整文件 include 装载器。当前主路径是：**真实预处理选分支，
词法级声明分段，Clang 解析声明引用，隔离编译做最终门禁**。没有
libclang 或 Clang 无法解析具体输入时，会自动退回保守 token 依赖图。

## 当前能力

- 读取 `compile_commands.json` 的 `arguments` 或 POSIX `command` 字段；
- 遵守工作目录、`-D/-U`、`-I/-iquote/-isystem` 和强制 include；
- 由真实编译器处理宏 include、条件 include、include guard、循环和
  故意重复的 X-macro 文件；
- 忽略注释、普通/原始字符串中的伪符号，按平衡括号切分 C++ 声明；
- 从 `main`、可观测全局初始化和保守根出发，递归保留可达声明；
- 借助 libclang 的 name lookup 区分局部遮蔽、限定名和已选重载；
- 递归切分 namespace 内部，仅为保留声明重建最小 namespace 包装；
- libclang 缺失或语义解析失败时，保守保留同名声明集；
- 对函数/对象宏建立递归闭包，删除未使用 include guard 和配置宏；
- 从保留代码和来源文件反推直接标准头；候选验证失败时保留具体配置下
  的全部活动公共标准 include，再重新验证；
- 始终拒绝 `bits/stdc++.h`、系统 API 头、编译器私有头和非确定宏；
- ISO 模式拒绝 builtin、扩展类型和 pragma，并以 `-pedantic-errors` 验证；
- profile 模式记录编译器扩展证据，使用编译数据库中的真实编译器配置验证；
- 输出 include 边、声明/宏保留理由、来源区间、配置指纹、文件哈希和许可证；
- `explain --why` 同时支持声明可达路径和 include 路径；
- 验证失败时不覆盖上一份有效产物。

当前真实库验收是 NitoriSTL v3 的 `nreverse(nrange(4))`：只保留个位数
可达声明和一个小型直接标准头集合，产物受 6 KiB 回归预算保护，并通过
`-std=c++23 -pedantic-errors` 编译与运行。

## 构建

推荐安装 libclang 开发包以启用精确声明依赖。例如 Ubuntu：

```bash
sudo apt install libclang-dev
```

CMake 会搜索常见 LLVM 前缀，也接受 `LLVM_ROOT` 或 `CLANG_ROOT`。无法
找到时构建仍然成功，但使用保守 token 图。可用
`-DOJX_ENABLE_LIBCLANG=OFF` 显式测试该降级路径。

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

默认 `--portability iso`。当提交目标就是编译数据库所描述的竞赛编译器时，
可保留该编译器支持的语言扩展：

```bash
build/dev/ojx shake \
  --entry src/main.cpp \
  --compdb build/compile_commands.json \
  --output submission.cpp \
  --portability profile
```

profile 模式不会放宽 include 边界，也不会允许 `__DATE__`、`__TIME__`、
`__COUNTER__` 等会破坏生成物可复现性的宏。它只把语言扩展的最终判断交给
具体编译器配置，并把发现的扩展 token 写入 `.map.json`。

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
    -> nrange => third_party/view.hpp:62-64 defines nrange [semantic reference nrange]
```

## 单独审计

```bash
build/dev/ojx audit submission.cpp
```

`audit` 只做 ISO 静态标准性检查；`shake` 还会执行隔离编译和链接门禁。

## 明确边界

- C++ Modules 和 PCH；
- 只有 `.a/.so/.dll`、没有源码的依赖；
- 需要独立实现 `.cpp` 的多翻译单元库；
- 自动把 POSIX、CUDA、OpenMP 等 API 改写成 STL；
- 任意宏配置都有效的“全分支万能包”；
- 对所有输入的形式化语义等价证明。当前保证是具体配置下的词法闭包
  或 Clang 语义闭包 + 编译/链接门禁，关键 fixture 另做差分运行；
- Clang 不能解析的编译器专属语法仍会降级到 token 图；若最终产物也
  无法通过标准性审计或隔离验证，则失败关闭。

详见 [semantic contract](docs/contract.md)、[architecture](docs/architecture.md) 和
[testing](docs/testing.md)。

## License

MIT。见 [LICENSE](LICENSE)。

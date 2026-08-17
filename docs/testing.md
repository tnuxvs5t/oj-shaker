# Test strategy

The suite protects semantics, not only CLI exit codes.

## Positive fixtures

- nested header-only dependencies and public standard headers;
- disabled branches, macro-expanded/conditional includes, guards and cycles;
- deliberately repeated guardless X-macro files;
- raw strings/comments that resemble includes or symbols;
- command-line macros, forced includes, and explicit system vendor roots;
- transitive declaration closure and exact selected overloads with libclang;
- local shadowing and namespace-qualified same-name declarations;
- conservative overload/name fallback in a build with libclang disabled;
- direct and include-only aggregate standard-header dependencies, including
  evidence that the latter took the verified preserve-active fallback;
- dead declarations removed from inside the same namespace;
- dead compiler-extension code removed before portability audit;
- reachable compiler-extension code rejected in ISO mode but retained, recorded and
  verified in compiler-profile mode;
- required X-macro history retained while unused guards/config macros disappear;
- generated artifact compilation, linking, execution, and differential output;
- format-2 evidence, licence discovery, include explanation, and declaration
  explanation;
- NitoriSTL v3 `nrange + nreverse` real-library declaration/header/size budget.

## Negative fixtures

- POSIX/system headers; compiler extension types, pragmas, and builtins in ISO mode;
- binary-only unresolved symbols;
- system-classified vendor dependencies without `--vendor-root`;
- verification failure preserving the previous artifact;
- module and PCH profiles.

## Commands

```bash
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

Sanitizer run:

```bash
cmake -S . -B build/sanitize -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=address,undefined'
cmake --build build/sanitize
ASAN_OPTIONS=detect_leaks=0 \
  ctest --test-dir build/sanitize --output-on-failure
```

Ubuntu 的 libclang 18 在复杂 TU 后保留少量进程级缓存，因此启用该外部
库的消毒轮关闭 LSan，但仍运行 ASan/UBSan。完整泄漏检查放在禁用
libclang 的第二轮：

```bash
cmake -S . -B build/sanitize-no-clang -G Ninja \
  -DOJX_ENABLE_LIBCLANG=OFF \
  -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=address,undefined'
cmake --build build/sanitize-no-clang
ASAN_OPTIONS=detect_leaks=1 \
  ctest --test-dir build/sanitize-no-clang --output-on-failure
```

Token fallback run:

```bash
cmake -S . -B build/no-clang -G Ninja -DOJX_ENABLE_LIBCLANG=OFF
cmake --build build/no-clang
ctest --test-dir build/no-clang --output-on-failure
```

When Qt Creator's `clang-tidy` is found, the advanced artifact receives a second
Clang frontend parse.

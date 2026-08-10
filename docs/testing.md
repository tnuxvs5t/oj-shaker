# Test strategy

The suite protects semantics, not only CLI exit codes.

## Positive fixtures

- nested header-only dependencies and public standard headers;
- disabled branches, macro-expanded/conditional includes, guards and cycles;
- deliberately repeated guardless X-macro files;
- raw strings/comments that resemble includes or symbols;
- command-line macros, forced includes, and explicit system vendor roots;
- transitive declaration closure and conservative overload sets;
- dead declarations removed from inside the same namespace;
- dead compiler-extension code removed before portability audit;
- required X-macro history retained while unused guards/config macros disappear;
- generated artifact compilation, linking, execution, and differential output;
- format-2 evidence, licence discovery, include explanation, and declaration
  explanation;
- NitoriSTL v3 `nrange + nreverse` real-library declaration/header/size budget.

## Negative fixtures

- POSIX/system headers, compiler extension types, pragmas, and builtins;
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
ctest --test-dir build/sanitize --output-on-failure
```

When Qt Creator's `clang-tidy` is found, the advanced artifact receives a second
Clang frontend parse.

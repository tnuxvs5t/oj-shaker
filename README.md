# oj-shaker

`oj-shaker` extracts a conservative symbol dependency closure from a **single C++ header library** and emits one standalone `.cpp` submission.

It is designed for competitive-programming headers such as `Nitori.h`: the library remains one physical file, while generated submissions contain only the custom functions, structs, aliases, concepts, variables, and macros that the program actually reaches.

The implementation is pure Python and has **no runtime dependencies**.

## What it does

```text
main.cpp identifiers
        ↓ exact lookup
character trie: symbol → every provider unit
        ↓
maximum-insurance dependency closure
        ↓
original-order source emission
        ↓
g++ -fsyntax-only
        ↓ bounded missing-name repair
submit.cpp
```

The parser is deliberately lexical rather than AST-based. It recognizes balanced top-level declarations and builds a string-level dependency graph.

### Maximum-insurance rules

1. All declarations exporting the same name are retained. Overload resolution is never guessed.
2. Every indexed identifier referenced by a selected unit adds all of its providers.
3. A complete `#if ... #endif` region is atomic.
4. Namespace bodies are atomic.
5. Selecting a macro definition also retains its matching later `#undef`.
6. Compiler diagnostics may add omitted indexed symbols, followed by another full closure pass.
7. Source order is never changed.

## STL boundary

`oj-shaker` does **not** process the standard library:

- `#include <bits/stdc++.h>` and other angle-bracket includes are retained verbatim.
- STL declarations are not indexed.
- Names such as `vector`, `sort`, `optional`, and `integral` do not participate in the custom dependency graph.
- Only declarations physically defined in the supplied header can become providers.

## Installation

Python 3.10 or newer is required. Compiler verification requires a C++ compiler such as `g++`.

```bash
pipx install .
```

or:

```bash
python -m pip install .
```

Two equivalent commands are installed:

```text
oj-shake
nitori-shake
```

The second name is retained for compatibility with the original TypeScript implementation.

## Usage

```bash
oj-shake \
  --header ~/Nitori.h \
  --main main.cpp \
  --output submit.cpp \
  --report submit.report.json \
  --verbose
```

The default public-symbol prefix is `n`. Repeat `--prefix` to index multiple naming families:

```bash
oj-shake --header Lib.h --main main.cpp \
  --prefix n --prefix k \
  -o submit.cpp
```

Disable prefix filtering when the header does not use a dedicated naming convention:

```bash
oj-shake --header Lib.h --main main.cpp --all-symbols -o submit.cpp
```

Useful options:

```text
--compiler <path>       syntax-check compiler; default: g++
--std <dialect>         C++ dialect; default: c++23
--repair-rounds <n>     compiler-guided repairs; default: 4
--no-check              skip compiler verification
--no-line               omit #line before main.cpp
--report <path>         write the selection report as JSON
-v, --verbose           print seed and closure statistics
```

The include written in `main.cpp` must match the supplied header filename. For example, `#include "Nitori.h"` should be paired with a file named `Nitori.h`.

## Python API

```python
from pathlib import Path
from oj_shaker import BuildOptions, bundle_single_header

header = Path("Nitori.h")
main = Path("main.cpp")

result = bundle_single_header(
    header.read_text(encoding="utf-8"),
    main.read_text(encoding="utf-8"),
    str(header.resolve()),
    str(main.resolve()),
    BuildOptions(prefixes=("n",), compiler="g++", std="c++23"),
)

Path("submit.cpp").write_text(result.source, encoding="utf-8")
print(result.report.to_dict())
```

## Recognized source structure

The top-level splitter handles:

- logical multiline preprocessor directives;
- nested conditional-preprocessor regions;
- macros and matching `#undef`;
- templates attached to declarations;
- functions and global variables;
- aliases and concepts;
- structs, classes, unions, and enums;
- namespace blocks;
- top-level `requires requires(...) { ... }` expressions;
- lambda initializers through their terminating semicolon.

## Correctness boundary

This is not a C++ semantic analyzer. It does not interpret:

- overload selection;
- ADL and member lookup;
- template instantiation;
- concept satisfaction;
- preprocessor branch truth;
- dead code inside one function or type.

The conservative closure and compiler-repair loop are designed around that limitation. If generated code fails and diagnostics do not expose a missing indexed name, generation stops instead of silently emitting the entire header.

## Verification

The included test suite covers:

- transitive custom-symbol closure;
- STL exclusion;
- macro definition/finalizer lifetime;
- same-name overload insurance groups;
- token-paste dependency repair;
- template default-argument boundaries;
- lambda initializer boundaries;
- `requires`-expression boundaries;
- report-schema compatibility;
- compilation of generated source.

Run it with:

```bash
python -m unittest discover -s tests -v
```

The Python rewrite was additionally checked against a 101,449-byte real `Nitori.h` integration case. It reproduced the original v0.2 result exactly: 34 selected units, 8,761 selected library bytes, zero repair rounds, 1,000 brute-force cases passed, and an identical digest across 10,000 differential random cases.

## Project layout

```text
src/oj_shaker/       package and CLI implementation
tests/               self-contained regression suite
examples/            example consumer source
.github/workflows/   Python 3.10–3.13 CI
```

## License

MIT.

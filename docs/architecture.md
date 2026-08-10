# Architecture

## Pipeline

```text
entry + compile_commands.json
  -> concrete compile profile
  -> compiler preprocessing (-E -fdirectives-only -dI)
  -> line-marker/include event filter
  -> standard / embedded / unsupported classification
  -> token-aware declaration segmentation
  -> declaration + macro reachability closure
  -> recursive namespace reconstruction
  -> direct standard-header inference
  -> standard-only audit
  -> isolated compile and link
  -> transactional publication + evidence map
```

The compiler selects conditional branches and macro-expanded includes.
`-fdirectives-only` keeps ordinary source and macro definitions readable while
resolving preprocessor control flow.

## Preserved invariants

1. Retained declarations are emitted in original preprocessing order.
2. Guarded files are not duplicated; deliberately guardless files can be entered
   and emitted repeatedly.
3. Command-line macro operations participate in the concrete preprocessing
   profile; only macro history still needed by retained source is emitted.
4. Public standard headers remain includes; their implementation internals are
   never copied.
5. `#line` reconstruction preserves `__FILE__` and `__LINE__`. Non-reproducible
   macros such as `__DATE__`, `__TIME__`, and `__COUNTER__` are rejected.
6. Comments and quoted/raw strings never create symbol edges.
7. Named and anonymous namespaces may be reopened around retained children;
   namespace identity is preserved while dead siblings are omitted.
8. No artifact is published before audit and isolated link verification pass.

## Include dependency model

Each include edge records the including source, resolved target, spelling after
macro resolution, and standard/non-standard classification. The preprocessor
does not re-enter an already guarded file; for such directives `ojx` reuses an
observed resolution or replays concrete include search paths so the graph still
contains the edge without duplicating source.

Line-marker system flags establish the initial boundary. The entry and explicit
`--vendor-root` paths override system classification and are embedded. Compiler
implementation headers reached from a public standard header are skipped with
the standard-library implementation.

## Declaration and macro graphs

The lexer records balanced namespace-scope declaration ranges, original and
object-macro-expanded identifier spellings, source locations, definitions, and
references. Roots are `main`, observable namespace-scope initialization, and
declarations that cannot yet be classified safely. Reachability follows
identifier definitions. Same-spelling overloads are retained conservatively.

Class and function bodies remain atomic declarations. Namespace bodies are
recursively segmented and reconstructed as repeated namespace blocks. Macro
directives form a second graph: macro names occurring in retained declarations
are roots, identifiers in replacement lists are transitive edges, and only the
needed definition/undefinition history is emitted.

Direct standard headers are inferred from standard identifiers in retained
segments. The registry is explicit; final isolated compilation fails closed if
a declaration is missing or code relied on an accidental transitive include.

## Verification

The original compile command is sanitized by removing project/third-party
include paths, replayed macro flags, forced includes, object/archive/shared
library inputs, and linker flags. Verification adds `-pedantic-errors`, compiles
the artifact as C++, and links a complete executable. This catches unresolved
non-header implementations and incomplete standard-header inference.

The compiler process is therefore both preprocessing oracle and final gate; the
in-process slicer owns the inspectable dependency graph. A future LibTooling
backend can improve qualified-name and overload resolution without changing the
publication or evidence contracts.

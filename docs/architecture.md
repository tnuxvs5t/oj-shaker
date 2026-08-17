# Architecture

## Pipeline

```text
entry + compile_commands.json
  -> concrete compile profile
  -> compiler preprocessing (-E -fdirectives-only -dI)
  -> line-marker/include event filter
  -> standard / embedded / unsupported classification
  -> token-aware declaration segmentation
  -> libclang declaration-reference graph (token fallback)
  -> declaration + macro reachability closure
  -> recursive namespace reconstruction
  -> direct standard-header candidate
  -> standard dependency audit + selected language portability policy
  -> isolated compile and link
       -> preserve active public standard includes on header failure
       -> conservative token graph on semantic-candidate failure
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
6. Clang references are mapped back by physical byte offset; comments and
   quoted/raw strings never create token fallback edges.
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
references. libclang parses the same concrete filtered translation unit and
resolves cursor references to declaration definitions. `ojx` does not implement
C++ name lookup: it only maps Clang's reference and target locations back to
those declaration ranges. This distinguishes local shadowing, qualified names,
members and selected overloads.

Roots are `main`, observable namespace-scope initialization, and declarations
that cannot yet be classified safely. If libclang is absent or reports a parse
error, reachability follows the conservative token graph and same-spelling
declarations are retained as a set. The source map records both the requested
policy and the backend actually used.

Class and function bodies remain atomic declarations. Namespace bodies are
recursively segmented and reconstructed as repeated namespace blocks. Macro
directives form a second graph: macro names occurring in retained declarations
are roots, identifiers in replacement lists are transitive edges, and only the
needed definition/undefinition history is emitted.

The first standard-header candidate combines an explicit standard-identifier
registry with active public standard includes originating in retained source
files or retained macro definitions. This candidate is an optimization, not a
correctness oracle. If isolated verification rejects it, `ojx` regenerates the
same declaration slice while preserving every active public standard include in
concrete preprocessing order. This catches dependencies supplied by aggregate
or include-only headers without implementing a standard-library AST analyzer.

## Verification

The original compile command is sanitized by removing project/third-party
include paths, replayed macro flags, forced includes, object/archive/shared
library inputs, and linker flags. ISO verification adds `-pedantic-errors`;
compiler-profile verification deliberately keeps the concrete compiler's own
extension policy. Both compile the artifact as C++ and link a complete executable.
This catches unresolved non-header implementations and incomplete standard-header
inference.

The original compiler remains both preprocessing oracle and final gate. Clang is
a precision provider, never the final truth: a semantic candidate that still
fails after the standard-header fallback is regenerated with the conservative
token graph. Only a candidate that passes audit and isolated compile/link may be
published.

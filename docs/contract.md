# Concrete-profile semantic contract

## 1. Concrete profile

Input is interpreted under one compilation profile: compiler/target, language
standard, macro definitions and undefinitions, forced includes, ordered include
paths, and working directory. The artifact does not promise that inactive
branches become usable after changing macros.

## 2. Success conditions

`shake` succeeds only when:

1. the selected compile command preprocesses without error;
2. every active include is classified as standard, embedded, or unsupported;
3. the retained declaration and macro closure has no unresolved non-standard
   include;
4. the artifact passes the selected ISO or compiler-profile portability audit;
5. it compiles and links without project/vendor include directories, objects,
   archives, shared libraries, or external linker flags.

Unsupported or ambiguous dependencies fail closed.

## 3. Declaration-slicing contract

The slicer is token-aware rather than substring-based: comments and literals do
not create fallback edges, delimiters are balanced, namespace bodies are
recursive, and object-like macro spellings are tracked separately from
expansions. When libclang is available and parses the concrete filtered unit,
declaration reachability uses Clang-resolved cursor references rather than equal
identifier spellings.

Unclassified declarations remain roots, class/function bodies are atomic, and
namespace-scope initialization is observable. If semantic analysis is
unavailable, the graph is conservative and same-name declarations are kept as a
set. Thus success means a verified closed submission for this profile, not the
mathematically shortest possible token sequence.

Every declaration and macro keep/drop decision, source range, references, and
reason is written to source-map format 2.

## 4. Supported inputs

Supported:

- one complete C++ translation-unit entry;
- `compile_commands.json` `arguments` or POSIX-compatible `command` records;
- source-visible project and header-only third-party dependencies;
- compiler-resolved macro/conditional includes, guards, `#pragma once`, cycles,
  guardless X-macro files, and already-generated headers.

Not supported:

- modules, PCH, binary-only dependencies, or automatic OS-API conversion;
- flattening independent implementation translation units;
- arbitrary-profile bundles;
- slicing inside a class/function body.

## 5. Dependency and language portability

The artifact may include public standard C++ headers and standard C
compatibility headers. It may not include `bits/stdc++.h`, compiler-private or
operating-system headers, or third-party headers. Embedded third-party source is
allowed only when its retained code passes the same selected portability audit.

`--portability iso` rejects compiler-extension tokens and directives and adds
`-pedantic-errors` to isolated verification. `--portability profile` keeps the
same standard-header and self-contained-dependency boundary, but permits language
extensions accepted by the concrete compile command after external include/link
inputs are removed. Encountered extension tokens are evidence, not silently erased.

Non-reproducible built-in macros such as `__DATE__`, `__TIME__`, and `__COUNTER__`
are rejected in both modes. Profile mode is therefore compiler-bound, not an escape
hatch from dependency closure or transactional verification.

Standard-header inference is only a size optimization. Verification failure
causes regeneration with all active public standard includes preserved; the
tool does not claim that its identifier registry is a complete include model.

## 6. Failure and publication

Diagnostics identify the rejected construct and source when known. Audit or
isolated verification failure never publishes over a previous valid artifact.
The tool never labels an uncompiled artifact ready to submit.

## 7. Evidence and licences

The sidecar map records scanned/retained files, hashes, output spans, declaration
and macro decisions, the actual dependency backend, standard-header policy,
standard headers, include edges, compile-profile hash, selected portability policy,
encountered compiler extensions, and detected licence files. The user remains
responsible for redistribution terms.

from __future__ import annotations

import re
from collections.abc import Iterable

from .lexer import identifiers_in_text
from .model import Unit
from .trie import SymbolTrie

_CPP_KEYWORDS = {
    "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break",
    "case", "catch", "char", "char8_t", "char16_t", "char32_t", "class", "compl", "concept",
    "const", "consteval", "constexpr", "constinit", "const_cast", "continue", "co_await", "co_return",
    "co_yield", "decltype", "default", "delete", "do", "double", "dynamic_cast", "else", "enum",
    "explicit", "export", "extern", "false", "float", "for", "friend", "goto", "if", "inline",
    "int", "long", "mutable", "namespace", "new", "noexcept", "not", "not_eq", "nullptr", "operator",
    "or", "or_eq", "private", "protected", "public", "register", "reinterpret_cast", "requires", "return",
    "short", "signed", "sizeof", "static", "static_assert", "static_cast", "struct", "switch", "template",
    "this", "thread_local", "throw", "true", "try", "typedef", "typeid", "typename", "union", "unsigned",
    "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
}

_DEFINE_RE = re.compile(r"^\s*#\s*define\s+([A-Za-z_]\w*)", re.MULTILINE)
_UNDEF_RE = re.compile(r"^\s*#\s*undef\s+([A-Za-z_]\w*)", re.MULTILINE)
_NAMESPACE_RE = re.compile(r"\bnamespace\s+([A-Za-z_]\w*)")
_DEFINE_BODY_RE = re.compile(r"^\s*#\s*define\s+([A-Za-z_]\w*)(?:\s*\([^)]*\))?(.*)$")
_DIRECTIVE_LINE_RE = re.compile(r"^\s*#")


def _wanted(name: str, prefixes: tuple[str, ...]) -> bool:
    return not prefixes or any(name.startswith(prefix) for prefix in prefixes)


def _top_level_token_depths(unit: Unit) -> list[tuple[int, int, int]]:
    result: list[tuple[int, int, int]] = []
    brace = paren = bracket = 0
    for token in unit.tokens:
        result.append((brace, paren, bracket))
        text = token.text
        if text == "{":
            brace += 1
        elif text == "}":
            brace = max(0, brace - 1)
        elif text == "(":
            paren += 1
        elif text == ")":
            paren = max(0, paren - 1)
        elif text == "[":
            bracket += 1
        elif text == "]":
            bracket = max(0, bracket - 1)
    return result


def _extract_declaration_exports(unit: Unit, prefixes: tuple[str, ...]) -> set[str]:
    result: set[str] = set()
    tokens = unit.tokens
    depths = _top_level_token_depths(unit)

    def add(name: str | None) -> None:
        if name and name not in _CPP_KEYWORDS and _wanted(name, prefixes):
            result.add(name)

    for i, token in enumerate(tokens):
        brace, paren, bracket = depths[i]
        if brace or paren or bracket or token.kind != "identifier":
            continue
        text = token.text
        if text == "namespace":
            add(tokens[i + 1].text if i + 1 < len(tokens) and tokens[i + 1].kind == "identifier" else None)
        elif text in {"struct", "class", "union"}:
            add(tokens[i + 1].text if i + 1 < len(tokens) and tokens[i + 1].kind == "identifier" else None)
        elif text == "enum":
            j = i + 1
            if j < len(tokens) and tokens[j].text in {"class", "struct"}:
                j += 1
            add(tokens[j].text if j < len(tokens) and tokens[j].kind == "identifier" else None)
        elif text == "concept":
            add(tokens[i + 1].text if i + 1 < len(tokens) and tokens[i + 1].kind == "identifier" else None)
        elif text == "using" and i + 1 < len(tokens) and tokens[i + 1].text != "namespace":
            add(tokens[i + 1].text if tokens[i + 1].kind == "identifier" else None)

    # Function and variable declarators. Names immediately followed by a
    # top-level declarator punctuation are providers; type references are not.
    for i, token in enumerate(tokens):
        brace, paren, bracket = depths[i]
        if brace or paren or bracket or token.kind != "identifier":
            continue
        if token.text in _CPP_KEYWORDS or not _wanted(token.text, prefixes):
            continue
        next_text = tokens[i + 1].text if i + 1 < len(tokens) else None
        if next_text in {"(", "=", ";", ",", "{"}:
            add(token.text)

    return result


def index_units(units: list[Unit], prefixes: tuple[str, ...]) -> SymbolTrie:
    trie = SymbolTrie()
    for unit in units:
        if unit.kind in {"macro", "conditional"}:
            for match in _DEFINE_RE.finditer(unit.text):
                name = match.group(1)
                unit.defined_macros.add(name)
                if _wanted(name, prefixes):
                    unit.exports.add(name)
        elif unit.kind == "undef":
            match = _UNDEF_RE.search(unit.text)
            if match:
                unit.undefined_macros.add(match.group(1))
        else:
            unit.exports.update(_extract_declaration_exports(unit, prefixes))

        for symbol in unit.exports:
            trie.insert(symbol, unit.id)

    # Namespace containers are useful even if their name does not match a public prefix.
    for unit in units:
        if unit.kind != "namespace":
            continue
        match = _NAMESPACE_RE.search(unit.text)
        if match:
            name = match.group(1)
            unit.exports.add(name)
            trie.insert(name, unit.id)
    return trie


def _directive_references(unit: Unit) -> list[str]:
    if unit.kind in {"include", "pragma", "undef"}:
        return []
    body: list[str] = []
    for line in unit.text.splitlines():
        define = _DEFINE_BODY_RE.match(line)
        if define:
            body.append(define.group(2) or "")
        elif not _DIRECTIVE_LINE_RE.match(line):
            body.append(line)
    return identifiers_in_text("\n".join(body))


def connect_dependencies(units: list[Unit], trie: SymbolTrie) -> dict[int, set[int]]:
    macro_finalizers: dict[int, set[int]] = {}
    open_macro_defs: dict[str, list[int]] = {}

    for unit in units:
        for macro in unit.defined_macros:
            open_macro_defs.setdefault(macro, []).append(unit.id)
        for macro in unit.undefined_macros:
            for define_id in open_macro_defs.get(macro, []):
                macro_finalizers.setdefault(define_id, set()).add(unit.id)
            open_macro_defs.pop(macro, None)

    for unit in units:
        identifiers = (
            _directive_references(unit)
            if unit.kind in {"macro", "conditional"}
            else [token.text for token in unit.tokens if token.kind == "identifier"]
        )
        for name in identifiers:
            unit.references.add(name)
            if name in unit.exports:
                continue
            for provider in trie.lookup(name):
                if provider != unit.id:
                    unit.dependencies.add(provider)

    return macro_finalizers


def seed_from_source(source: str, trie: SymbolTrie) -> tuple[set[str], set[int]]:
    symbols: set[str] = set()
    units: set[int] = set()
    for name in identifiers_in_text(source):
        providers = trie.lookup(name)
        if not providers:
            continue
        symbols.add(name)
        units.update(providers)
    return symbols, units


def close_selection(
    units: list[Unit],
    initial: Iterable[int],
    macro_finalizers: dict[int, set[int]],
) -> set[int]:
    selected: set[int] = set()
    queue: list[int] = []

    def add(unit_id: int) -> None:
        if unit_id not in selected:
            selected.add(unit_id)
            queue.append(unit_id)

    for unit in units:
        if unit.always_keep:
            add(unit.id)
    for unit_id in initial:
        add(unit_id)

    while queue:
        unit_id = queue.pop()
        if not 0 <= unit_id < len(units):
            continue
        unit = units[unit_id]
        for dependency in unit.dependencies:
            add(dependency)
        for finalizer in macro_finalizers.get(unit_id, ()):
            add(finalizer)

    return selected


def selected_export_symbols(units: list[Unit], selected: set[int]) -> list[str]:
    return sorted(
        {
            symbol
            for unit_id in selected
            if 0 <= unit_id < len(units)
            for symbol in units[unit_id].exports
        }
    )

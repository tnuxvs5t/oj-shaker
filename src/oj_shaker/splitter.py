from __future__ import annotations

import re

from .lexer import lex_cpp
from .model import Token, Unit, UnitKind

_DIRECTIVE_RE = re.compile(r"^\s*#\s*([A-Za-z_]\w*)")
_PRAGMA_ONCE_RE = re.compile(r"^\s*#\s*pragma\s+once\b")


def _directive_name(text: str) -> str:
    match = _DIRECTIVE_RE.search(text)
    return match.group(1) if match else ""


def _classify_directive(text: str) -> UnitKind:
    return {
        "include": "include",
        "pragma": "pragma",
        "define": "macro",
        "undef": "undef",
    }.get(_directive_name(text), "unknown")  # type: ignore[return-value]


def _next_non_directive(tokens: list[Token], index: int) -> int:
    while index < len(tokens) and tokens[index].kind == "directive":
        index += 1
    return index


def _looks_like_namespace(tokens: list[Token], start: int) -> bool:
    for token in tokens[start : min(len(tokens), start + 12)]:
        if token.text == "namespace":
            return True
        if token.text in {";", "="}:
            return False
    return False


def _find_item_end(tokens: list[Token], start: int) -> int:
    brace = paren = bracket = 0
    saw_top_level_paren = False
    saw_top_level_lambda_capture = False
    last_closed_top_level_paren_introducer = ""
    paren_introducers: list[str] = []
    root_brace_opened = False
    namespace_like = _looks_like_namespace(tokens, start)

    for i in range(start, len(tokens)):
        token = tokens[i]
        if token.kind == "directive" and brace == paren == bracket == 0 and i > start:
            return i

        text = token.text
        if text == "(":
            if brace == paren == bracket == 0:
                saw_top_level_paren = True
                paren_introducers.append(tokens[i - 1].text if i else "")
            else:
                paren_introducers.append("")
            paren += 1
        elif text == ")":
            introducer = paren_introducers.pop() if paren_introducers else ""
            paren = max(0, paren - 1)
            if brace == paren == bracket == 0:
                last_closed_top_level_paren_introducer = introducer
        elif text == "[":
            if brace == paren == bracket == 0:
                saw_top_level_lambda_capture = True
            bracket += 1
        elif text == "]":
            bracket = max(0, bracket - 1)
        elif text == "{":
            if brace == paren == bracket == 0:
                previous = tokens[i - 1].text if i else ""
                requires_expression = previous == "requires" or (
                    previous == ")" and last_closed_top_level_paren_introducer == "requires"
                )
                if not requires_expression:
                    root_brace_opened = True
            brace += 1
        elif text == "}":
            brace = max(0, brace - 1)
            if root_brace_opened and brace == paren == bracket == 0:
                j = _next_non_directive(tokens, i + 1)
                if namespace_like:
                    return i + 1
                if j < len(tokens) and tokens[j].text == ";":
                    return j + 1
                # Function definitions terminate at the closing brace. Lambda
                # initializers continue through the declaration semicolon.
                if saw_top_level_paren and not saw_top_level_lambda_capture:
                    return i + 1
        elif text == ";" and brace == paren == bracket == 0:
            return i + 1

    return len(tokens)


def _make_unit(
    source: str,
    all_tokens: list[Token],
    token_start: int,
    token_end: int,
    kind: UnitKind,
    unit_id: int,
) -> Unit:
    tokens = all_tokens[token_start:token_end]
    start = tokens[0].start if tokens else 0
    end = tokens[-1].end if tokens else start
    text = source[start:end].strip()
    return Unit(
        id=unit_id,
        kind=kind,
        start=start,
        end=end,
        text=text,
        tokens=tokens,
        always_keep=(
            kind in {"include", "using-namespace"}
            or kind == "pragma" and not _PRAGMA_ONCE_RE.search(source[start:end])
        ),
    )


def split_top_level_units(source: str) -> list[Unit]:
    tokens = lex_cpp(source)
    units: list[Unit] = []
    i = 0

    while i < len(tokens):
        token = tokens[i]
        if token.kind == "directive":
            name = _directive_name(token.text)
            if name in {"if", "ifdef", "ifndef"}:
                depth = 1
                j = i + 1
                while j < len(tokens):
                    candidate = tokens[j]
                    if candidate.kind == "directive":
                        nested_name = _directive_name(candidate.text)
                        if nested_name in {"if", "ifdef", "ifndef"}:
                            depth += 1
                        elif nested_name == "endif":
                            depth -= 1
                            if depth == 0:
                                j += 1
                                break
                    j += 1
                units.append(_make_unit(source, tokens, i, j, "conditional", len(units)))
                i = j
                continue

            units.append(
                _make_unit(source, tokens, i, i + 1, _classify_directive(token.text), len(units))
            )
            i += 1
            continue

        end = _find_item_end(tokens, i)
        local = tokens[i:end]
        kind: UnitKind = "declaration"
        if any(token.text == "namespace" for token in local):
            kind = "namespace"
        if len(local) >= 3 and local[0].text == "using" and local[1].text == "namespace":
            kind = "using-namespace"
        units.append(_make_unit(source, tokens, i, end, kind, len(units)))
        i = max(end, i + 1)

    return [unit for unit in units if unit.text]

from __future__ import annotations

from .model import Token

_MULTI_PUNCT = (
    "<=>",
    ">>=",
    "<<=",
    "->*",
    "...",
    "::",
    "->",
    "++",
    "--",
    "&&",
    "||",
    "==",
    "!=",
    "<=",
    ">=",
    "+=",
    "-=",
    "*=",
    "/=",
    "%=",
    "&=",
    "|=",
    "^=",
    "<<",
    ">>",
    "##",
    ".*",
)


def _is_ident_start(c: str) -> bool:
    return c == "_" or c.isascii() and c.isalpha()


def _is_ident_continue(c: str) -> bool:
    return c == "_" or c.isascii() and c.isalnum()


def _read_quoted(source: str, start: int, quote: str) -> int:
    i = start + 1
    while i < len(source):
        c = source[i]
        if c == "\\":
            i += 2
            continue
        i += 1
        if c == quote:
            break
    return min(i, len(source))


def _read_raw_string(source: str, start: int) -> int | None:
    # C++ raw strings: R"delimiter(content)delimiter"
    if not source.startswith('R"', start):
        return None
    open_paren = source.find("(", start + 2)
    if open_paren < 0 or open_paren - (start + 2) > 16:
        return None
    delimiter = source[start + 2 : open_paren]
    if any(c.isspace() or c in "\\)" for c in delimiter):
        return None
    close = f'){delimiter}"'
    end = source.find(close, open_paren + 1)
    return len(source) if end < 0 else end + len(close)


def _is_directive_start(source: str, index: int) -> bool:
    i = index - 1
    while i >= 0 and source[i] != "\n":
        if source[i] not in " \t\r":
            return False
        i -= 1
    return True


def _read_logical_directive(source: str, start: int) -> int:
    i = start
    while i < len(source):
        nl = source.find("\n", i)
        if nl < 0:
            return len(source)
        j = nl - 1
        while j >= start and source[j] == "\r":
            j -= 1
        if j >= start and source[j] == "\\":
            i = nl + 1
            continue
        return nl + 1
    return len(source)


def lex_cpp(source: str) -> list[Token]:
    tokens: list[Token] = []
    i = 0
    line = 1

    def push(kind: str, start: int, end: int) -> None:
        nonlocal line
        text = source[start:end]
        tokens.append(Token(kind=kind, text=text, start=start, end=end, line=line))  # type: ignore[arg-type]
        line += text.count("\n")

    while i < len(source):
        c = source[i]
        if c == "\n":
            line += 1
            i += 1
            continue
        if c.isspace():
            i += 1
            continue
        if c == "#" and _is_directive_start(source, i):
            end = _read_logical_directive(source, i)
            push("directive", i, end)
            i = end
            continue
        if source.startswith("//", i):
            end = source.find("\n", i + 2)
            i = len(source) if end < 0 else end
            continue
        if source.startswith("/*", i):
            close = source.find("*/", i + 2)
            end = len(source) if close < 0 else close + 2
            line += source[i:end].count("\n")
            i = end
            continue
        raw_end = _read_raw_string(source, i)
        if raw_end is not None:
            push("literal", i, raw_end)
            i = raw_end
            continue
        if c in {'"', "'"}:
            end = _read_quoted(source, i, c)
            push("literal", i, end)
            i = end
            continue
        if _is_ident_start(c):
            end = i + 1
            while end < len(source) and _is_ident_continue(source[end]):
                end += 1
            push("identifier", i, end)
            i = end
            continue
        if c.isascii() and c.isdigit():
            end = i + 1
            while end < len(source):
                d = source[end]
                if not (d.isascii() and d.isalnum() or d in "_.'+-"):
                    break
                if d in "+-" and source[end - 1] not in "eEpP":
                    break
                end += 1
            push("number", i, end)
            i = end
            continue
        punct = next((p for p in _MULTI_PUNCT if source.startswith(p, i)), c)
        push("punct", i, i + len(punct))
        i += len(punct)

    return tokens


def identifiers_in_text(source: str) -> list[str]:
    return [token.text for token in lex_cpp(source) if token.kind == "identifier"]

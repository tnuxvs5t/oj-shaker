from __future__ import annotations

import re
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path


@dataclass(slots=True, frozen=True)
class CompileResult:
    ok: bool
    stderr: str


def syntax_check(source: str, compiler: str, std: str) -> CompileResult:
    with tempfile.TemporaryDirectory(prefix="oj-shaker-") as directory:
        path = Path(directory) / "bundle.cpp"
        path.write_text(source, encoding="utf-8")
        try:
            process = subprocess.run(
                [compiler, f"-std={std}", "-fsyntax-only", "-x", "c++", str(path)],
                text=True,
                encoding="utf-8",
                errors="replace",
                capture_output=True,
                check=False,
            )
        except OSError as error:
            return CompileResult(False, str(error))
        return CompileResult(process.returncode == 0, process.stderr)


_MISSING_PATTERNS = tuple(
    re.compile(pattern)
    for pattern in (
        r"[‘'`](\w+)[’'`] was not declared in this scope",
        r"[‘'`](\w+)[’'`] has not been declared",
        r"[‘'`](\w+)[’'`] does not name a type",
        r"no member named [‘'`](\w+)[’'`]",
        r"use of undeclared identifier [‘'`](\w+)[’'`]",
        r"unknown type name [‘'`](\w+)[’'`]",
    )
)


def missing_identifiers(stderr: str) -> set[str]:
    return {
        match.group(1)
        for pattern in _MISSING_PATTERNS
        for match in pattern.finditer(stderr)
    }

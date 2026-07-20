from __future__ import annotations

from dataclasses import dataclass, field
from typing import Literal

TokenKind = Literal["identifier", "number", "literal", "punct", "directive"]
UnitKind = Literal[
    "include",
    "pragma",
    "conditional",
    "macro",
    "undef",
    "namespace",
    "declaration",
    "using-namespace",
    "unknown",
]


@dataclass(slots=True, frozen=True)
class Token:
    kind: TokenKind
    text: str
    start: int
    end: int
    line: int


@dataclass(slots=True)
class Unit:
    id: int
    kind: UnitKind
    start: int
    end: int
    text: str
    tokens: list[Token]
    exports: set[str] = field(default_factory=set)
    references: set[str] = field(default_factory=set)
    dependencies: set[int] = field(default_factory=set)
    always_keep: bool = False
    defined_macros: set[str] = field(default_factory=set)
    undefined_macros: set[str] = field(default_factory=set)


@dataclass(slots=True, frozen=True)
class BuildOptions:
    prefixes: tuple[str, ...] = ("n",)
    compiler: str = "g++"
    std: str = "c++23"
    check: bool = True
    repair_rounds: int = 4
    line_directives: bool = True
    verbose: bool = False

    def __post_init__(self) -> None:
        if self.repair_rounds < 0:
            raise ValueError("repair_rounds must be non-negative")


@dataclass(slots=True)
class SelectionReport:
    seed_symbols: list[str]
    selected_symbols: list[str]
    selected_unit_ids: list[int]
    selected_bytes: int
    total_bytes: int
    compile_checked: bool
    repair_rounds_used: int
    diagnostics: list[str]

    def to_dict(self) -> dict[str, object]:
        """Return the stable camelCase report schema used by the TypeScript version."""
        return {
            "seedSymbols": self.seed_symbols,
            "selectedSymbols": self.selected_symbols,
            "selectedUnitIds": self.selected_unit_ids,
            "selectedBytes": self.selected_bytes,
            "totalBytes": self.total_bytes,
            "compileChecked": self.compile_checked,
            "repairRoundsUsed": self.repair_rounds_used,
            "diagnostics": self.diagnostics,
        }


@dataclass(slots=True)
class BundleResult:
    source: str
    report: SelectionReport

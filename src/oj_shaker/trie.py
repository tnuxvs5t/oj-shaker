from __future__ import annotations

from dataclasses import dataclass, field


@dataclass(slots=True)
class _TrieNode:
    next: dict[str, int] = field(default_factory=dict)
    providers: set[int] = field(default_factory=set)


class SymbolTrie:
    """Exact identifier index retaining all providers of duplicate names."""

    __slots__ = ("_nodes",)

    def __init__(self) -> None:
        self._nodes: list[_TrieNode] = [_TrieNode()]

    def insert(self, symbol: str, unit_id: int) -> None:
        node = 0
        for char in symbol:
            next_node = self._nodes[node].next.get(char)
            if next_node is None:
                next_node = len(self._nodes)
                self._nodes.append(_TrieNode())
                self._nodes[node].next[char] = next_node
            node = next_node
        self._nodes[node].providers.add(unit_id)

    def lookup(self, symbol: str) -> tuple[int, ...]:
        node = 0
        for char in symbol:
            next_node = self._nodes[node].next.get(char)
            if next_node is None:
                return ()
            node = next_node
        return tuple(sorted(self._nodes[node].providers))

    def __contains__(self, symbol: str) -> bool:
        return bool(self.lookup(symbol))

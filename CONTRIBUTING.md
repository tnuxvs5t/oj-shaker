# Contributing

1. Keep the runtime dependency-free unless a dependency is indispensable.
2. Add a regression test for every splitter or dependency-closure change.
3. Preserve conservative behavior: false positives are acceptable; false negatives are not.
4. Preserve source order and the stable camelCase JSON report schema.
5. Run `python -m unittest discover -s tests -v` before submitting changes.

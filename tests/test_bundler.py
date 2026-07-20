from __future__ import annotations

import json
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from oj_shaker import BuildOptions, bundle_single_header
from oj_shaker.splitter import split_top_level_units

FIXTURES = Path(__file__).parent / "fixtures"
HAS_GXX = shutil.which("g++") is not None


def fixture(name: str) -> str:
    return (FIXTURES / name).read_text(encoding="utf-8")


def options(*, check: bool = True) -> BuildOptions:
    return BuildOptions(
        prefixes=("n",),
        compiler="g++",
        std="c++23",
        check=check and HAS_GXX,
        repair_rounds=4,
        line_directives=False,
    )


class BundlerTests(unittest.TestCase):
    def test_selects_transitive_custom_symbols_and_ignores_stl(self) -> None:
        result = bundle_single_header(
            fixture("Nitori.h"), fixture("main.cpp"), "Nitori.h", "main.cpp", options()
        )
        self.assertIn("#include <bits/stdc++.h>", result.source)
        self.assertIn("struct nvector_stl", result.source)
        self.assertIn("using nvector=", result.source)
        self.assertIn("nchmin", result.source)
        self.assertIn("#define nassert", result.source)
        self.assertNotIn("nunused_tree", result.source)
        self.assertNotIn('#include "Nitori.h"', result.source)

    def test_retains_macro_finalizer(self) -> None:
        main = '#include "Nitori.h"\nint main(){ nmod x; return x.twice().x; }\n'
        result = bundle_single_header(
            fixture("Nitori.h"), main, "Nitori.h", "main.cpp", options()
        )
        self.assertIn("#define ni_twice", result.source)
        self.assertIn("#undef ni_twice", result.source)
        self.assertNotIn("nunused_tree", result.source)

    def test_keeps_all_same_name_providers(self) -> None:
        main = '#include "Nitori.h"\nint main(){ return nover(1); }\n'
        result = bundle_single_header(
            fixture("Nitori.h"), main, "Nitori.h", "main.cpp", options()
        )
        self.assertIn("int nover(int", result.source)
        self.assertIn("double nover(double", result.source)

    @unittest.skipUnless(HAS_GXX, "g++ is required for compiler-guided repair")
    def test_repairs_token_paste_dependency(self) -> None:
        main = '#include "Nitori.h"\nint main(){ return ncall_helper(); }\n'
        result = bundle_single_header(
            fixture("Nitori.h"), main, "Nitori.h", "main.cpp", options()
        )
        self.assertIn("inline int nhelper", result.source)
        self.assertEqual(result.report.repair_rounds_used, 1)

    def test_splits_function_after_template_default_arguments(self) -> None:
        units = split_top_level_units(
            """
            template<class T, class O = ntag<T>>
            T npow_like(T x, O o = {}) { return o(x); }
            template<class T> struct ncursor_like { T x; };
            """
        )
        self.assertEqual(len(units), 2)
        self.assertIn("npow_like", units[0].text)
        self.assertNotIn("ncursor_like", units[0].text)
        self.assertIn("ncursor_like", units[1].text)

    def test_keeps_lambda_initializer_through_semicolon(self) -> None:
        units = split_top_level_units(
            """
            inline auto nvalue = [](int x) { return x + 1; }();
            inline int nnext() { return nvalue; }
            """
        )
        self.assertEqual(len(units), 2)
        self.assertTrue(units[0].text.endswith("}();"))
        self.assertIn("nnext", units[1].text)

    def test_does_not_split_requires_expression_body(self) -> None:
        units = split_top_level_units(
            """
            template<class A>
            requires requires(A& a) { a.data(); a.len(); }
            void nsort_like(A& a) { (void)a; }
            inline int nafter() { return 0; }
            """
        )
        self.assertEqual(len(units), 2)
        self.assertTrue(units[0].text.startswith("template<"))
        self.assertIn("void nsort_like", units[0].text)
        self.assertNotIn("nafter", units[0].text)

    def test_report_schema_remains_compatible(self) -> None:
        result = bundle_single_header(
            fixture("Nitori.h"), fixture("main.cpp"), "Nitori.h", "main.cpp", options(check=False)
        )
        payload = result.report.to_dict()
        self.assertEqual(
            set(payload),
            {
                "seedSymbols",
                "selectedSymbols",
                "selectedUnitIds",
                "selectedBytes",
                "totalBytes",
                "compileChecked",
                "repairRoundsUsed",
                "diagnostics",
            },
        )
        json.dumps(payload)

    @unittest.skipUnless(HAS_GXX, "g++ is required")
    def test_generated_fixture_compiles(self) -> None:
        result = bundle_single_header(
            fixture("Nitori.h"), fixture("main.cpp"), "Nitori.h", "main.cpp", options()
        )
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "submit.cpp"
            source.write_text(result.source, encoding="utf-8")
            subprocess.run(
                ["g++", "-std=c++23", "-fsyntax-only", str(source)],
                check=True,
                capture_output=True,
                text=True,
            )


if __name__ == "__main__":
    unittest.main()

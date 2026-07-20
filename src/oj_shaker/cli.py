from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from . import __version__
from .bundler import bundle_single_header
from .model import BuildOptions


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="oj-shake",
        description=(
            "Conservatively extract the symbol dependency closure used from one C++ header. "
            "STL headers and standard-library symbols are not expanded or analyzed."
        ),
    )
    parser.add_argument("--version", action="version", version=f"%(prog)s {__version__}")
    parser.add_argument("--header", required=True, help="single header library to slice")
    parser.add_argument("--main", required=True, help="C++ entry source using the header")
    parser.add_argument("-o", "--output", help="generated source; stdout when omitted")
    parser.add_argument("--report", help="write a JSON selection report")
    parser.add_argument(
        "--prefix",
        action="append",
        default=[],
        metavar="TEXT",
        help="public symbol prefix; repeatable; default: n",
    )
    parser.add_argument(
        "--all-symbols",
        action="store_true",
        help="disable public-prefix filtering and index every recognized declaration",
    )
    parser.add_argument("--compiler", default="g++", help="syntax-check compiler; default: g++")
    parser.add_argument("--std", default="c++23", help="C++ dialect; default: c++23")
    parser.add_argument(
        "--repair-rounds",
        type=int,
        default=4,
        metavar="N",
        help="maximum compiler-guided closure repairs; default: 4",
    )
    parser.add_argument("--no-check", action="store_true", help="skip compiler verification")
    parser.add_argument("--no-line", action="store_true", help="omit #line before main source")
    parser.add_argument("-v", "--verbose", action="store_true", help="print closure statistics")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = _parser()
    args = parser.parse_args(argv)
    if args.repair_rounds < 0:
        parser.error("--repair-rounds must be non-negative")

    header_path = Path(args.header).expanduser().resolve()
    main_path = Path(args.main).expanduser().resolve()
    prefixes = () if args.all_symbols else tuple(args.prefix or ["n"])
    options = BuildOptions(
        prefixes=prefixes,
        compiler=args.compiler,
        std=args.std,
        check=not args.no_check,
        repair_rounds=args.repair_rounds,
        line_directives=not args.no_line,
        verbose=args.verbose,
    )

    try:
        result = bundle_single_header(
            header_path.read_text(encoding="utf-8"),
            main_path.read_text(encoding="utf-8"),
            str(header_path),
            str(main_path),
            options,
        )
        if args.output:
            Path(args.output).write_text(result.source, encoding="utf-8")
        else:
            sys.stdout.write(result.source)
        if args.report:
            Path(args.report).write_text(
                json.dumps(result.report.to_dict(), indent=2, ensure_ascii=False) + "\n",
                encoding="utf-8",
            )
        if args.verbose:
            report = result.report
            ratio = report.selected_bytes / report.total_bytes if report.total_bytes else 0.0
            print(
                f"[oj-shaker] {len(report.selected_unit_ids)} units, "
                f"{report.selected_bytes}/{report.total_bytes} bytes ({ratio:.1%})",
                file=sys.stderr,
            )
            print(
                f"[oj-shaker] seeds: {', '.join(report.seed_symbols) or '(none)'}",
                file=sys.stderr,
            )
            print(
                f"[oj-shaker] closure: {', '.join(report.selected_symbols) or '(none)'}",
                file=sys.stderr,
            )
        return 0
    except (OSError, RuntimeError, ValueError) as error:
        print(f"[oj-shaker] {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())

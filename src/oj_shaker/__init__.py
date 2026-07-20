"""Conservative symbol-level source bundling for single-header C++ libraries."""

from .bundler import bundle_single_header, remove_library_include
from .model import BuildOptions, BundleResult, SelectionReport

__version__ = "0.3.0"

__all__ = [
    "BuildOptions",
    "BundleResult",
    "SelectionReport",
    "bundle_single_header",
    "remove_library_include",
]

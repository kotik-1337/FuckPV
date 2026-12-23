#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""level_yaml.py — restricted YAML loader for level authoring (T-154, ADR-042).

Loads a level document written in YAML into the same JSON-compatible object
model used by ``level.json`` (dict/list/str/int/finite float/bool/None):

  * exactly one YAML document per stream (multi-document input is rejected);
  * only string mapping keys (non-string keys and duplicates are rejected);
  * only core JSON-compatible tags (str/int/float/bool/null/seq/map); unknown,
    custom and unsafe tags (``!!python/*``, ``!!timestamp``, ``!!binary``,
    ``!!set``, ``!!omap``, merge keys ``<<``, ...) are rejected;
  * an explicit resolver replaces PyYAML's ambiguous implicit tags:
    ``yes/no/on/off``, dates/times, ``010``, ``1:30`` and ``.inf/.nan`` stay
    plain strings, ``1e5`` is a finite float; only decimal integers and
    finite decimal/exponent floats are numbers;
  * limits on nesting depth and on the expanded ``canonical_json`` size stop
    alias bombs (shared nodes expand exponentially when serialized);
  * all errors are ``LevelYAMLError`` (ValueError, code ``MT-E-FORMAT``) with
    1-based ``line``/``col`` when a source mark is available.

The module uses a vendored pure-Python PyYAML 6.0.5 copy in
``tools/_vendor/yaml/`` (MIT, see its LICENSE file); no C extension and no
system ``yaml`` package is required. ``yaml.load``/``FullLoader``/
``UnsafeLoader`` are never used.

CLI integration (mtlvl_schema/mtlvl_build/mtbs_build/mtool) is done in T-155;
this module is standalone.
"""
from __future__ import annotations

import importlib.util
import json
import math
import re
import sys
from pathlib import Path

MT_E_FORMAT = "MT-E-FORMAT"
MAX_DEPTH = 64
MAX_CANONICAL_BYTES = 1024 * 1024  # 1 MiB expanded canonical JSON
VENDORED_YAML_VERSION = "6.0.5"

TAG_PREFIX = "tag:yaml.org,2002:"
TAG_NULL = TAG_PREFIX + "null"
TAG_BOOL = TAG_PREFIX + "bool"
TAG_INT = TAG_PREFIX + "int"
TAG_FLOAT = TAG_PREFIX + "float"
TAG_STR = TAG_PREFIX + "str"
TAG_SEQ = TAG_PREFIX + "seq"
TAG_MAP = TAG_PREFIX + "map"
ALLOWED_TAGS = frozenset({TAG_NULL, TAG_BOOL, TAG_INT, TAG_FLOAT, TAG_STR,
                          TAG_SEQ, TAG_MAP})

_NULL_VALUES = frozenset({"", "~", "null", "Null", "NULL"})
_BOOL_VALUES = {
    "true": True, "True": True, "TRUE": True,
    "false": False, "False": False, "FALSE": False,
}
_INT_RE = re.compile(r"^[-+]?(?:0|[1-9][0-9]*)$")
_FLOAT_RE = re.compile(
    r"^[-+]?(?:(?:[0-9]+\.[0-9]*|\.[0-9]+)(?:[eE][-+]?[0-9]+)?"
    r"|[0-9]+[eE][-+]?[0-9]+)$")
_NULL_RE = re.compile(r"^(?:~|null|Null|NULL|)$")
_BOOL_RE = re.compile(r"^(?:true|True|TRUE|false|False|FALSE)$")


class LevelYAMLError(ValueError):
    """Format error for restricted YAML loading (code MT-E-FORMAT)."""

    code = MT_E_FORMAT

    def __init__(self, message: str, line: int | None = None,
                 col: int | None = None):
        self.message = message
        self.line = line
        self.col = col
        if line is not None and col is not None:
            text = f"{message} at line {line} col {col}"
        else:
            text = message
        super().__init__(text)


def _load_vendored_yaml():
    """Import the vendored pure-Python PyYAML package under a private name.

    Loading under a unique package name (and temporarily blocking top-level
    ``yaml`` while its ``__init__`` tries the optional C extension import)
    guarantees that neither a system ``yaml`` nor ``_yaml*.pyd/.so`` is used.
    """
    pkg_name = "_mt_vendor_yaml"
    cached = sys.modules.get(pkg_name)
    if cached is not None:
        return cached
    pkg_dir = Path(__file__).resolve().parent / "_vendor" / "yaml"
    init = pkg_dir / "__init__.py"
    if not init.is_file():
        raise ImportError(f"vendored PyYAML not found: {pkg_dir}")
    spec = importlib.util.spec_from_file_location(
        pkg_name, init, submodule_search_locations=[str(pkg_dir)])
    if spec is None or spec.loader is None:
        raise ImportError(f"cannot load vendored PyYAML from {pkg_dir}")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[pkg_name] = mod
    saved_yaml = sys.modules.get("yaml", _MISSING)
    sys.modules["yaml"] = None  # block accidental system yaml/_yaml import
    try:
        spec.loader.exec_module(mod)
    except BaseException:
        sys.modules.pop(pkg_name, None)
        raise
    finally:
        if saved_yaml is _MISSING:
            sys.modules.pop("yaml", None)
        else:
            sys.modules["yaml"] = saved_yaml
    if getattr(mod, "__version__", None) != VENDORED_YAML_VERSION:
        raise ImportError(
            f"unexpected vendored PyYAML version {getattr(mod, '__version__', None)!r}"
            f" (expected {VENDORED_YAML_VERSION})")
    return mod


_MISSING = object()
_yaml = _load_vendored_yaml()


def _mark_of(node):
    mark = getattr(node, "start_mark", None)
    if mark is None:
        return None, None
    return mark.line + 1, mark.column + 1


def _error(message: str, node=None, line: int | None = None,
           col: int | None = None) -> LevelYAMLError:
    if node is not None:
        line, col = _mark_of(node)
    return LevelYAMLError(message, line=line, col=col)


def _parse_scalar(tag: str, value: str, node=None):
    """Build a JSON-compatible scalar from a resolved core tag."""
    if tag == TAG_NULL:
        if value not in _NULL_VALUES:
            raise _error(f"invalid null scalar {value!r}", node)
        return None
    if tag == TAG_BOOL:
        if value not in _BOOL_VALUES:
            raise _error(
                f"invalid boolean scalar {value!r} (use true/false, not yes/no/on/off)",
                node)
        return _BOOL_VALUES[value]
    if tag == TAG_INT:
        if not _INT_RE.match(value):
            raise _error(
                f"invalid integer scalar {value!r} (only decimal integers without "
                f"leading zeros/underscores are supported)", node)
        return int(value)
    if tag == TAG_FLOAT:
        if not _FLOAT_RE.match(value):
            lowered = value.lower()
            if lowered in (".inf", "+.inf", "-.inf", ".nan"):
                raise _error(f"non-finite float {value!r} is not allowed", node)
            raise _error(
                f"invalid float scalar {value!r} (only finite decimal floats "
                f"without underscores are supported)", node)
        number = float(value)
        if not math.isfinite(number):
            raise _error(f"non-finite float {value!r} is not allowed", node)
        return number
    if tag == TAG_STR:
        return value
    raise _error(f"unsupported YAML tag {tag!r}", node)


def _scalar_canonical_size(value) -> int:
    if value is None:
        return 4
    if isinstance(value, bool):
        return 4 if value else 5
    if isinstance(value, int):
        return len(str(value))
    if isinstance(value, float):
        if not math.isfinite(value):
            raise LevelYAMLError("non-finite float in document")
        return len("%.9g" % value)
    if isinstance(value, str):
        return len(json.dumps(value, ensure_ascii=False).encode("utf-8"))
    raise LevelYAMLError(f"unsupported scalar type {type(value).__name__}")


def _resolver_table():
    table: dict = {}

    def add(tag, regexp, first_chars):
        rx = re.compile(regexp)
        for ch in list(first_chars) + [None]:
            table.setdefault(ch, []).append((tag, rx))

    add(TAG_NULL, _NULL_RE.pattern, list("~nN") + [""])
    add(TAG_BOOL, _BOOL_RE.pattern, list("tTfF"))
    add(TAG_INT, _INT_RE.pattern, list("-+0123456789"))
    add(TAG_FLOAT, _FLOAT_RE.pattern, list("-+0123456789."))
    return table


class RestrictedLoader(_yaml.SafeLoader):
    """SafeLoader with explicit core resolvers and JSON-only constructors."""

    yaml_implicit_resolvers = _resolver_table()
    yaml_constructors = {}
    yaml_multi_constructors = {}

    def resolve(self, kind, value, implicit):
        # Only plain scalars use implicit resolvers; quoted/block scalars are
        # always strings (DEFAULT_SCALAR_TAG) unless explicitly tagged.
        if kind is _yaml.ScalarNode and implicit[0]:
            table = self.yaml_implicit_resolvers
            if value == "":
                candidates = table.get("", [])
            else:
                candidates = table.get(value[0], [])
            for tag, regexp in candidates + table.get(None, []):
                if regexp.match(value):
                    return tag
            return TAG_STR
        if kind is _yaml.SequenceNode:
            return TAG_SEQ
        if kind is _yaml.MappingNode:
            return TAG_MAP
        return TAG_STR

    def construct_mapping(self, node, deep=False):
        if not isinstance(node, _yaml.MappingNode):
            raise _error("expected a mapping node", node)
        mapping = {}
        for key_node, value_node in node.value:
            key = self.construct_object(key_node, deep=deep)
            if not isinstance(key, str):
                raise _error("mapping keys must be strings", key_node)
            if key == "<<":
                raise _error("merge key '<<' is not allowed", key_node)
            if key in mapping:
                raise _error(f"duplicate key {key!r}", key_node)
            mapping[key] = self.construct_object(value_node, deep=deep)
        return mapping


def _construct_scalar_node(loader, node):
    if not isinstance(node, _yaml.ScalarNode):
        raise _error(f"expected a scalar for tag {node.tag!r}", node)
    return _parse_scalar(node.tag, node.value, node)


def _construct_null(loader, node):
    return _construct_scalar_node(loader, node)


def _construct_bool(loader, node):
    return _construct_scalar_node(loader, node)


def _construct_int(loader, node):
    return _construct_scalar_node(loader, node)


def _construct_float(loader, node):
    return _construct_scalar_node(loader, node)


def _construct_str(loader, node):
    return _construct_scalar_node(loader, node)


def _construct_seq(loader, node):
    if not isinstance(node, _yaml.SequenceNode):
        raise _error("expected a sequence node", node)
    data = []
    yield data
    data.extend(loader.construct_sequence(node))


def _construct_map(loader, node):
    if not isinstance(node, _yaml.MappingNode):
        raise _error("expected a mapping node", node)
    data = {}
    yield data
    value = loader.construct_mapping(node)
    data.update(value)


def _reject_tag(loader, node):
    raise _error(f"unsupported YAML tag {node.tag!r}", node)


RestrictedLoader.yaml_constructors = {
    TAG_NULL: _construct_null,
    TAG_BOOL: _construct_bool,
    TAG_INT: _construct_int,
    TAG_FLOAT: _construct_float,
    TAG_STR: _construct_str,
    TAG_SEQ: _construct_seq,
    TAG_MAP: _construct_map,
    None: _reject_tag,
}
RestrictedLoader.yaml_multi_constructors = {}


def _validate_node_graph(root, max_depth: int, max_canonical_bytes: int) -> None:
    """Validate tags/keys/duplicates and measure expanded depth/size.

    Works on the composed node graph so every error carries line:col from the
    offending node. Shared nodes (anchors/aliases) are memoized by identity;
    their canonical size still multiplies on every reference, which catches
    alias bombs without materializing the expanded JSON.
    """
    memo: dict[int, tuple[int, int]] = {}
    active: set[int] = set()

    def visit(node, depth: int) -> tuple[int, int]:
        if depth > max_depth:
            raise _error(f"nesting depth exceeds limit {max_depth}", node)
        tag = node.tag
        if tag not in ALLOWED_TAGS:
            raise _error(f"unsupported YAML tag {tag!r}", node)
        key = id(node)
        if key in memo:
            size, rel_depth = memo[key]
            if depth + rel_depth - 1 > max_depth:
                raise _error(f"nesting depth exceeds limit {max_depth}", node)
            return size, rel_depth
        if key in active:
            raise _error("recursive alias/cycle is not allowed", node)
        active.add(key)

        if isinstance(node, _yaml.ScalarNode):
            if tag in (TAG_SEQ, TAG_MAP):
                raise _error(f"unexpected collection tag {tag!r} on a scalar", node)
            value = _parse_scalar(tag, node.value, node)
            size = _scalar_canonical_size(value)
            rel_depth = 1
        elif isinstance(node, _yaml.SequenceNode):
            if tag != TAG_SEQ:
                raise _error(f"unexpected tag {tag!r} on a sequence", node)
            size = 2
            rel_depth = 1
            for index, child in enumerate(node.value):
                child_size, child_depth = visit(child, depth + 1)
                size += child_size + (1 if index else 0)
                if size > max_canonical_bytes:
                    raise _error(
                        f"expanded canonical JSON exceeds limit {max_canonical_bytes} bytes",
                        node)
                if child_depth + 1 > rel_depth:
                    rel_depth = child_depth + 1
        elif isinstance(node, _yaml.MappingNode):
            if tag != TAG_MAP:
                raise _error(f"unexpected tag {tag!r} on a mapping", node)
            size = 2
            rel_depth = 1
            seen_keys: set[str] = set()
            for index, (key_node, value_node) in enumerate(node.value):
                if not isinstance(key_node, _yaml.ScalarNode):
                    raise _error("mapping keys must be strings", key_node)
                if key_node.tag != TAG_STR:
                    raise _error("mapping keys must be strings", key_node)
                if key_node.value == "<<":
                    raise _error("merge key '<<' is not allowed", key_node)
                if key_node.value in seen_keys:
                    raise _error(f"duplicate key {key_node.value!r}", key_node)
                seen_keys.add(key_node.value)
                key_size = len(json.dumps(key_node.value, ensure_ascii=False).encode("utf-8"))
                value_size, value_depth = visit(value_node, depth + 1)
                size += key_size + 1 + value_size + (1 if index else 0)
                if size > max_canonical_bytes:
                    raise _error(
                        f"expanded canonical JSON exceeds limit {max_canonical_bytes} bytes",
                        node)
                if value_depth + 1 > rel_depth:
                    rel_depth = value_depth + 1
        else:
            raise _error(f"unsupported YAML node {type(node).__name__}", node)

        if size > max_canonical_bytes:
            raise _error(
                f"expanded canonical JSON exceeds limit {max_canonical_bytes} bytes",
                node)
        active.remove(key)
        memo[key] = (size, rel_depth)
        return size, rel_depth

    visit(root, 1)


def _wrap_yaml_error(exc, source_name: str | None = None) -> LevelYAMLError:
    problem = getattr(exc, "problem", None)
    context = getattr(exc, "context", None)
    mark = getattr(exc, "problem_mark", None)
    if mark is None:
        mark = getattr(exc, "context_mark", None)
    line = mark.line + 1 if mark is not None else None
    col = mark.column + 1 if mark is not None else None
    if problem and "another document" in str(problem):
        message = "expected exactly one YAML document (multi-document input is not allowed)"
    elif problem:
        message = f"YAML error: {problem}"
        if context:
            message += f" ({context.strip()})"
    else:
        message = "YAML error: " + str(exc).splitlines()[0].strip()
    if source_name:
        message = f"{source_name}: {message}"
    return LevelYAMLError(message, line=line, col=col)


def loads_level_document(text: str, *, source_name: str | None = None,
                         max_depth: int = MAX_DEPTH,
                         max_canonical_bytes: int = MAX_CANONICAL_BYTES):
    """Load one restricted YAML document from a string."""
    if not isinstance(text, str):
        raise LevelYAMLError("YAML input must be a string")
    if text.startswith("\ufeff"):
        text = text[1:]
    if max_depth < 1:
        raise ValueError("max_depth must be >= 1")
    if max_canonical_bytes < 2:
        raise ValueError("max_canonical_bytes must be >= 2")
    loader = RestrictedLoader(text)
    try:
        try:
            node = loader.get_single_node()
        except _yaml.YAMLError as exc:
            raise _wrap_yaml_error(exc, source_name) from None
        except RecursionError:
            raise LevelYAMLError(
                "nesting exceeds parser recursion limit", line=1, col=1) from None
        if node is None:
            raise LevelYAMLError("expected exactly one YAML document, got none",
                                 line=1, col=1)
        _validate_node_graph(node, max_depth, max_canonical_bytes)
        try:
            return loader.construct_document(node)
        except _yaml.YAMLError as exc:
            raise _wrap_yaml_error(exc, source_name) from None
        except RecursionError:
            raise LevelYAMLError(
                "nesting exceeds parser recursion limit", line=1, col=1) from None
    finally:
        loader.dispose()


def load_level_document(path, *, max_depth: int = MAX_DEPTH,
                        max_canonical_bytes: int = MAX_CANONICAL_BYTES):
    """Read and parse a level YAML file with the restricted loader."""
    path = Path(path)
    raw = path.read_bytes()
    try:
        text = raw.decode("utf-8-sig")
    except UnicodeDecodeError as exc:
        prefix = raw[:exc.start].decode("utf-8-sig", errors="replace")
        line = prefix.count("\n") + 1
        col = len(prefix.rsplit("\n", 1)[-1]) + 1
        raise LevelYAMLError(
            f"{path}: file is not valid UTF-8: {exc}", line=line, col=col) from None
    return loads_level_document(
        text, source_name=str(path), max_depth=max_depth,
        max_canonical_bytes=max_canonical_bytes)


# ControlledLoader is the public loader class; the module-level name is kept
# stable for tests and future CLI diagnostics.
ControlledLoader = RestrictedLoader


def get_loader_class():
    """Return the restricted SafeLoader subclass (for tests/diagnostics)."""
    return RestrictedLoader

# Copyright (c) 2026 Daniel Joppi (https://github.com/swarm-routing)
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""mkdocs hook: fail the build when two pages have one URL (#1491).

`x.md` and `x/README.md` both build to `x/`, and mkdocs lets the last one win
without a word, `--strict` or not. It is listed after mkdocs_hooks.py in
mkdocs.yml, so it sees the release pages that one generates. A file of its own
because it is dual-licensed and mkdocs_hooks.py is GPL-2.0-only (LICENSING.md).
"""

from __future__ import annotations

from mkdocs.exceptions import PluginError


def on_files(files, config):
    seen: dict[str, str] = {}
    clashes = []
    for f in files.documentation_pages():
        first = seen.setdefault(f.dest_uri, f.src_uri)
        if first != f.src_uri:
            clashes.append(f"{first} and {f.src_uri} both build to {f.url}")
    if clashes:
        raise PluginError("one URL, two pages (rename one): " + "; ".join(clashes))
    return files

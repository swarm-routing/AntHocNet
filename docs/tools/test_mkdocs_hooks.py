# SPDX-License-Identifier: MIT OR GPL-2.0-only
# Copyright (C) 2026 Daniel Henrique Joppi
"""Tests of the docs build's one-page-per-URL check (#1491).

mkdocs loads and runs the hook, as a build does, so this needs what the hook
needs: mkdocs and the site shell (tools/checks/fetch-site-web.sh).
Run: python3 docs/tools/test_mkdocs_hooks.py
"""

import os
import unittest

from mkdocs.config.defaults import MkDocsConfig
from mkdocs.exceptions import PluginError
from mkdocs.structure.files import File, Files

TOOLS = os.path.dirname(os.path.abspath(__file__))


def run_on_files(*names):
    config = MkDocsConfig()
    config.load_dict({
        "site_name": "test",
        "docs_dir": os.path.dirname(TOOLS),
        "hooks": [os.path.join(TOOLS, "mkdocs_hooks.py")],
    })
    errors, _ = config.validate()
    assert not errors, errors
    files = Files([File(name, "docs", "site", use_directory_urls=True) for name in names])
    return config.plugins.on_files(files, config=config)


class OnePagePerUrl(unittest.TestCase):
    def test_two_pages_on_one_url_fail_and_are_named(self):
        with self.assertRaises(PluginError) as caught:
            run_on_files("benchmarks.md", "benchmarks/README.md")
        self.assertIn("benchmarks.md and benchmarks/README.md", str(caught.exception))

    def test_a_page_beside_its_folder_passes(self):
        files = run_on_files("benchmarks.md", "benchmarks/pages.md")
        self.assertIsNotNone(files.get_file_from_path("benchmarks/pages.md"))


if __name__ == "__main__":
    unittest.main()

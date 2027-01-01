"""Runs the web replay's JavaScript unit tests (tests/js) with Node's built-in runner."""

import shutil
import subprocess
from pathlib import Path

import pytest

JS_TEST_DIR = Path(__file__).parent / "js"


@pytest.mark.skipif(shutil.which("node") is None, reason="Node.js is not installed")
def test_web_replay_javascript_unit_tests_pass():
    test_files = sorted(str(p) for p in JS_TEST_DIR.glob("*.test.mjs"))
    assert test_files, "no JavaScript tests found"

    result = subprocess.run(
        ["node", "--test", *test_files],
        capture_output=True,
        text=True,
        timeout=120,
    )

    assert result.returncode == 0, result.stdout + result.stderr

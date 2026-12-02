"""Regression checks for fixture ownership and concurrent test runs."""
import os
import pathlib
import subprocess
import sys
import tempfile

oscc = pathlib.Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    existing = root / "__test_tmp"
    existing.mkdir()
    marker = existing / "keep.txt"
    marker.write_text("do not delete", encoding="utf-8")
    fixtures = root / "fixtures"
    fixtures.mkdir()
    env = os.environ.copy()
    env.update({"TMPDIR": str(fixtures), "TMP": str(fixtures), "TEMP": str(fixtures)})
    processes = [subprocess.Popen([str(oscc), "--test", "--no-bench"], cwd=root,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                  text=True, env=env) for _ in range(2)]
    for process in processes:
        stdout, stderr = process.communicate(timeout=60)
        if process.returncode != 0:
            raise AssertionError(f"test process failed: {stdout}\n{stderr}")
        if "Failed: 0" not in stdout:
            raise AssertionError(f"missing successful summary: {stdout}")
    if list(fixtures.iterdir()):
        raise AssertionError("test fixture directories were not cleaned up")
    if marker.read_text(encoding="utf-8") != "do not delete":
        raise AssertionError("existing working-directory fixture was changed")
print("parallel runs preserve an existing __test_tmp directory")

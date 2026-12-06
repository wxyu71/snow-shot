#!/usr/bin/env python3
"""Regression for retargeted PR events and depth-two test merge checkouts."""
from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

HELPER = Path(__file__).resolve().with_name("ci_pr_merge_base.py")


def git(root: Path, *args: str) -> str:
    return subprocess.check_output(
        ["git", "-C", str(root), *args], text=True, stderr=subprocess.DEVNULL
    ).strip()


with tempfile.TemporaryDirectory(prefix="snow-pr-base-") as tmp:
    root = Path(tmp) / "repo"
    root.mkdir()
    git(root, "init", "-b", "main")
    git(root, "config", "user.email", "test@example.invalid")
    git(root, "config", "user.name", "CI fixture")
    (root / "base.txt").write_text("old base\n", encoding="utf-8")
    git(root, "add", ".")
    git(root, "commit", "-m", "old target")
    old_base = git(root, "rev-parse", "HEAD")
    git(root, "checkout", "-b", "feature")
    (root / "feature.txt").write_text("feature\n", encoding="utf-8")
    git(root, "add", ".")
    git(root, "commit", "-m", "feature")
    head = git(root, "rev-parse", "HEAD")
    git(root, "checkout", "main")
    (root / "base.txt").write_text("new base\n", encoding="utf-8")
    git(root, "commit", "-am", "new target")
    base = git(root, "rev-parse", "HEAD")
    git(root, "merge", "--no-ff", "feature", "-m", "test merge")
    merge = git(root, "rev-parse", "HEAD")
    shallow = Path(tmp) / "shallow"
    subprocess.run(
        ["git", "clone", "--depth=2", root.as_uri(), str(shallow)],
        check=True, capture_output=True,
    )
    absent = subprocess.run(
        ["git", "-C", str(shallow), "cat-file", "-e", old_base + "^{commit}"],
        capture_output=True,
    )
    assert absent.returncode != 0, "fixture must omit the stale event base"

    def check(event_head: str, event_base: str, merge_sha: str = merge):
        return subprocess.run(
            [sys.executable, str(HELPER), "--merge", merge_sha,
             "--event-head", event_head, "--event-base", event_base],
            cwd=shallow, capture_output=True, text=True,
        )

    normal = check(head, base)
    assert normal.returncode == 0 and normal.stdout.strip() == base, normal.stderr
    retarget = check(head, old_base)
    assert retarget.returncode == 0 and retarget.stdout.strip() == base, retarget.stderr
    assert "differs" in retarget.stderr
    assert check(base, old_base).returncode != 0, "wrong PR head accepted"
    assert check(head, old_base, head).returncode != 0, "wrong checkout accepted"

print("PR merge parent and shallow retarget regression passed")

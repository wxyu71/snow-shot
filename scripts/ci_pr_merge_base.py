#!/usr/bin/env python3
"""Resolve the immutable, actually checked-out PR test merge's base."""
from __future__ import annotations

import argparse
import re
import subprocess
import sys


def git(*args: str) -> str:
    return subprocess.check_output(["git", *args], text=True).strip()


def tested_base(merge: str, event_head: str, event_base: str) -> str:
    for sha in (merge, event_head, event_base):
        if not re.fullmatch(r"[0-9a-f]{40}", sha):
            raise ValueError("Expected full Git commit IDs for PR identity")
    if git("rev-parse", "HEAD") != merge:
        raise ValueError("Checked-out HEAD differs from the workflow merge SHA")
    parents = git("show", "-s", "--format=%P", merge).split()
    if len(parents) != 2 or parents[1] != event_head:
        raise ValueError("PR test merge does not have the expected head as second parent")
    base = parents[0]
    for sha in parents:
        git("cat-file", "-e", f"{sha}^{{commit}}")
    if base != event_base:
        print(
            f"PR event base {event_base} differs from checked-out test merge "
            f"base {base}; using the actual tested base.",
            file=sys.stderr,
        )
    return base


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--merge", required=True)
    parser.add_argument("--event-head", required=True)
    parser.add_argument("--event-base", required=True)
    args = parser.parse_args()
    try:
        print(tested_base(args.merge, args.event_head, args.event_base))
        return 0
    except (ValueError, subprocess.CalledProcessError) as exc:
        print(f"PR merge identity verification failed: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())

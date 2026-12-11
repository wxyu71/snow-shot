#!/usr/bin/env python3
"""Find and verify recent same-tree acceptance evidence, for non-publishing main only."""
from __future__ import annotations

import argparse
import json
import os
import re
import stat
import subprocess
import sys
import zipfile
from datetime import datetime, timedelta, timezone
from pathlib import Path

REPO = "wxyu71/snow-shot"
REPO_ID = 1457922312
WORKFLOW = ".github/workflows/community-windows-x64.yml"
SHA = re.compile(r"[0-9a-f]{40}")
DIGEST = re.compile(r"sha256:[0-9a-f]{64}")


def api(path):
    return json.loads(subprocess.check_output(["gh", "api", f"repos/{REPO}/{path}"], text=True))


def ancestor(sha):
    return subprocess.run(["git", "merge-base", "--is-ancestor", sha, "HEAD"],
                          check=False).returncode == 0


def timestamp(value):
    return datetime.fromisoformat(value.replace("Z", "+00:00"))


def successful_job(jobs, name, steps=()):
    matches = [job for job in jobs if job["name"] == name or job["name"].startswith(name + " (")]
    if len(matches) != 1:
        return None
    job = matches[0]
    if job.get("status") != "completed" or job.get("conclusion") != "success":
        return None
    completed = {step["name"] for step in job.get("steps", []) if step.get("conclusion") == "success"}
    return job if set(steps) <= completed else None


def find_candidate(tree, current_run, get=api, is_ancestor=ancestor, now=None):
    now = now or datetime.now(timezone.utc)
    workflow = get("actions/workflows/community-windows-x64.yml")
    cutoff = now - timedelta(days=2)
    runs = get(f"actions/workflows/{workflow['id']}/runs?event=pull_request&status=success&per_page=30")
    for run in runs["workflow_runs"]:
        head = run.get("head_sha", "")
        if (run["id"] == current_run or run.get("workflow_id") != workflow["id"]
                or run.get("path") != WORKFLOW or run.get("event") != "pull_request"
                or run.get("status") != "completed" or run.get("conclusion") != "success"
                or run.get("repository", {}).get("id") != REPO_ID
                or (run.get("head_repository") or {}).get("id") != REPO_ID
                or not SHA.fullmatch(head) or timestamp(run["updated_at"]) < cutoff
                or not is_ancestor(head)):
            continue
        run_id = run["id"]
        attempt = run["run_attempt"]
        jobs = get(f"actions/runs/{run_id}/attempts/{attempt}/jobs?per_page=100")["jobs"]
        if not all(successful_job(jobs, name) for name in
                   ("preflight", "native-smoke", "windows-contracts", "installer-contracts")):
            continue
        native = successful_job(jobs, "windows-native", (
            "Run focused Windows PaddleOCR contract first",
            "Run focused Windows schema contract first", "Run Community native acceptance tests",
        ))
        build = successful_job(jobs, "windows-production", (
            "Build production Windows x64", "Package production installers",
            "Verify unsigned candidate checkpoint", "Upload exact same-run installer checkpoint",
        ))
        smoke = successful_job(jobs, "windows-installer-smoke", (
            "Verify downloaded same-run candidate before execution",
            "Smoke-test real Inno installers and pinned Beta 1 migration",
            "Reverify accepted candidate assets", "Upload release candidates",
        ))
        gate = successful_job(jobs, "Required Community Windows acceptance", (
            "Verify complete acceptance or authorized scope",
        ))
        if not native or not build or not smoke or not gate:
            continue
        for artifact in get(f"actions/runs/{run_id}/artifacts?per_page=100")["artifacts"]:
            match = re.fullmatch(r"community-windows-x64-([0-9a-f]{40})", artifact["name"])
            if not match or artifact.get("expired") is not False:
                continue
            provenance = artifact.get("workflow_run") or {}
            if (provenance.get("id") != run_id or provenance.get("repository_id") != REPO_ID
                    or provenance.get("head_repository_id") != REPO_ID
                    or provenance.get("head_sha") != head
                    or not DIGEST.fullmatch(artifact.get("digest") or "")
                    or not timestamp(smoke["started_at"]) <= timestamp(artifact["created_at"])
                    <= timestamp(smoke["completed_at"])):
                continue
            merge = get(f"git/commits/{match.group(1)}")
            parents = merge.get("parents", [])
            if (merge.get("sha") != match.group(1) or merge.get("tree", {}).get("sha") != tree
                    or len(parents) != 2 or parents[1]["sha"] != head
                    or not is_ancestor(parents[0]["sha"])):
                continue
            return {"artifact": artifact["id"], "digest": artifact["digest"], "run": run_id}
    return None


def extract(source, destination):
    """Artifact must contain only ordinary top-level candidate files."""
    destination = Path(destination)
    destination.mkdir(exist_ok=False)
    with zipfile.ZipFile(source) as archive:
        files = archive.infolist()
        if not files or len(files) > 100 or sum(item.file_size for item in files) > 8 * 1024**3:
            raise ValueError("Invalid accepted archive inventory")
        seen = set()
        for item in files:
            mode = item.external_attr >> 16
            if (not re.fullmatch(r"[A-Za-z0-9_.-]+", item.filename)
                    or item.filename in (".", "..") or item.filename.lower() in seen
                    or item.is_dir() or stat.S_ISLNK(mode)):
                raise ValueError("Unsafe accepted archive path")
            seen.add(item.filename.lower())
        archive.extractall(destination)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--extract", nargs=2)
    args = parser.parse_args()
    if args.extract:
        extract(*args.extract)
        return
    if (os.environ.get("GITHUB_REPOSITORY") != REPO
            or os.environ.get("GITHUB_REF") != "refs/heads/main"
            or os.environ.get("GITHUB_EVENT_NAME") != "push"):
        raise SystemExit("Accepted candidate discovery only supports main push")
    tree = subprocess.check_output(["git", "rev-parse", "HEAD^{tree}"], text=True).strip()
    try:
        candidate = find_candidate(tree, int(os.environ["GITHUB_RUN_ID"]))
    except (OSError, subprocess.CalledProcessError, KeyError, TypeError, ValueError) as error:
        print(f"::warning::Could not discover accepted evidence; build normally: {error}", file=sys.stderr)
        return
    if candidate:
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
            for key, value in candidate.items():
                print(f"{key}={value}", file=output)


if __name__ == "__main__":
    main()

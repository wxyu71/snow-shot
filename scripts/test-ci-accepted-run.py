#!/usr/bin/env python3
"""Exercise provenance decisions with GitHub response fixtures and real ZIP files."""
import copy
import tempfile
import unittest
import zipfile
from datetime import datetime, timezone
from pathlib import Path

from ci_accepted_run import DIGEST, REPO_ID, WORKFLOW, extract, find_candidate

HEAD = "1" * 40
BASE = "2" * 40
TREE = "3" * 40
MERGE = "4" * 40
NOW = datetime(2026, 12, 8, tzinfo=timezone.utc)
TIME = "2026-12-07T12:00:00Z"


def job(name, steps=()):
    return {"name": name, "status": "completed", "conclusion": "success",
            "started_at": TIME, "completed_at": "2026-12-07T12:30:00Z",
            "steps": [{"name": step, "conclusion": "success"} for step in steps]}


def fixture():
    run = {"id": 10, "workflow_id": 8, "path": WORKFLOW, "event": "pull_request",
           "status": "completed", "conclusion": "success", "repository": {"id": REPO_ID},
           "head_repository": {"id": REPO_ID}, "head_sha": HEAD, "updated_at": TIME,
           "run_attempt": 1}
    jobs = [job(name) for name in ("preflight", "native-smoke", "windows-contracts", "installer-contracts")]
    jobs.append(job("windows-native", (
        "Run focused Windows PaddleOCR contract first",
        "Run focused Windows schema contract first", "Run Community native acceptance tests")))
    jobs.append(job("windows-production", (
        "Build production Windows x64", "Package production installers",
        "Verify unsigned candidate checkpoint", "Upload exact same-run installer checkpoint")))
    jobs.append(job("windows-installer-smoke (same-run verified candidate)", (
        "Verify downloaded same-run candidate before execution",
        "Smoke-test real Inno installers and pinned Beta 1 migration",
        "Reverify accepted candidate assets", "Upload release candidates")))
    jobs.append(job("Required Community Windows acceptance", (
        "Verify complete acceptance or authorized scope",)))
    artifact = {"id": 20, "name": f"community-windows-x64-{MERGE}", "expired": False,
                "digest": "sha256:" + "5" * 64, "created_at": "2026-12-07T12:29:00Z",
                "workflow_run": {"id": 10, "repository_id": REPO_ID,
                                 "head_repository_id": REPO_ID, "head_sha": HEAD}}
    return {"actions/workflows/community-windows-x64.yml": {"id": 8},
            "actions/workflows/8/runs?event=pull_request&status=success&per_page=30": {"workflow_runs": [run]},
            "actions/runs/10/attempts/1/jobs?per_page=100": {"jobs": jobs},
            "actions/runs/10/artifacts?per_page=100": {"artifacts": [artifact]},
            f"git/commits/{MERGE}": {"sha": MERGE, "tree": {"sha": TREE},
                                     "parents": [{"sha": BASE}, {"sha": HEAD}]}}


class AcceptanceTests(unittest.TestCase):
    def verify(self, data, ancestor=lambda sha: sha in (BASE, HEAD)):
        return find_candidate(TREE, 11, get=data.__getitem__, is_ancestor=ancestor, now=NOW)

    def test_exact_tree(self):
        result = self.verify(fixture())
        self.assertEqual(result["artifact"], 20)
        self.assertTrue(DIGEST.fullmatch(result["digest"]))

    def test_fork_failed_gate_wrong_tree_old_artifact(self):
        data = fixture()
        keys = list(data)
        cases = [
            (keys[1], lambda value: value["workflow_runs"][0].update(head_repository={"id": 99})),
            (keys[2], lambda value: value["jobs"][-1].update(conclusion="failure")),
            (keys[2], lambda value: value["jobs"][-2].update(conclusion="skipped")),
            (keys[2], lambda value: value["jobs"][-3]["steps"][1].update(conclusion="skipped")),
            (keys[2], lambda value: value["jobs"][-4]["steps"][2].update(conclusion="skipped")),
            (keys[3], lambda value: value["artifacts"][0].update(created_at="2026-12-06T12:00:00Z")),
            (keys[3], lambda value: value["artifacts"][0].update(digest="bad")),
            (keys[4], lambda value: value["tree"].update(sha="0" * 40)),
            (keys[4], lambda value: value["parents"][1].update(sha="9" * 40)),
        ]
        for key, mutate in cases:
            with self.subTest(key=key):
                modified = copy.deepcopy(data)
                mutate(modified[key])
                self.assertIsNone(self.verify(modified))
        self.assertIsNone(self.verify(data, ancestor=lambda _: False))

    def test_safe_extraction(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "accepted.zip"
            with zipfile.ZipFile(source, "w") as archive:
                archive.writestr("candidate.exe", b"fixture")
            extract(source, root / "good")
            self.assertEqual((root / "good/candidate.exe").read_bytes(), b"fixture")
            with zipfile.ZipFile(source, "w") as archive:
                archive.writestr("../escape.exe", b"bad")
            with self.assertRaises(ValueError):
                extract(source, root / "bad")
            self.assertFalse((root / "escape.exe").exists())


if __name__ == "__main__":
    unittest.main()

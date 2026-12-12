"""Compare pinned updater subtree histories by blob; report real diff3 overlaps."""
import subprocess
import tempfile
from pathlib import Path

BASE = "16e874fd8a070d70e50efc0e80eaaf8d1d52d50c:snow_shot/rust/snow-shot-updater"
OURS = "4becdf31cad26b94f39e54530aa4e22faffc56c2:snow_shot/rust/snow-shot-updater"
UPSTREAM = "24969956c0d834625d8e566118f4d1aae8ed630d"


def git(*args):
    return subprocess.check_output(["git", *args])


def tree(ref):
    entries = {}
    for line in git("ls-tree", "-r", "-z", ref).split(b"\0"):
        if not line:
            continue
        meta, name = line.split(b"\t", 1)
        mode, kind, sha = meta.decode().split()
        assert kind == "blob", (ref, name)
        entries[name.decode()] = (mode, sha)
    return entries


base, ours, upstream = map(tree, (BASE, OURS, UPSTREAM))
for path in sorted(set(base) | set(ours) | set(upstream)):
    b, o, u = (tree.get(path) for tree in (base, ours, upstream))
    if o == u or b == u or b == o:
        continue
    print(f"UPDATER DIVERGENCE {path}", flush=True)
    if not all((b, o, u)):
        print("non-text structural overlap", flush=True)
        continue
    with tempfile.TemporaryDirectory() as tmp:
        files = []
        for name, entry in (("ours", o), ("base", b), ("theirs", u)):
            file = Path(tmp) / name
            file.write_bytes(git("cat-file", "blob", entry[1]))
            files.append(str(file))
        result = subprocess.run(
            ["git", "merge-file", "--diff3", "-p", "-L", "ours", "-L", "base", "-L", "theirs", *files],
            check=False, capture_output=True, text=True
        )
        if result.returncode == 0:
            print("clean three-way text merge", flush=True)
        elif result.returncode > 0 and result.returncode < 128:
            lines = result.stdout.splitlines()
            active = False
            for line in lines:
                if line.startswith("<<<<<<<"):
                    active = True
                if active:
                    print(line)
                if line.startswith(">>>>>>>"):
                    active = False
        else:
            raise RuntimeError(result.stderr)

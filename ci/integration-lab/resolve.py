"""Reviewed, path-specific first-pass resolutions; run only in the pinned CI merge."""
import json
import subprocess
from pathlib import Path

BASE = "bd5ea7d4fc3258703df307154dd840adddf1800f"


def git(*args):
    return subprocess.check_output(["git", *args], text=True)


def stages():
    entries = {}
    for line in git("ls-files", "-u").splitlines():
        meta, path = line.split("\t", 1)
        _, _, stage = meta.split()
        entries.setdefault(path, set()).add(int(stage))
    return entries


def write_resolution(path, content):
    assert stages().get(path) == {1, 2, 3}, path
    Path(path).write_text(content, encoding="utf-8")
    git("add", "--", path)
    print("Resolved reviewed documentation:", path)


policy = json.loads(git("show", f"{BASE}:.github/upstream-protection.json"))
for path in sorted(set(policy["deleted_files"]) & stages().keys()):
    # Only honor a previously documented deliberate Community deletion.
    assert stages()[path] == {1, 3}, path
    git("rm", "-f", "--", path)
    print("Preserved protected Community deletion:", path)

# Community publishes Inno only. No MSIX build or distribution is supported.
path = "docs/snow-shot-msix.md"
assert stages()[path] == {1, 3}
git("rm", "-f", "--", path)
print("Preserved Community non-MSIX documentation deletion:", path)

# Upstream README changes are official clone/build links and a translation
# acknowledgement. Keep Community links; carry the acknowledgement as upstream
# attribution without making a new provider or upstream service a dependency.
for path, note in (
    ("README.md", "\n## Acknowledgments\n\nThe upstream project acknowledges Bilibili's [Index Translate](https://index-translate.bilibili.com/) free translation API.\n"),
    ("README.zh-CN.md", "\n## 致谢\n\n上游项目感谢哔哩哔哩提供免费的翻译 API：[Index Translate](https://index-translate.bilibili.com/)。\n"),
):
    write_resolution(path, git("show", f":2:{path}").rstrip() + "\n" + note)

# Adopt the upstream drawing-module terminology but retain Community build,
# testing, CI, release, security and licensing requirements.
path = "AGENTS.md"
ours = git("show", f":2:{path}")
old = "- `snow_image/`, `ant_design_qt/`, `snow_draw_engine_qt/` – Qt/C++ libraries; each has its own `CMakeLists.txt`, `tests/`, and license file."
new = "- `snow_image/`, `ant_design_qt/`, `snow_draw_qt/` – Qt/C++ libraries; each has its own `CMakeLists.txt`, `tests/`, and license file.\n- `snow-draw-engine/` and `snow_draw_qt/` are sibling Git submodules. The first owns the Rust workspace and C API, the second owns the Qt canvas. Run focused drawing crate tests inside `snow-draw-engine/`."
assert ours.count(old) == 1
ours = ours.replace(old, new)
old = "`ant_design_qt/`, `snow_draw_engine_qt/`, and `snow_memory/`"
assert ours.count(old) == 1
ours = ours.replace(old, "`ant_design_qt/`, `snow-draw-engine/`, `snow_draw_qt/`, and `snow_memory/`")
write_resolution(path, ours)

print("Remaining paths after first-pass resolution:", len(stages()))
for path in sorted(stages()):
    if stages()[path] == {1, 2, 3}:
        git("checkout", "--conflict=diff3", "--", path)
        # Log only conflict hunks, not whole source files.
        data = Path(path).read_text(encoding="utf-8", errors="replace").splitlines()
        hunks = []
        current = None
        for line in data:
            if line.startswith("<<<<<<<"):
                current = [line]
            elif current is not None:
                current.append(line)
                if line.startswith(">>>>>>>"):
                    hunks.append(current)
                    current = None
        print(f"--- {path}: {len(hunks)} conflict hunks ---")
        for hunk in hunks:
            if len(hunk) <= 100:
                print("\n".join(hunk))
            else:
                print("\n".join(hunk[:45] + ["... [truncated; artifact has full diff] ..."] + hunk[-45:]))

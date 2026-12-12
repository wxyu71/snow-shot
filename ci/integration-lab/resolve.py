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


# Reconcile individual diff3 hunks, preserving all automatically merged context.
import re
HUNK = re.compile(r"^<<<<<<< ours\n(.*?)^\|\|\|\|\|\|\| base\n(.*?)^=======\n(.*?)^>>>>>>> theirs\n", re.M | re.S)


def resolve_hunks(path, handlers, post=None):
    assert stages()[path] == {1, 2, 3}, path
    git("checkout", "--conflict=diff3", "--", path)
    text = Path(path).read_text(encoding="utf-8")
    hunks = list(HUNK.finditer(text))
    assert len(hunks) == len(handlers), (path, len(hunks))
    for match, handler in reversed(list(zip(hunks, handlers))):
        replacement = handler(*match.groups())
        text = text[:match.start()] + replacement + text[match.end():]
    assert not any(marker in text for marker in ("<<<<<<< ours", "||||||| base", ">>>>>>> theirs")), path
    if post:
        text = post(text)
    Path(path).write_text(text, encoding="utf-8")
    git("add", "--", path)
    print("Resolved reviewed source hunks:", path)


def additive(ours, base, theirs):
    assert not base.strip(), base
    return ours + theirs


def retain_version(ours, base, theirs):
    assert ours == 'set(SNOW_SHOT_VERSION "1.6.3-beta.2")\n'
    assert theirs == 'set(SNOW_SHOT_VERSION "1.8.4")\n'
    # Do not accidentally publish a version during integration.
    return ours


resolve_hunks("CMakeLists.txt", [retain_version])
resolve_hunks("snow_shot/CMakeLists.txt", [additive])
resolve_hunks("snow_shot/src/storage/configurationschema.cpp", [additive])


def meter_api(ours, base, theirs):
    assert "meter.try_update(" in ours and "meter.fetch_update(" in base
    assert "self.shared.sources" in theirs and theirs.count("meter.fetch_update(") == 1
    return theirs.replace("meter.fetch_update(", "meter.try_update(")


resolve_hunks("snow-crates/crates/snow-audio-recorder/src/control.rs", [meter_api, meter_api])
resolve_hunks("snow_shot/include/snow_shot/storage/capturehistorytypes.h", [additive])


def history_list(ours, base, theirs):
    assert "CaptureHistorySource::OnlineOcr})" in ours
    assert "CaptureHistorySource::OpenedInImageEditing})" in theirs
    return ours.replace("CaptureHistorySource::OnlineOcr})",
                        "CaptureHistorySource::OnlineOcr,\n          CaptureHistorySource::OpenedInImageEditing})")


resolve_hunks("snow_shot/src/storage/capturehistoryrepository.cpp", [additive, history_list])


def fixture_runtime(ours, base, theirs):
    assert "if (!cached)" in ours and "runtimes/1.5.3/" in ours
    assert "kCurrentRuntimeVersion" in theirs
    return "            if (!cached) {\n" + "".join("    " + line + "\n" for line in theirs.splitlines()) + "            }\n"


resolve_hunks("snow_shot/tests/screenshot_ocr_assets_tests.cpp", [fixture_runtime])


def retain_test(ours, base, theirs):
    assert ("futureVersion" in ours or "currentVersion" in ours) and "futureVersion" in theirs
    return ours


def remove_duplicate_future(text):
    line = "    const int futureVersion = ConfigurationStore::currentSchemaVersion() + 1;\n"
    assert text.count(line) == 1
    return text.replace(line, "", 1)


resolve_hunks("snow_shot/tests/free_translation_tests.cpp",
              [retain_test, retain_test, retain_test], remove_duplicate_future)



# GPUI moved out of the upstream root and is not a Community distribution
# target. Preserve the two atomic-API compatibility changes as a portable,
# checked patch for the independently maintained optional adapter.
import tempfile
import tarfile
import io

gpui_paths = [
    "snow-draw-engine-gpui/src/gpu_wake.rs",
    "snow-draw-engine-gpui/src/smart_erase.rs",
]
for path in gpui_paths:
    assert stages()[path] == {1, 2}, path
patch = git("diff", "--no-ext-diff",
            "16e874fd8a070d70e50efc0e80eaaf8d1d52d50c",
            "4becdf31cad26b94f39e54530aa4e22faffc56c2",
            "--", *gpui_paths)
assert patch.count(".fetch_update(") == patch.count(".try_update(") == 2
patch = patch.replace("a/snow-draw-engine-gpui/", "a/").replace("b/snow-draw-engine-gpui/", "b/")
with tempfile.TemporaryDirectory() as tmp:
    archive = subprocess.check_output(
        ["git", "archive", "e838169bbcb2457e449583609c5ac8f01e0c44c3",
         "src/gpu_wake.rs", "src/smart_erase.rs"])
    with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
        tar.extractall(tmp, filter="data")
    subprocess.run(["git", "apply", "--check", "-"], input=patch.encode(),
                   cwd=tmp, check=True)
patch_path = Path("docs/patches/snow-draw-gpui-atomic-api.patch")
patch_path.parent.mkdir(parents=True, exist_ok=True)
patch_path.write_text(
    "# Checked against mg-chao/snow-draw-gpui e838169bbcb2457e449583609c5ac8f01e0c44c3\n"
    "# Optional GPUI adapter only; not part of the Windows Community package.\n" + patch,
    encoding="utf-8")
git("add", "--", str(patch_path))
git("rm", "-f", "--", *gpui_paths)
print("Preserved optional GPUI atomic compatibility patch; removed relocated root paths.")


print("Remaining paths after reviewed resolutions:", len(stages()))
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

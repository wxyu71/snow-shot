"""Import pinned upstream updater as a reviewed Community-owned vendor subtree.

The upstream root now has a gitlink. Community retains its in-tree updater to
preserve the independent signer, source, installer, and transaction contracts
without depending on a separately maintained fork. All shared code is merged
against the original common ancestor, not replaced by the old Community tree.
"""
import shutil
import subprocess
import tempfile
from pathlib import Path

PREFIX = "snow_shot/rust/snow-shot-updater"
KEYS = "snow_shot/resources/update-trusted-keys.json"
BASE = "16e874fd8a070d70e50efc0e80eaaf8d1d52d50c:" + PREFIX
OURS = "4becdf31cad26b94f39e54530aa4e22faffc56c2:" + PREFIX
UPSTREAM = "24969956c0d834625d8e566118f4d1aae8ed630d"
ROOT_UPSTREAM = "b18033d3ff5817dc7ca698d24f843c4d8c73de08"
ROOT_OURS = "4becdf31cad26b94f39e54530aa4e22faffc56c2"


def git(*args):
    return subprocess.check_output(["git", *args])


def tree(ref):
    entries = {}
    for line in git("ls-tree", "-r", "-z", ref).split(b"\0"):
        if not line:
            continue
        meta, name = line.split(b"\t", 1)
        mode, kind, sha = meta.decode().split()
        assert kind == "blob" and mode in ("100644", "100755"), (ref, name)
        entries[name.decode()] = (mode, sha)
    return entries


def blob(entry):
    return git("cat-file", "blob", entry[1])


def merge_text(path, b, o, u):
    assert b and o and u and b[0] == o[0] == u[0], path
    with tempfile.TemporaryDirectory() as tmp:
        files = []
        for name, entry in (("ours", o), ("base", b), ("theirs", u)):
            file = Path(tmp) / name
            file.write_bytes(blob(entry))
            files.append(str(file))
        result = subprocess.run(
            ["git", "merge-file", "--diff3", "-p", *files],
            check=False, capture_output=True
        )
        assert result.returncode == 0, (path, result.stderr, result.stdout[:200])
        return (o[0], result.stdout)


base, ours, upstream = map(tree, (BASE, OURS, UPSTREAM))
merged = {}
for path in sorted(set(base) | set(ours) | set(upstream)):
    b, o, u = (source.get(path) for source in (base, ours, upstream))
    if o == u:
        entry = o
    elif b == u:
        entry = o
    elif b == o:
        entry = u
    else:
        merged[path] = merge_text(path, b, o, u)
        print("Merged divergent updater file:", path)
        continue
    if entry is not None:
        merged[path] = (entry[0], blob(entry))

# Keep exactly the same Community trust store and external override contract.
# Do not ship the official trust root introduced by the standalone submodule.
assert "resources/update-trusted-keys.json" in merged
del merged["resources/update-trusted-keys.json"]
mode, build = merged["build.rs"]
old = b'PathBuf::from("resources/update-trusted-keys.json")'
assert build.count(old) == 1
merged["build.rs"] = (mode, build.replace(old, b'PathBuf::from("../../resources/update-trusted-keys.json")'))

# RSA 0.10 uses the upstream deterministic fixture key helper. Keep the
# Community schema-3 rejection tests, adapting only fixture key construction.
mode, contract = merged["src/contract.rs"]
old = b"let key = RsaPrivateKey::new(&mut OsRng, 3072).unwrap();"
assert contract.count(old) == 1
contract = contract.replace(old, b"let key = test_signing_key();")
start = contract.index(b"fn community_transaction_feed_requires_both_exact_variants_and_inventory()")
# The Community test owns these references; do not touch upstream test code.
end = contract.find(b"\n    #[", start)
if end < 0:
    end = len(contract)
part = contract[start:end].replace(b"&key,", b"key,")
contract = contract[:start] + part + contract[end:]
merged["src/contract.rs"] = (mode, contract)
assert b'0.10.0' in merged["Cargo.toml"][1]


# Resolve the Windows long/short path discrepancy without losing lexical
# comparisons: canonicalize the deepest existing ancestor of each path,
# append any not-yet-created suffix, and compare both representations.
mode, transaction = merged["src/transaction.rs"]
old = b"""fn path_starts_with_case_insensitive(path: &Path, parent: &Path) -> bool {
    let path = comparable_path(path);
    let parent = comparable_path(parent);
    path == parent
        || path
            .get(parent.len()..)
            .is_some_and(|tail| tail.starts_with('/') && path[..parent.len()] == parent)
}"""
new = br"""fn resolved_comparable_path(path: &Path) -> String {
    let mut ancestor = absolute_clean(path);
    let mut suffix = Vec::new();
    loop {
        if let Ok(mut resolved) = fs::canonicalize(&ancestor) {
            for part in suffix.iter().rev() {
                resolved.push(part);
            }
            return comparable_path(&resolved);
        }
        let Some(name) = ancestor.file_name() else {
            return comparable_path(path);
        };
        suffix.push(name.to_os_string());
        if !ancestor.pop() {
            return comparable_path(path);
        }
    }
}

fn path_starts_with_case_insensitive(path: &Path, parent: &Path) -> bool {
    fn contains(path: &str, parent: &str) -> bool {
        path == parent
            || path.strip_prefix(parent).is_some_and(|tail| tail.starts_with('/'))
    }
    contains(&comparable_path(path), &comparable_path(parent))
        || contains(&resolved_comparable_path(path), &resolved_comparable_path(parent))
}"""
assert transaction.count(old) == 1
transaction = transaction.replace(old, new)
merged["src/transaction.rs"] = (mode, transaction)

# These tests exercise the production trust-store path, which intentionally
# queries only GitHub in Community Full x64. Assert the exact allowed source,
# not just a smaller count; leave dual-source explicit-fixture tests intact.
mode, service = merged["src/service.rs"]
for name in (
    "apply_checks_for_a_new_release_before_using_a_cached_payload",
    "manual_apply_revalidates_a_cached_payload_after_a_failed_installation",
    "metadata_request_exposes_proxy_timeout_and_cancellation_policy",
):
    start = service.index(("async fn " + name + "()").encode())
    end = service.index(b"\n    #[", start)
    part = service[start:end]
    expected = b"assert_eq!(network.requests().len(), 2);"
    count = b"if !crate::edition::MINI && crate::edition::PLATFORM == \"windows-x64\" { 1 } else { 2 }"
    if expected in part:
        part = part.replace(expected, b"assert_eq!(network.requests().len(), " + count + b");")
        part = part.replace(b"assert_eq!(service.status.state, \"Checking\");", b"""assert_eq!(service.status.state, "Checking");
            if !crate::edition::MINI && crate::edition::PLATFORM == "windows-x64" {
                assert!(network.requests().iter().all(|request| request.url.as_str().contains("github") || request.url.host_str() == Some("127.0.0.1")));
            }""")
    else:
        assert part.count(b"assert_eq!(requests.len(), 2);") == 1
        part = part.replace(b"assert_eq!(requests.len(), 2);", b"assert_eq!(requests.len(), " + count + b");")
        part = part.replace(b"vec![METADATA_TIMEOUT, METADATA_TIMEOUT]", b"vec![METADATA_TIMEOUT; " + count + b"]")
    service = service[:start] + part + service[end:]
merged["src/service.rs"] = (mode, service)

# A vendored subtree records the exact upstream source pin for future updates.
merged["COMMUNITY-UPSTREAM.md"] = ("100644", (
    "# Community updater source\n\n"
    "Merged from [snow-updater]("
    "https://github.com/mg-chao/snow-updater/tree/" + UPSTREAM + ").\n\n"
    "Retained in-tree to preserve the Community trust store, release origin, "
    "signed schema-3 transaction feed and Inno installer integration. "
    "Upstream Rust dependencies, diagnostics and tests are integrated; "
    "the upstream standalone trust store is deliberately not imported. "
    "Keep this pin current and verify both upstream and Community contracts.\n"
).encode())

# The root merge leaves an unresolved file/directory conflict at this exact
# gitlink. Replace that index subtree with the actual three-way merged files.
alias = PREFIX + "~" + ROOT_UPSTREAM
unmerged = git("ls-files", "-u", "-z")
assert alias.encode() in unmerged and (PREFIX + "/").encode() in unmerged
git("rm", "-r", "-f", "--cached", "--", PREFIX, alias)
root = Path(PREFIX)
if root.exists():
    assert root.is_dir() and not root.is_symlink()
    shutil.rmtree(root)
for path, (mode, data) in sorted(merged.items()):
    relative = Path(path)
    assert not relative.is_absolute() and ".." not in relative.parts
    file = root / relative
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_bytes(data)
    file.chmod(0o755 if mode == "100755" else 0o644)
    git("add", "-f", "--", str(file))

# Preserve the Community root key as byte-for-byte identical.
Path(KEYS).write_bytes(git("show", ROOT_OURS + ":" + KEYS))
git("add", "--", KEYS)

# Drawing dependencies are recorded by exact gitlinks; the updater is now
# vendored locally. No floating branch configuration is allowed.
gitmodules = git("show", ":2:.gitmodules").decode()
assert "branch =" not in gitmodules and "snow-updater" not in gitmodules
gitmodules += (
    '[submodule "snow-draw-engine"]\n'
    '\tpath = snow-draw-engine\n'
    '\turl = https://github.com/mg-chao/snow-draw-engine.git\n'
    '[submodule "snow_draw_qt"]\n'
    '\tpath = snow_draw_qt\n'
    '\turl = https://github.com/mg-chao/snow_draw_qt.git\n'
)
Path(".gitmodules").write_text(gitmodules, encoding="utf-8")
git("add", "--", ".gitmodules")
for path, sha in (
    ("snow-draw-engine", "42bc08f7e5b1b1309dc2673241cbe7f9b092c331"),
    ("snow_draw_qt", "4c9758f9b352ff6da7bb5a276ffb6b8a560447c6"),
):
    assert git("ls-files", "--stage", "--", path).decode().strip() == f"160000 {sha} 0\t{path}"

print("Resolved updater migration in index; independent source and trust preserved; tests pending.")

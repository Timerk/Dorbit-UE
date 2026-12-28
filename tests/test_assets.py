"""Integration checks with disposable Git repositories and no remote uploads."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CHECK = ROOT / "tools/check_assets.py"


def pointer(key, size):
    return (f"version https://git-lfs.github.com/spec/v1\noid sha256:{key * (64 // len(key))}\n"
            f"size {size}\n").encode()


class AssetTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.git("init", "--quiet", "-b", "main")
        self.git("config", "user.name", "Test Fixture")
        self.git("config", "user.email", "fixture@example.invalid")
        self.git("config", "commit.gpgSign", "false")
        self.git("config", "core.autocrlf", "false")
        self.git("config", "core.hooksPath", ".unused-hooks")
        self.commit()
        self.base = self.git("rev-parse", "HEAD").decode().strip()

    def git(self, *args):
        return subprocess.check_output(["git", *args], cwd=self.root)

    def commit(self):
        self.git("commit", "-q", "--allow-empty", "-m", "test fixture")

    def stage(self, name, data):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        self.git("add", "-f", "--", name)
        return path

    def check(self, *failures):
        result = subprocess.run([sys.executable, CHECK, "--base", self.base],
                                cwd=self.root, capture_output=True, text=True)
        output = result.stdout + result.stderr
        self.assertEqual(result.returncode, int(bool(failures)), output)
        for failure in failures:
            self.assertIn(failure, output)
        return output

    def test_force_added_sources_samples_and_outputs(self):
        shutil.copy(ROOT / ".gitignore", self.root)
        names = ("Content/Trial/a.uasset", "build/ue59/file.txt", "Art/demo.txt",
                 "ship.BLEND2", "Model.gltf", "Plugins/X/Saved/state",
                 "Game/Content/StarterContent/Example.uasset", "build.zip", "demo.png")
        for name in names:
            self.stage(name, pointer("a", 1) if name.endswith(".uasset") else b"text")
        self.stage("Source/unknown.bin", b"\x00")
        self.check(*names, "unknown.bin")

    def test_index_not_worktree_and_limits(self):
        self.stage("Build/Windows/Resource.rc", b"resource")
        self.stage("docs/test.webp", b"x" * 500_000)
        self.stage("Source/Test.cpp", b"x" * 1_000_000).write_bytes(b"\0")
        self.check()
        self.stage("docs/large.jpg", b"x" * 500_001)
        self.stage("large.txt", b"y" * 1_000_001)
        self.stage("Content/raw.umap", b"not a pointer")
        self.stage("Content/huge.uasset", pointer("a", 50_000_001))
        self.stage("Other/place.uasset", pointer("b", 1))
        self.stage("art.md", pointer("c", 1))
        self.check("large.jpg", "large.txt", "raw.umap", "huge.uasset", "place.uasset", "art.md")

    def test_replacements_deletions_and_renames(self):
        self.stage("Content/map.umap", pointer("a", 50_000_000))
        self.commit()
        self.base = self.git("rev-parse", "HEAD").decode().strip()
        self.git("mv", "Content/map.umap", "Content/old.umap")
        self.assertIn("New LFS data: 0 /", self.check())
        self.stage("Content/old.umap", pointer("b", 50_000_000))
        self.commit()
        self.git("rm", "Content/old.umap")
        self.stage("Content/New.umap", pointer("c", 50_000_000))
        self.stage("Plugins/X/Content/duplicate.umap", pointer("c", 50_000_000))
        self.assertIn("LFS history: 150,000,000 /", self.check())
        self.stage("Content/tiny.uasset", pointer("d", 1))
        self.check("New LFS data over budget")

    def test_aggregate_budgets(self):
        for i in range(11):
            self.stage(f"docs/{i}.png", bytes([i]) * 500_000)
        self.check("Documentation images over budget", "New Git data over budget")

    def test_history_budget_survives_deletion(self):
        directory = self.root / "Content"
        directory.mkdir()
        for i in range(40):
            (directory / f"{i}.uasset").write_bytes(pointer(f"{i:02x}", 50_000_000))
        self.git("add", "Content")
        self.commit()
        self.base = self.git("rev-parse", "HEAD").decode().strip()
        self.git("rm", "-r", "Content")
        self.stage("Content/next.uasset", pointer("f", 1))
        self.check("LFS history over budget")

    def test_real_filters_and_ignores(self):
        for name in (".gitignore", ".gitattributes"):
            shutil.copy(ROOT / name, self.root)
        self.git("lfs", "install", "--local", "--skip-repo")
        for path in ("Content/m.umap", "Plugins/X/Content/Test.UASSET",
                     "Game/Content/shader.ubulk", "Content/file.upayload"):
            self.stage(path, b"\x00raw package")
            self.assertTrue(self.git("show", ":" + path).startswith(b"version https://git-lfs"))
        for path in ("docs/example.png", "Game/Build/Windows/app.rc", "Dorbit.uproject"):
            ignored = subprocess.run(["git", "check-ignore", "-q", "--", path], cwd=self.root)
            self.assertEqual(ignored.returncode, 1, path)
        self.assertEqual(self.git("check-ignore", "Plugins/X/Intermediate/tmp", "Game/Saved/a",
                                  "ship.fbx").splitlines(),
                         [b"Plugins/X/Intermediate/tmp", b"Game/Saved/a", b"ship.fbx"])
        self.check()


if __name__ == "__main__":
    unittest.main()

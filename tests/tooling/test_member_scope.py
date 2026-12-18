import importlib.util
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("scope", ROOT / "tools/check_member_scope.py")
scope = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(scope)


class RulesTests(unittest.TestCase):
    def test_each_member_is_limited_to_own_tree(self):
        for member, prefix in scope.MEMBER_ROOTS.items():
            self.assertTrue(scope.path_allowed(member, prefix + "src/service.cpp"))
            self.assertFalse(scope.path_allowed(member, "include/sgm/contracts.hpp"))
            for other, other_prefix in scope.MEMBER_ROOTS.items():
                if other != member:
                    self.assertFalse(scope.path_allowed(member, other_prefix + "src/service.cpp"))

    def test_integration_is_not_permission_to_rewrite_peers(self):
        self.assertTrue(scope.path_allowed("INTEGRATION", "cmake/SGMWorkspace.cmake"))
        self.assertTrue(scope.path_allowed("INTEGRATION", "workspaces/b_academic/TASKS.md"))
        self.assertTrue(scope.path_allowed("INTEGRATION", "workspaces/c_analytics/include/sgm/analysis/module.hpp"))
        self.assertFalse(scope.path_allowed("INTEGRATION", "workspaces/b_academic/src/grades.cpp"))
        self.assertFalse(scope.path_allowed("INTEGRATION", "workspaces/c_analytics/tests/stats.cpp"))

    def test_generated_and_runtime_files_are_blocked(self):
        for name in ("runtime/state.txt", "build/output.txt", "src/test.exe",
                     "src/generated.a", "src/audit.log", "__pycache__/x.pyc"):
            self.assertFalse(scope.path_allowed("B", "workspaces/b_academic/" + name))

    def test_traversal_and_prefix_tricks_are_blocked(self):
        for name in ("/workspaces/b_academic/x", "workspaces/b_academic/../a_foundation/x",
                     "workspaces/b_academic_extra/x", "workspaces\\b_academic\\x"):
            self.assertFalse(scope.path_allowed("B", name))

    def test_branch_role_is_explicit(self):
        self.assertEqual(scope.infer_member("work/b/grade-import"), "B")
        self.assertEqual(scope.infer_member("integration/build"), "INTEGRATION")
        for branch in ("main", "feature/foundation", "work/a/", "work/a/../b", "integration/a b"):
            with self.assertRaises(ValueError):
                scope.infer_member(branch)


class GitCollectionTests(unittest.TestCase):
    def setUp(self):
        temp_root = (ROOT / ".cache" / "scope-tests").resolve()
        temp_root.mkdir(parents=True, exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(dir=str(temp_root))
        self.repo = Path(self.temp.name).resolve()
        self.repo.relative_to(temp_root)  # 清理前确认临时仓库仍在本次测试目录内。
        self.addCleanup(self.temp.cleanup)
        self.git("init", "-q")
        self.write("README.md", "baseline\n")
        self.write("workspaces/b_academic/src/original.cpp", "int original = 1;\n")
        self.git("add", ".")
        self.git("commit", "-qm", "baseline")
        self.base = self.git("rev-parse", "HEAD").strip()

    def git(self, *args):
        result = subprocess.run(["git", "-c", "user.name=ScopeTest", "-c",
                                 "user.email=scope-test@example.invalid", "-c",
                                 "core.autocrlf=false", *args], cwd=str(self.repo),
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError(result.stderr.decode("utf-8", "replace"))
        return result.stdout.decode("utf-8")

    def write(self, name, content):
        path = self.repo / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")

    def test_collects_staged_unstaged_and_untracked_paths(self):
        self.write("README.md", "edited\n")
        self.write("workspaces/a_foundation/src/staged.cpp", "int a;\n")
        self.git("add", "workspaces/a_foundation/src/staged.cpp")
        self.write("workspaces/b_academic/src/with space 中文.cpp", "int b;\n")
        self.assertEqual(scope.collect_paths(self.repo), {
            "README.md", "workspaces/a_foundation/src/staged.cpp",
            "workspaces/b_academic/src/with space 中文.cpp"})
    # 跨工作区重命名要同时检查原路径和新路径。
    def test_cross_member_rename_checks_old_and_new_paths(self):
        target = self.repo / "workspaces/c_analytics/src/moved.cpp"
        target.parent.mkdir(parents=True)
        self.git("mv", "workspaces/b_academic/src/original.cpp", "workspaces/c_analytics/src/moved.cpp")
        paths = scope.collect_paths(self.repo)
        self.assertEqual(paths, {"workspaces/b_academic/src/original.cpp", "workspaces/c_analytics/src/moved.cpp"})
        self.assertTrue(any(not scope.path_allowed("B", p) for p in paths))
        self.assertTrue(any(not scope.path_allowed("C", p) for p in paths))

    def test_base_range_still_checks_new_local_edits(self):
        self.write("workspaces/b_academic/src/new.cpp", "int b;\n")
        self.git("add", ".")
        self.git("commit", "-qm", "member work")
        self.write("workspaces/a_foundation/src/local.cpp", "int a;\n")
        self.assertEqual(scope.collect_paths(self.repo, self.base), {
            "workspaces/b_academic/src/new.cpp", "workspaces/a_foundation/src/local.cpp"})

    def test_deletions_are_checked(self):
        (self.repo / "README.md").unlink()
        self.assertIn("README.md", scope.collect_paths(self.repo))

    def test_invalid_base_fails_instead_of_skipping_range(self):
        with self.assertRaises(RuntimeError):
            scope.collect_paths(self.repo, "missing-base")
        with self.assertRaises(ValueError):
            scope.collect_paths(self.repo, "--all")


if __name__ == "__main__":
    unittest.main()

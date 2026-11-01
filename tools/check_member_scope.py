"""Read-only Git scope check; Python 3 standard library only."""
import argparse
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys

MEMBER_ROOTS = {
    "A": "workspaces/a_foundation/",
    "B": "workspaces/b_academic/",
    "C": "workspaces/c_analytics/",
}
SHARED_FILES = {"AGENTS.md", "README.md", "CMakeLists.txt", ".gitignore", ".gitattributes"}
SHARED_PREFIXES = ("include/", "cmake/", "tools/", "tests/", "docs/", ".github/", "data/examples/")
MODULE_METADATA = {"AGENTS.md", "TASKS.md", "CMakeLists.txt", "src/.gitkeep",
                   "tests/.gitkeep", "docs/.gitkeep"}
PUBLIC_ENTRIES = {"B": "include/sgm/academic/module.hpp",
                  "C": "include/sgm/analysis/module.hpp"}


def infer_member(branch):
    match = re.fullmatch(r"work/([abc])/(.+)", branch)
    role = match.group(1).upper() if match else None
    topic = match.group(2) if match else ""
    if branch.startswith("integration/"):
        role, topic = "INTEGRATION", branch[len("integration/"):]
    if (not role or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._/-]*", topic)
            or any(p in ("", ".", "..") for p in topic.split("/"))):
        raise ValueError("Use work/a/<topic>, work/b/<topic>, work/c/<topic>, or integration/<topic>.")
    return role


def path_allowed(member, path):
    parts = PurePosixPath(path).parts
    if (not parts or path.startswith("/") or "\\" in path
            or any(p in (".", "..", ".git") for p in parts)):
        return False
    if any(p in ("build", "Build", "runtime", ".cache", "__pycache__")
           or p.startswith("build-") for p in parts):
        return False
    if PurePosixPath(path).suffix.lower() in (
            ".exe", ".dll", ".o", ".obj", ".pyc", ".pdb", ".a", ".lib",
            ".so", ".dylib", ".out", ".gch", ".pch", ".tmp", ".bak", ".log"):
        return False
    if member in MEMBER_ROOTS:
        return path.startswith(MEMBER_ROOTS[member])
    if member != "INTEGRATION":
        return False
    if path in SHARED_FILES or path.startswith(SHARED_PREFIXES):
        return True
    if path.startswith(MEMBER_ROOTS["A"]):
        return True
    # Integration may coordinate public entry contracts and workspace metadata,
    # never edit B/C private implementation or behavior tests.
    for role in ("B", "C"):
        prefix = MEMBER_ROOTS[role]
        if path.startswith(prefix):
            relative = path[len(prefix):]
            return relative in MODULE_METADATA or relative == PUBLIC_ENTRIES[role]
    return False


def git_output(repo, *args):
    result = subprocess.run(["git", *args], cwd=str(repo), stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE)
    if result.returncode:
        raise RuntimeError(result.stderr.decode("utf-8", "replace").strip())
    return result.stdout.decode("utf-8", "surrogateescape")


def parse_name_status(raw):
    tokens = raw.split("\0")
    paths, index = set(), 0
    while index < len(tokens) and tokens[index]:
        status = tokens[index]
        index += 1
        count = 2 if status[0] in ("R", "C") else 1
        if index + count > len(tokens) or any(not p for p in tokens[index:index + count]):
            raise ValueError("Invalid NUL-separated Git diff output.")
        paths.update(tokens[index:index + count])
        index += count
    return paths


def collect_paths(repo, base=None):
    paths = set()
    if base:
        if base.startswith("-") or any(c in base for c in "\r\n\0"):
            raise ValueError("Invalid base revision.")
        ancestor = git_output(repo, "merge-base", base, "HEAD").strip()
        paths.update(parse_name_status(git_output(
            repo, "diff", "--name-status", "-z", "--find-renames", ancestor, "HEAD")))
    for extra in (("--cached",), ()):
        paths.update(parse_name_status(git_output(
            repo, "diff", "--name-status", "-z", "--find-renames", *extra)))
    paths.update(p for p in git_output(repo, "ls-files", "--others", "--exclude-standard", "-z").split("\0") if p)
    return paths


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    roles = parser.add_mutually_exclusive_group(required=True)
    roles.add_argument("--member", type=str.upper, choices=["A", "B", "C", "INTEGRATION"])
    roles.add_argument("--branch", help="Infer role from the PR source branch.")
    parser.add_argument("--base", help="Compare committed changes from the merge-base, plus all local edits.")
    args = parser.parse_args(argv)
    try:
        member = args.member or infer_member(args.branch)
        repo = Path(__file__).resolve().parents[1]
        paths = collect_paths(repo, args.base)
        blocked = sorted(p for p in paths if not path_allowed(member, p))
    except (OSError, RuntimeError, ValueError) as error:
        print("Scope check could not run: " + str(error), file=sys.stderr)
        return 2
    if blocked:
        print("Out-of-scope paths for " + member + ":", file=sys.stderr)
        for path in blocked:
            print("  " + path, file=sys.stderr)
        return 1
    print("Scope check passed for {} ({} changed paths).".format(member, len(paths)))
    return 0


if __name__ == "__main__":
    sys.exit(main())

"""Compute stable versions from mainline history, starting at 0.2.0."""
from pathlib import Path
import os
import re
import subprocess


def is_fix(message):
    title, _, body = message.partition("\n")
    # GitHub's default merge commit puts the PR title in the first body line.
    if title.startswith("Merge pull request #") and body.strip():
        title = body.strip().splitlines()[0]
    return bool(re.match(r"^(?:fix(?:es|ed)?|bugfix|hotfix)(?:\([^)]*\))?(?:[:\s]|$)",
                         title.strip(), re.IGNORECASE))


def release_version():
    def git(*args):
        return subprocess.check_output(["git", *args], cwd=Path(__file__).resolve().parents[1],
                                       text=True).strip()

    if git("rev-parse", "--is-shallow-repository") != "false":
        raise RuntimeError("Release numbering requires full Git history")
    # First-parent history counts a merged PR once, regardless of branch length.
    history = git("log", "--first-parent", "--no-patch", "--format=%H",
                  "--", "eng/release_version.py").splitlines()
    if not history:
        raise RuntimeError("Missing release numbering baseline")
    messages = git("log", "--first-parent", "--reverse", "-z", "--format=%B",
                   history[-1] + "..HEAD").rstrip("\0").split("\0")
    # A PR check builds a synthetic merge. Published versions only use Git.
    if os.environ.get("DND_PR_TITLE") and messages[-1]:
        messages[-1] = os.environ["DND_PR_TITLE"]
    minor, patch = 2, 0
    for message in messages:
        if not message:
            continue
        if is_fix(message):
            patch += 1
        else:
            minor, patch = minor + 1, 0
    return f"0.{minor}.{patch}"


if __name__ == "__main__":
    print(release_version())

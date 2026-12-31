"""One stable minor per mainline commit, starting with the merge adding this file."""
from pathlib import Path
import subprocess


def release_version():
    def git(*args):
        return subprocess.check_output(["git", *args], cwd=Path(__file__).resolve().parents[1],
                                       text=True).strip()

    if git("rev-parse", "--is-shallow-repository") != "false":
        raise RuntimeError("Release numbering requires full Git history")
    # First-parent history counts a merged PR once, regardless of branch length.
    history = git("log", "--first-parent", "--diff-merges=first-parent", "--format=%H",
                  "--", "eng/release_version.py").splitlines()
    if not history:
        raise RuntimeError("Missing release numbering baseline")
    distance = int(git("rev-list", "--first-parent", "--count", history[-1] + "..HEAD"))
    return f"0.{2 + distance}.0"


if __name__ == "__main__":
    print(release_version())

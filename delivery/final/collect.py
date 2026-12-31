#!/usr/bin/env python3
"""Materialize the pinned Actions ZIPs and licence files with GitHub CLI."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

from build_package import HERE, PREFIX, require, safe, sha, notices

RUNS = (52979335393, 52979335428)


# Resolve the GitHub CLI through PATHEXT: on Windows subprocess does not
# search PATHEXT for a bare "gh" (a gh.bat launcher is otherwise invisible).
GH = shutil.which("gh") or "gh"


def get(root, path):
    return subprocess.check_output([GH, "api", f"repos/{root}/{path}"])


def collect(dest):
    pins = json.loads((HERE / "notices.json").read_bytes())
    repo, commit = pins["repository"], pins["source_sha"]
    evidence = {"source_sha": commit, "repository": repo, "runs": [], "artifacts": {},
                "status": "ALPHA_HARDWARE_PENDING", "target": "KONKR Pocket Advance"}
    for index in RUNS:
        run = json.loads(get(repo, f"actions/runs/{index}"))
        require(run["head_sha"] == commit and run["id"] == index and run["status"] == "completed" and
                run["conclusion"] == "success", f"run {index} not successful for {commit}")
        evidence["runs"].append({k: run[k] for k in ("id", "name", "head_sha", "html_url", "conclusion")})
    data = json.loads(get(repo, f"actions/runs/{RUNS[0]}/artifacts?per_page=100"))
    for key, prefix in PREFIX.items():
        matches = [a for a in data["artifacts"] if a["name"].startswith(prefix)]
        require(len(matches) == 1, prefix)
        a = matches[0]
        require(not a["expired"] and a["workflow_run"]["head_sha"] == commit and
                a["workflow_run"]["id"] == RUNS[0] and a["digest"].startswith("sha256:"), prefix)
        buf = get(repo, f"actions/artifacts/{a['id']}/zip")
        require(a["digest"] == "sha256:" + sha(buf) and a["size_in_bytes"] == len(buf), a["name"])
        (dest / (key + ".zip")).write_bytes(buf)
        evidence["artifacts"][key] = dict(id=a["id"], name=a["name"], bytes=len(buf), sha256=sha(buf),
                                           head_sha=commit, run_id=RUNS[0])
    for item in pins["files"]:
        path = dest / "notices" / safe(item["name"])
        path.parent.mkdir(parents=True, exist_ok=True)
        args = [GH, "api", "-H", "Accept: application/vnd.github.raw+json",
                f"repos/{item['repository_full_name']}/contents/{item['path']}?ref={item['ref']}"]
        buf = subprocess.check_output(args)
        header = f"blob {len(buf)}\0".encode()
        require(hashlib.sha1(header + buf).hexdigest() == item["sha"], item["name"])
        path.write_bytes(buf)
    notices(dest / "notices", pins)
    (dest / "build.json").write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new directory for verified inputs")
    path = parser.parse_args().output.resolve()
    require(not path.exists(), "use a new input directory")
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
        stage = Path(tmp) / "inputs"
        stage.mkdir()
        collect(stage)
        stage.rename(path)

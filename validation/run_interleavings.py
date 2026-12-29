"""Replay the forced schedules and check three deliberate regressions in temporary copies."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
SRC = HERE.parent / "src"


def apply_patch(tree, name):
    subprocess.run(["patch", "--batch", "--fuzz=0", "-p1", "-i", HERE / (name + ".patch")],
                   cwd=tree, check=True)


def patched_copy(work, name):
    tree = work / name
    shutil.copytree(SRC / "library", tree / "library")
    shutil.copytree(SRC / "test", tree / "test")
    apply_patch(tree, name)
    return tree


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("include", type=Path, help="root of the pinned buildingcpp/include checkout")
    args = parser.parse_args()
    headers = args.include.resolve() / "src"
    if not (headers / "include/synchronization_mode.h").is_file():
        parser.error("expected src/include/synchronization_mode.h under the include checkout")

    compiler = os.environ.get("CXX", "c++")
    subprocess.run([compiler, "--version"], check=True)
    common = [compiler, "-std=c++20", "-pthread", "-Wall", "-I.", "-I", headers]
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        tree = patched_copy(work, "pauses")
        for flags in (["-O2"], ["-O1", "-g", "-fno-omit-frame-pointer", "-fsanitize=address,undefined"],
                      ["-O1", "-g", "-fno-omit-frame-pointer", "-fsanitize=thread"]):
            print("Forced schedules", *flags, flush=True)
            subprocess.run([*common, *flags, HERE / "interleavings.cpp", "-o", "check"],
                           cwd=tree, check=True)
            subprocess.run(["./check"], cwd=tree, check=True, timeout=60,
                           env=dict(os.environ, UBSAN_OPTIONS="halt_on_error=1", TSAN_OPTIONS="halt_on_error=1"))

        apply_patch(tree, "delayed_wake")
        mutations = patched_copy(work, "mutations")
        for directory, sources, expected in [
            (tree, [HERE / "interleavings.cpp"],
             "[fail] waiter did not select before the publisher resumed"),
            (mutations, ["test/signal_tree/blocking_signal_set_test.cpp", "library/work_contract/work_contract_this.cpp"],
             "[fail] the retry must choose a live leaf and discard the failed attempt's hint state"),
            (mutations, ["test/generation_test.cpp", "library/work_contract/work_contract_this.cpp"],
             "FAIL: the slot stays occupied during the release handler"),
        ]:
            print("Deliberate regression", Path(sources[0]).name, flush=True)
            subprocess.run([*common, "-O2", *sources, "-o", "mutant"], cwd=directory, check=True)
            result = subprocess.run(["./mutant"], cwd=directory, timeout=60, text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            print(result.stdout, end="")
            failures = [line.strip() for line in result.stdout.splitlines()
                        if line.strip().startswith(("[fail]", "FAIL:"))]
            if result.returncode != 1 or failures != [expected]:
                raise SystemExit(f"Unexpected result from {sources[0]} (exit {result.returncode})")
            print("PASS detected the expected regression (exit 1)", flush=True)


if __name__ == "__main__":
    main()

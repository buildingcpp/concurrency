"""Replay the forced schedules and check two deliberate regressions in temporary copies."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
SRC = HERE.parent / "src"


def patched_copy(work, name):
    tree = work / name
    shutil.copytree(SRC / "library", tree / "library")
    shutil.copytree(SRC / "test", tree / "test")
    subprocess.run(["patch", "--batch", "--fuzz=0", "-p1", "-i", HERE / (name + ".patch")],
                   cwd=tree, check=True)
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

        tree = patched_copy(work, "mutations")
        for source, expected in [
            ("test/signal_tree/blocking_signal_set_test.cpp",
             "[fail] the retry must choose a live leaf and discard the failed attempt's hint state"),
            ("test/generation_test.cpp", "FAIL: the slot stays occupied during the release handler"),
        ]:
            print("Deliberate regression", source, flush=True)
            subprocess.run([*common, "-O2", source, "library/work_contract/work_contract_this.cpp",
                            "-o", "mutant"], cwd=tree, check=True)
            result = subprocess.run(["./mutant"], cwd=tree, timeout=60, text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            print(result.stdout, end="")
            failures = [line.strip() for line in result.stdout.splitlines()
                        if line.strip().startswith(("[fail]", "FAIL:"))]
            if result.returncode != 1 or failures != [expected]:
                raise SystemExit(f"Unexpected result from {source} (exit {result.returncode})")
            print("PASS detected the expected regression (exit 1)", flush=True)


if __name__ == "__main__":
    main()

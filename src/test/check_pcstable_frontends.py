"""Run the parameter error checks against a built CLI and/or Python extension."""

import argparse
from pathlib import Path
import subprocess
import sys


def check_cli(binary):
    cases = [
        (["-g", "0"], "group_size must be a positive integer (got 0)"),
        (["-t", "-2"], "num_threads must be a positive integer (got -2)"),
        (["-g", "2.5"], "Invalid group_size (-g)"),
        (["-t"], "Invalid num_threads (-t)"),
    ]
    for options, diagnostic in cases:
        result = subprocess.run([str(binary.resolve()), *options], capture_output=True, text=True, timeout=15)
        assert result.returncode == 1, result
        assert diagnostic in result.stderr, result
        assert "Finish loading" not in result.stdout, result
    print(f"CLI rejected {len(cases)} invalid parameter sets before learning")


def check_python(module_dir):
    sys.path.insert(0, str(module_dir.resolve()))
    import cmake_example as fastpgm

    alarm = Path(__file__).resolve().parents[2] / "dataset" / "alarm"
    missing = str(alarm / "missing-pcstable-parameter-test.csv")
    cases = [(1, 0, "group_size"), (-2, 1, "num_threads")]
    for threads, group, parameter in cases:
        try:
            fastpgm.BNSL_PCStable(0, threads, group, 0.05, "", missing, False)
        except ValueError as error:
            assert f"{parameter} must be a positive integer" in str(error), error
        else:
            raise AssertionError(f"Expected ValueError for {parameter}")

    fastpgm.BNSL_PCStable(1, 1, 1, 0.05, str(alarm / "alarm.bif"),
                         str(alarm / "alarm_s5000"), False)
    print(f"Python caught {len(cases)} ValueErrors and completed ALARM in the same process")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path)
    parser.add_argument("--python-module-dir", type=Path)
    args = parser.parse_args()
    if not (args.cli or args.python_module_dir):
        parser.error("provide --cli and/or --python-module-dir")
    if args.cli:
        check_cli(args.cli)
    if args.python_module_dir:
        check_python(args.python_module_dir)

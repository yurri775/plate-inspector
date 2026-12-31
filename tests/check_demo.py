"""Test the public batch command with marked and malformed frames."""

import subprocess
import sys
import tempfile
from pathlib import Path


def main(executable, root):
    sys.path.insert(0, str(root / "tools"))
    from generate_demo import generate
    from score import load_rows, score

    with tempfile.TemporaryDirectory() as temporary:
        demo = Path(temporary)
        generate(demo)
        report = demo / "report.csv"
        for split, count, affected in (("calibration", 30, 20), ("test", 100, 66)):
            command = [executable, "--input", demo / split, "--output", report]
            subprocess.run(command, check=True)
            rows = load_rows(report)
            metrics = score(load_rows(demo / f"{split}_labels.csv"), rows)
            if metrics["correct_decisions"] != count or metrics["correct_defect_or_glare_positions"] != affected:
                raise AssertionError(metrics)

        (demo / "test" / "bad.pgm").write_bytes(b"P5\n240 160\n255\n\x00")
        subprocess.run(command, check=True)
        rows = load_rows(report)
        if len(rows) != 101 or rows["bad.pgm"]["reason"] != "unreadable_image" or rows["bad.pgm"]["decision"] != "REVIEW":
            raise AssertionError("an unreadable frame must be routed to review")

        empty = demo / "empty"
        empty.mkdir()
        result = subprocess.run([executable, "--input", empty, "--output", report], capture_output=True)
        if result.returncode == 0:
            raise AssertionError("an empty input batch must fail")


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))

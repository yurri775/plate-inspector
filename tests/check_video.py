"""Test equivalence, queue overflow and truncated videos through the CLI."""

import subprocess
import sys
import tempfile
from pathlib import Path


def main(executable, root):
    sys.path.insert(0, str(root / "tools"))
    from generate_demo import generate
    from make_video import make_video
    from video_metrics import read_frames, summarise

    with tempfile.TemporaryDirectory() as temporary:
        demo = Path(temporary)
        generate(demo)
        video = demo / "input.y4m"
        manifest = make_video(demo / "test", demo / "test_labels.csv", video)
        report = demo / "report.csv"
        command = [executable, "video", "--input", video, "--output", report]
        subprocess.run(command, check=True, timeout=40)
        baseline = read_frames(report)
        subprocess.run([*command, "--workers", "2", "--queue", "3"], check=True, timeout=40)
        parallel = read_frames(report)
        fields = ("frame", "decision", "reason", "visible_holes")
        for rows in (baseline, parallel):
            if len(rows) != 100 or any(row["status"] != "processed" for row in rows):
                raise AssertionError("blocking mode must process every frame")
        if any(any(a[key] != b[key] for key in fields) for a, b in zip(baseline, parallel)):
            raise AssertionError("sequential and parallel decisions differ")
        if summarise(manifest, report)["incorrect_processed_decisions"]:
            raise AssertionError("the video decisions disagree with the fixture labels")

        make_video(demo / "test", demo / "test_labels.csv", video, fps=250, limit=20)
        subprocess.run([*command, "--workers", "1", "--queue", "1", "--overflow", "drop",
                        "--pace", "realtime", "--simulate-work-ms", "120"], check=True, timeout=30)
        metrics = summarise(manifest, report)
        if not 0 < metrics["dropped_frames"] < 20 or metrics["incorrect_processed_decisions"]:
            raise AssertionError(f"overload should drop some frames and preserve remaining verdicts: {metrics}")

        video.write_bytes(video.read_bytes()[:-100])
        report.unlink()
        failed = subprocess.run([*command, "--workers", "2"], capture_output=True, timeout=30)
        if failed.returncode == 0 or report.exists() or b"truncated Y4M frame" not in failed.stderr:
            raise AssertionError("a truncated video must fail without creating a partial report")


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))

"""Reproduce the sequential, two-worker and overload comparisons."""

import argparse
import json
import platform
import statistics
import subprocess
import tempfile
from pathlib import Path

from make_video import make_video
from video_metrics import summarise


def run(executable, video, manifest, report, options):
    command = [executable, "video", "--input", video, "--output", report, *options]
    subprocess.run(command, check=True, timeout=90)
    return summarise(manifest, report)


def benchmark(executable, demo, output, trials):
    output.mkdir(parents=True, exist_ok=True)
    workers = ["--workers", "2", "--queue", "4", "--overflow", "block"]
    modes = {"sequential": [], "two_workers_block": []}
    with tempfile.TemporaryDirectory() as temporary:
        work = Path(temporary)
        video = work / "batch.y4m"
        manifest = make_video(demo / "test", demo / "test_labels.csv", video, repeat=10)
        for trial in range(trials):
            # Alternate execution order to reduce systematic cache and warm-up bias.
            order = tuple(modes) if trial % 2 == 0 else tuple(reversed(modes))
            for mode in order:
                options = workers if mode == "two_workers_block" else []
                report = output / f"{mode}.csv" if trial == 0 else work / "report.csv"
                modes[mode].append(run(executable, video, manifest, report, options))

        video = work / "overload.y4m"
        manifest = make_video(demo / "test", demo / "test_labels.csv", video, fps=120)
        workload = ["--workers", "1", "--queue", "2", "--pace", "realtime",
                    "--simulate-work-ms", "20"]
        overload = {
            policy: run(executable, video, manifest, output / f"overload_{policy}.csv",
                        [*workload, "--overflow", policy])
            for policy in ("block", "drop")
        }

    statistical_fields = ("processed_fps", "p95_latency_us", "p95_processing_us",
                          "p95_admission_wait_us", "p95_queue_wait_us")
    summary = {
        "environment": platform.platform(),
        "batch": {
            "frames_per_trial": 1000,
            "trials_per_mode": trials,
            "pace": "max",
            "modes": {
                name: {
                    "median_over_trials": {
                        field: statistics.median(trial[field] for trial in runs)
                        for field in statistical_fields
                    },
                    "trials": runs,
                }
                for name, runs in modes.items()
            },
        },
        "overload": {
            "frames": 100,
            "target_fps": 120,
            "simulated_work_ms_per_frame": 20,
            "workers": 1,
            "queue_capacity": 2,
            "results": overload,
        },
    }
    (output / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(output / "summary.json")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inspect", required=True, type=Path)
    parser.add_argument("--demo", type=Path, default=Path("demo"))
    parser.add_argument("--output", type=Path, default=Path("benchmarks"))
    parser.add_argument("--trials", type=int, default=5)
    args = parser.parse_args()
    if args.trials < 1:
        parser.error("--trials must be positive")
    benchmark(args.inspect.resolve(), args.demo, args.output, args.trials)

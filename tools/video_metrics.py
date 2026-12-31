"""Summarise video correctness, throughput, queueing and dropped frames."""

import argparse
import csv
import json
import math
from pathlib import Path


def read_frames(path):
    with path.open(newline="", encoding="utf-8") as file:
        frames = list(csv.DictReader(file))
    for index, row in enumerate(frames, 1):
        if int(row["frame"]) != index:
            raise ValueError(f"{path}: missing, duplicate or unordered frame {index}")
    return frames


def p95(values):
    ordered = sorted(int(value) for value in values)
    return ordered[math.ceil(0.95 * len(ordered)) - 1] if ordered else None


def summarise(manifest, report):
    labels = read_frames(manifest)
    rows = read_frames(report)
    if not rows or len(labels) != len(rows):
        raise ValueError("manifest and report must describe the same nonempty stream")
    processed = []
    incorrect = 0
    for label, row in zip(labels, rows):
        if row["status"] == "processed":
            processed.append(row)
            incorrect += row["decision"] != label["expected"]
        elif row["status"] != "dropped":
            raise ValueError(f"unknown status for frame {row['frame']}")

    # Timestamps share one origin. This span includes inter-frame reads and pacing.
    span = max(int(row["finished_us"]) for row in rows) - int(rows[0]["arrival_us"])
    return {
        "input_frames": len(rows),
        "processed_frames": len(processed),
        "dropped_frames": len(rows) - len(processed),
        "incorrect_processed_decisions": incorrect,
        "processed_fps": round(len(processed) * 1_000_000 / span, 2) if span else None,
        "p95_latency_us": p95(row["latency_us"] for row in processed),
        "p95_admission_wait_us": p95(row["admission_wait_us"] for row in processed),
        "p95_queue_wait_us": p95(row["queue_wait_us"] for row in processed),
        "p95_processing_us": p95(row["processing_us"] for row in processed),
        "stream_span_us": span,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--report", required=True, type=Path)
    args = parser.parse_args()
    print(json.dumps(summarise(args.manifest, args.report), indent=2))

"""Compare inspection decisions with the fixture manifest."""

import argparse
import csv
import json
import math
from collections import Counter
from pathlib import Path

DECISIONS = ("PASS", "REJECT", "REVIEW")


def load_rows(path):
    with path.open(newline="", encoding="utf-8") as file:
        rows = list(csv.DictReader(file))
    indexed = {row["image"]: row for row in rows}
    if not indexed or len(indexed) != len(rows):
        raise ValueError(f"{path}: missing or duplicate image rows")
    return indexed


def score(labels, predictions):
    if labels.keys() != predictions.keys():
        raise ValueError("the manifest and report must contain the same images")
    matrix = Counter()
    correct_positions = 0
    for name, row in labels.items():
        expected = row["expected"]
        prediction = predictions[name]
        decision = prediction["decision"]
        if expected not in DECISIONS or decision not in DECISIONS:
            raise ValueError(f"unknown verdict for {name}")
        matrix[expected, decision] += 1
        position = row["affected_position"]
        if position and expected == decision and prediction["reason"].endswith("_at_" + position):
            correct_positions += 1
    elapsed = sorted(int(row["elapsed_us"]) for row in predictions.values())
    return {
        "images": len(labels),
        "correct_decisions": sum(matrix[label, label] for label in DECISIONS),
        "defects_accepted": matrix["REJECT", "PASS"],
        "good_parts_rejected": matrix["PASS", "REJECT"],
        "review_cases_resolved_without_review": matrix["REVIEW", "PASS"] + matrix["REVIEW", "REJECT"],
        "correct_defect_or_glare_positions": correct_positions,
        "p95_decode_and_inspect_us": elapsed[math.ceil(0.95 * len(elapsed)) - 1],
        "expected_to_actual": {
            expected: {actual: matrix[expected, actual] for actual in DECISIONS}
            for expected in DECISIONS
        },
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--labels", required=True, type=Path)
    parser.add_argument("--report", required=True, type=Path)
    args = parser.parse_args()
    print(json.dumps(score(load_rows(args.labels), load_rows(args.report)), indent=2))

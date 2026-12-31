"""Wrap the generated inspection frames in a monochrome YUV4MPEG2 video."""

import argparse
import csv
from pathlib import Path

PGM_HEADER = b"P5\n240 160\n255\n"
FRAME_BYTES = 240 * 160


def make_video(directory, labels, output, fps=30, repeat=1, limit=None):
    with labels.open(newline="", encoding="utf-8") as file:
        rows = list(csv.DictReader(file))[:limit]
    if not rows or fps < 1 or repeat < 1:
        raise ValueError("the clip requires frames, a positive frame rate and a positive repeat count")

    manifest = output.with_suffix(".csv")
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("wb") as clip, manifest.open("w", newline="", encoding="utf-8") as index:
        clip.write(f"YUV4MPEG2 W240 H160 F{fps}:1 Ip A1:1 Cmono\n".encode("ascii"))
        writer = csv.writer(index)
        writer.writerow(("frame", "image", "expected", "affected_position"))
        for number, row in enumerate(rows * repeat, 1):
            image = (directory / row["image"]).read_bytes()
            if not image.startswith(PGM_HEADER) or len(image) != len(PGM_HEADER) + FRAME_BYTES:
                raise ValueError(f"{row['image']}: expected a generated 240x160 PGM fixture")
            clip.write(b"FRAME\n")
            clip.write(image[len(PGM_HEADER):])
            writer.writerow((number, row["image"], row["expected"], row["affected_position"]))
    return manifest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--frames", type=Path, default=Path("demo/test"))
    parser.add_argument("--labels", type=Path, default=Path("demo/test_labels.csv"))
    parser.add_argument("--output", type=Path, default=Path("video/inspection.y4m"))
    parser.add_argument("--fps", type=int, default=30)
    parser.add_argument("--repeat", type=int, default=1)
    args = parser.parse_args()
    print(make_video(args.frames, args.labels, args.output, args.fps, args.repeat))

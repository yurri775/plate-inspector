"""Generate original grayscale fixtures and their labels without external data."""

import argparse
import csv
import random
from pathlib import Path

WIDTH, HEIGHT = 240, 160
POSITIONS = ((57, 47), (183, 47), (57, 113), (183, 113))
LABELS = ("PASS", "REJECT", "REVIEW")


def render(rng, decision, position, challenge):
    offset = 4 if challenge else 2
    dx, dy = (rng.randint(-offset, offset) for _ in range(2))
    radius = rng.randint(8, 11) if challenge else rng.randint(10, 11)
    metal = rng.randint(125, 195) if challenge else rng.randint(145, 180)
    shadow = rng.randint(13, 35)
    gradient = rng.uniform(-0.15, 0.15)
    noise = 8 if challenge else 4
    holes = [
        (x + dx, y + dy) for i, (x, y) in enumerate(POSITIONS)
        if decision != "REJECT" or i != position
    ]
    glare_x, glare_y = POSITIONS[position]
    glare_x += dx
    glare_y += dy

    frame = bytearray()
    for y in range(HEIGHT):
        for x in range(WIDTH):
            grain = rng.randint(-noise, noise)
            if not (21 + dx <= x < 219 + dx and 20 + dy <= y < 140 + dy):
                intensity = 54 + grain
            elif any((x - cx) ** 2 + (y - cy) ** 2 <= radius ** 2 for cx, cy in holes):
                intensity = shadow + grain
            else:
                intensity = round(metal + gradient * (x - WIDTH / 2)) + grain
            if decision == "REVIEW" and (x - glare_x) ** 2 + (y - glare_y) ** 2 <= 12 ** 2:
                intensity = 252 + grain // 4
            frame.append(max(0, min(255, intensity)))
    return frame


def generate(root):
    for split, counts, seed, challenge in (
        ("calibration", (10, 10, 10), 2026, False),
        ("test", (34, 33, 33), 2027, True),
    ):
        rng = random.Random(seed)
        directory = root / split
        directory.mkdir(parents=True, exist_ok=True)
        manifest = root / f"{split}_labels.csv"
        cases = [label for label, count in zip(LABELS, counts) for _ in range(count)]
        rng.shuffle(cases)
        with manifest.open("w", newline="", encoding="utf-8") as file:
            writer = csv.writer(file)
            writer.writerow(("image", "expected", "affected_position"))
            for index, decision in enumerate(cases, start=1):
                name = f"plate_{index:03d}.pgm"
                position = rng.randrange(len(POSITIONS))
                frame = render(rng, decision, position, challenge)
                (directory / name).write_bytes(f"P5\n{WIDTH} {HEIGHT}\n255\n".encode() + frame)
                writer.writerow((name, decision, "" if decision == "PASS" else position + 1))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=Path("demo"))
    generate(parser.parse_args().out)

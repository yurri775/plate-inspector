# Plate Inspector

A C++20 batch inspector for a fixed industrial camera fixture. It checks four calibrated hole positions and returns a decision with an explanation.

| Decision | Example |
|---|---|
| `PASS` | All four holes are visible. |
| `REJECT` | An inspectable position is missing its expected hole. |
| `REVIEW` | Glare, ambiguous contrast or an unreadable frame prevents a decision. |

Review takes priority when the system has incomplete information about the part. Positions are numbered from top left to bottom right.

## Run locally

The executable uses the C++ standard library. The fixture generator, scorer and CLI test use Python 3.8+ and its standard library. The commands below target Linux or WSL with a C++20 compiler and CMake 3.20+.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure

python3 tools/generate_demo.py --out demo
./build/inspect --input demo/test --output results.csv
python3 tools/score.py --labels demo/test_labels.csv --report results.csv
```

With GCC and Python already installed, you can build and run the test without CMake.

```bash
mkdir -p build
g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic src/main.cpp -o build/inspect
python3 tests/check_demo.py "$PWD/build/inspect" "$PWD"
```

## How it works

The inspector compares the average brightness at each calibrated hole centre with a ring around it. Strong negative contrast indicates a visible hole. Saturation or intermediate contrast routes the part to review. The inspector accepts 240 × 160 grayscale PGM frames and uses fixed positions for this fixture. It tolerates the small translations covered by the demo.

The generator writes 30 calibration frames and 100 test frames with separate seeds. The test frames have a wider range of lighting, noise, hole diameter and translation. Filenames contain no class information. Labels come from the generator's chosen case and position. The test invokes the executable on both batches and checks that a truncated image is routed to review and that an empty batch fails.

The CSV contains a decision, a reason, a visible-hole count and elapsed time per frame. The timing includes opening, decoding and inspecting the image. It excludes report writing and depends on the machine and cache state.

## Reference run

The [reference report](docs/batch-results.csv) comes from GCC on Kali WSL. The inspector matched the expected decisions on 100 of 100 generated test frames. It accepted 34 conforming pieces, rejected 33 pieces with a missing hole and sent 33 frames with glare for review. The affected position was correct in all 66 flagged frames. See the [score report](docs/batch-evaluation.json).

## Data provenance and scope

The demo images are original procedural fixtures. The masks, lighting and part positions represent a simplified station. The benchmark measures behaviour on that defined setup. Real cameras, arbitrary part models and video throughput need separate validation.

The [Open Stamped Parts Dataset paper](https://arxiv.org/abs/2403.10369) describes a related stamped-metal task. [VisA](https://registry.opendata.aws/visa/) is a candidate for a separate visual-anomaly experiment. Their images are outside this prototype.

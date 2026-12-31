# Plate Inspector

A C++20 image and video inspector for a fixed industrial camera fixture. It checks four calibrated hole positions and returns a decision with an explanation. The video runner can process frames sequentially or use a bounded queue and worker threads.

[Project status and milestones (FR)](PROJECT_STATUS.md) · [Changelog](CHANGELOG.md)

![Three generated test frames and the decisions reported by the executable](docs/inspection-preview.png)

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
g++ -std=c++20 -O2 -pthread -Wall -Wextra -Wpedantic src/main.cpp src/video.cpp -o build/inspect
python3 tests/check_demo.py "$PWD/build/inspect" "$PWD"
python3 tests/check_video.py "$PWD/build/inspect" "$PWD"
```

## Inspect video

The generator builds a 100-frame monochrome clip from the same labelled test fixtures as the image benchmark. The CLI accepts uncompressed 240 × 160 monochrome YUV4MPEG2.

```bash
python3 tools/make_video.py
./build/inspect video --input video/inspection.y4m --output sequential.csv
./build/inspect video --input video/inspection.y4m --output parallel.csv \
  --workers 2 --queue 4 --overflow block
python3 tools/video_metrics.py --manifest video/inspection.csv --report parallel.csv
```

- `--workers 0` runs sequentially. Positive values add that many consumers.
- `--overflow block` pauses intake when the queue is full. `--overflow drop` discards new frames until a slot opens. The report retains the frame number and a `queue_full` reason for each dropped frame.
- `--pace max` reads as quickly as the pipeline allows. `--pace realtime` uses the frame rate in the video header.
- `--simulate-work-ms` adds a deliberate delay per in-flight frame for overload experiments. The default is zero.

The report is sorted by source frame number. Latency starts when the reader offers a decoded frame and ends after inspection. It includes admission wait, queue wait and processing. The throughput calculation spans the first offered frame to the last completion or drop, including any intervening file reads and pacing. The processor bounds the number of frames waiting for a worker and accumulates one small report record per source frame.

The video test checks that sequential and parallel modes agree on the verdict, reason and hole count of every frame. It also checks that overflow drops frames with traceable IDs and that a truncated clip fails before writing a report.

## Reproduce the video benchmark

```bash
python3 tools/benchmark_video.py --inspect build/inspect
```

Batch mode compares sequential processing with two workers on the same 1,000-frame stream. The stream repeats the 100 synthetic test images ten times, and the script alternates execution order across five trials. The overload test offers 100 frames at 120 fps, adds an explicit 20 ms delay per processed frame and compares blocking with dropping new frames using one worker and two queue slots. The script writes `benchmarks/summary.json` and per-frame CSVs.

### Results verified in this release

The CLI tests passed in Kali WSL after a GCC build with warnings treated as errors.

| Test | Result |
|---|---|
| 100-frame sequential run | 100 processed, no drops. |
| Same stream with two workers, blocking queue | 100 processed, no drops. Decisions, reasons and counts matched the sequential run and all decisions matched the fixture labels. |
| Overload smoke test with one worker, one queue slot and an explicit delay | 20 offered, 2 processed, 18 dropped. Both processed decisions matched the fixture labels. |
| Truncated video | Error reported and no partial CSV written. |

GitHub Actions runs the benchmark on the GCC job and publishes the summary and CSVs as the `video-benchmark-gcc` artifact. The numbers describe that runner and the synthetic input. Compare modes inside the same run.

## How it works

The inspector compares the average brightness at each calibrated hole centre with a ring around it. Strong negative contrast indicates a visible hole. Saturation or intermediate contrast routes the part to review. The inspector accepts 240 × 160 grayscale PGM frames and uses fixed positions for this fixture. It tolerates the small translations covered by the demo.

The generator writes 30 calibration frames and 100 test frames with separate seeds. The test frames have a wider range of lighting, noise, hole diameter and translation. Filenames contain no class information. Labels come from the generator's chosen case and position. The test invokes the executable on both batches and checks that a truncated image is routed to review and that an empty batch fails.

The CSV contains a decision, a reason, a visible-hole count and elapsed time per frame. The timing includes opening, decoding and inspecting the image. It excludes report writing and depends on the machine and cache state.

## Reference run

The [reference report](docs/batch-results.csv) comes from GCC on Kali WSL. The inspector matched the expected decisions on 100 of 100 generated test frames. It accepted 34 conforming pieces, rejected 33 pieces with a missing hole and sent 33 frames with glare for review. The affected position was correct in all 66 flagged frames. See the [score report](docs/batch-evaluation.json).

## Data provenance and scope

The demo images are original procedural fixtures. The masks, lighting and part positions represent a simplified station. The benchmarks measure behaviour on that setup, including video scheduling under simulated overload. A real camera, lens, conveyor and encoder would require separate validation.

The [Open Stamped Parts Dataset paper](https://arxiv.org/abs/2403.10369) describes a related stamped-metal task. [VisA](https://registry.opendata.aws/visa/) is a candidate for a separate visual-anomaly experiment. Their images are outside this prototype.

# Changelog

## 0.2.0 — Video and bounded concurrency

- Added a monochrome Y4M input and optional playback at the clip frame rate.
- Added sequential processing and a worker pool with a bounded queue. A full queue can block intake or discard the newest frame.
- Added per-frame CSV reporting with source order, verdict, drop reason, admission wait, queue wait and latency.
- Added a reproducible video generator, an equivalence test, overload and truncated-video tests, and a benchmark run on the GCC CI job.
- Added a public preview and a project follow-up page.

## 0.1.0 — Still-image inspection

- Added fixed-position inspection for a four-hole plate, with pass, reject and review decisions.
- Added deterministic calibration and test fixtures, ground-truth manifests and a scorer.
- Verified 100 labelled test images, a truncated image and an empty input directory on Kali WSL.

# Contributing

Reports from other Broan, NuTone, Venmar and VanEE models are the most useful contribution. Please include:

- ERV model and wall screen model.
- The `BOOT |` lines from the first 3 minutes of logs, especially any "starting values that differed".
- A **Dump Proxy Register Cache** output.
- For new features, logs captured while you use the matching page on the wall screen.

Code changes: keep the pure-logic classes free of bus access so they stay testable on a PC, keep write
sequences identical to what the screen sends, add or update a test in `tests/cpp/` (run `sh tests/cpp/run_tests.sh`), and describe how you verified the change on real hardware.

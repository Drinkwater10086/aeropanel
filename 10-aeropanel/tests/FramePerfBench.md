# Frame replay benchmark

2027-01-01 · Ryzen 7 9700X, 16 logical processors · Windows 10.0.26300 · Zig 0.15.2, x86-windows-gnu, -Os.

Baseline: 59b492b (v4.2.5-preview.1 with the UI copy cleanup). Each process replays 12.8 million identical-format synthetic PresentMon CSV rows after initial fill. Three alternating baseline/optimized runs per stream count; medians below. Private commit is the process delta from before the first frame, not total application memory. CPU time measures the timed replay only.

| Streams | CPU ms old → new | Sparse commit KiB old → new | Initial full commit KiB old → new | Final commit KiB old → new |
| --- | --- | --- | --- | --- |
| 128 | 1656.250 → 1390.625 | 660 → 28 | 1732 → 1876 | 2272 → 1876 |
| 8 | 1140.625 → 1125.000 | 16 → 0 | 124 → 68 | 256 → 96 |

128-stream CPU time fell about 16%; the 8-stream difference is one CPU-time sampling step and is not a meaningful speed claim. Full initial growth can temporarily increase commit with 128 streams; sustained replay retained less. In all runs frame counts, FPS (239.999982) and display frame time (4.166667 ms) matched. The test does not measure live game, PresentMon, BoardVoltage, or whole-app power/memory.

From `10-aeropanel`, compile the benchmark using the same installed Zig compiler as `build.ps1`:

```powershell
zig c++ tests/FramePerfBench.cpp -o .build/FramePerfBench.exe -target x86-windows-gnu -Os -s -municode -fno-exceptions -fno-rtti -luser32 -lgdi32 -lpsapi -lshell32 -ldwmapi -lcomctl32 -lcomdlg32 -lole32 -luuid -ladvapi32
.build/FramePerfBench.exe 128 100000
.build/FramePerfBench.exe 8 1600000
```

Run against each source revision with the same benchmark source and flags. The six added regression checks cover wrap/growth/order, 512-frame retention, reuse after empty, time expiry, and cleanup when no collector remains. Windows main suite: 240 passed, 0 failed; process manager review tests: 0 failures. Preview build passed.

# HUD Plus for 6WB + NBTEVO

The [NBTEVO-CARPLAYHUD reference build](https://github.com/JasonPanJ/NBTEVO-CARPLAYHUD) is based on upstream [nbtevo-carplay-advanced **2.0.0-rc.1**](https://github.com/st1ng/nbtevo-carplay-advanced/tree/v2.0.0-rc.1). This hardware target requires a 6WB cluster, an NBT Evo head unit and a factory windshield HUD. [Field notes and firmware versions](https://github.com/JasonPanJ/NBTEVO-CARPLAYHUD/blob/main/docs/VALIDATION.md) describe one 2019 F36. Other configurations remain unverified.

This process addon example uses the existing CarPlay Advanced addon ABI and clusterhud client. It shows gear, drive mode and RPM while guidance is idle. It sends a 192 × 96 picture through the extended HUD MAP area, never directly to MOST. Turn guidance stays on the native drawing path. An earlier attempt at bitmap **navigation** repeatedly overlapped other HUD content in one F36 and is excluded.

## Try it on a host

Use local checkouts of [clusterhud-service 0.5.21](https://github.com/st1ng/clusterhud-service/tree/v0.5.21) and [HUD Plus 1.0.9](https://github.com/LeongKY/HUD-Plus/tree/v1.0.9). The latter supplies the unchanged MIT-licensed `src/mhud_data.h`, `src/sltypes.h` and `src/util.c`. No downloads, head unit, vehicle data or cross-compiler are needed during the test.

From the CarPlay Advanced checkout with Python 3 and a Clang-compatible host compiler, run

```sh
python3 examples/f36-hud-plus/check.py --cc clang \
  --clusterhud ../clusterhud-service --hud-plus ../HUD-Plus
```

On Windows use `python` and pass the path to LLVM-MinGW's host gcc wrapper with `--cc`. Test binaries and rendered frames stay in a temporary directory.

- `rev.c` reads the newest sample, checks family and picture geometry, defers to navigation, video and factory owners, and retries with fresh data after busy replies. A short polling adjustment follows the producer clock while active.
- `m1.h` draws the full tachometer, compact gear view or digital RPM view. Normal night and SPORT/SPORT+ share deep amber. ECO and shift indicators retain their own colors.
- `test_sampling.c` compares 100 polling phases at two producer intervals and tests wraparound. A shorter sample age only measures time to read the data. It gives no optical latency guarantee.
- `rev_host.c`, `test_resume.c`, `test_live.c` and `test_m1.c` exercise service loss, factory takeover, stale data, layout changes, color and 6WB encoding.

## Integration boundary

This directory is intentionally outside the normal addon build. It ships no plugin binary and changes no defaults. The stock host does not publish the required telemetry record. Without that record the worker waits. Copying this example into a stock installation will not enable the display.

The reference host publishes a timestamped `RevData` record about every 100 ms. It includes gear, RPM, drive mode and factory navigation status. The host also observes the idle handoff file and exposes menu settings 3 (enable), 4 (compact) and 5 (digital). A fresh record and compatible 6WB service are required. The tests inject these dependencies through the process addon interface. The separate [reference implementation](https://github.com/JasonPanJ/NBTEVO-CARPLAYHUD/tree/main) includes the host changes against RC1, clusterhud-side handling, an upgrade from the original RC1 HUD-only installation and [field measurements](https://github.com/JasonPanJ/NBTEVO-CARPLAYHUD/blob/H5/docs/VALIDATION.md).

During two likely factory warnings the reference service paused new guidance draws. Text acknowledgements arrived 2.76 and 3.12 seconds after release. Earlier pixels may still be visible during a warning. The transport trace alone cannot establish optical clearance or the visible gear and RPM latency.

Based on [HUD Plus](https://github.com/LeongKY/HUD-Plus) and the H5 native-arrow configuration. The HUD Plus renderer assets and library sources are external dependencies covered by their respective licenses.

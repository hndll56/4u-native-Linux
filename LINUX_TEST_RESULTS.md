# Linux Build & Automated Test Results

**Date:** 2026-12-28  
**Branch:** `parity` (`ee20767`)  
**Environment:** Arch Linux rolling, kernel `7.3.1-273-tkg-bore`, GCC `16.2.1`, Clang `23.1.7`, CMake `4.5.1`, Ninja `1.13.2`, Python `3.14.10`, SDL3 `3.4.22`, Intel N100 / Mesa `26.3.2-arch3.2`.

## Build Results
| Build Target / Command | Result | Notes |
|---|---|---|
| `cmake --build build-app --target mh4u-linux mh4u-linux-core-test mh4u-linux-test` (Release) | **PASS** | `17/17` steps, 0 errors |
| Debug build | **NOT RUN** | Existing `build-app/` configured as Release |
| Clean full rebuild (`rm -rf build-app`) | **NOT RUN** | Avoided wiping existing configured build cache during audit |
| `cmake --install build-app --prefix /tmp/mh4u-stage-install` | **PASS** | Verified earlier on `main`: binary, `.desktop`, SVG icon |

## Automated Test Suite
| Test ID | Command | Result | Evidence / Notes |
|---|---|---|---|
| T-CORE | `./build-app/mh4u-linux-core-test` | **PASS** | `All mh4u-linux-core-test checks passed.` |
| T-SESS | `SDL_AUDIO_DRIVER=dummy ./build-app/mh4u-linux-test native-display` | **PASS** | `run 0: 60.4 updates/s`, `run 1: 60.4 updates/s`, 20 keys verified |
| T-HF-INST | `./build-app/mh4u-heavenfall-install-test <tmp>` | **PASS** | `0 failure(s)` |
| T-HF-REPO | `./build-app/mh4u-heavenfall-repo-test <tmp>` | **PASS** (earlier on `heavenfall`) | `v0.5.0 6dac85b7...`, `0 failures` |
| T-PY-ENV | `./build-app/mh4u-python-env-test` | **NOT RUN** | Requires `<Heavenfall>/requirements.txt` + network |
| T-PYTEST | `python3 -m pytest -q mh4n/tools/tests` | **BLOCKED** | System Python 3.14.10 lacks `pytest` (`No module named pytest`) |
| T-RT-CTEST | `mh4n/native` ctest suite (97 tests) | **NOT RUN here** | Prior Ubuntu 24.04 / llvmpipe result in `docs/LINUX_CHANGES.md`: 89 passed, 8 failed (`gpu_compose`, `gpu_gx`, `gpu_pipeline`, `gpu_queue`, `gpu_sampling`, `gpu_tev` killed, `input_live`, `rooms`) |

## Known Failing Runtime Tests (from `docs/LINUX_CHANGES.md` / `LINUX_PORT_STATUS.md`)
These were not re-run here (no `build-rt/` configured); documented upstream causes:
- `gpu_gx`, `gpu_queue`, `input_live`, `gpu_compose`: stale test expectations vs intentional runtime behavior.
- `gpu_pipeline`: likely lavapipe cache blob size limitation.
- `gpu_sampling`, `rooms`, `gpu_tev`: unresolved (latter killed after ~172–190s on container RAM).

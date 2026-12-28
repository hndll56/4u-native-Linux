# Implementation log

## 2026-12-28: exit hang (BUG-01)
- Problem: "shut down cleanly" is logged and the process stays.
- Root cause: DecodePool (gpu/texture/decode.cpp) is a static with detached threads asleep on its condition
  variable. Its destructor at exit calls pthread_cond_destroy, which in glibc waits for the waiters. Threads start
  only with more than 2 cores and a large texture, which is why synthetic runs did not show it.
- Change: the destructor stops and joins the threads. Files: decode.cpp, tests/gpu_decode_exit_test.cpp.
- Test: before, the test passed and the process never exited (killed at 15 s); after, 200 of 200 runs exit.
- Real-hardware confirmation (2026-12-28, Arch Linux / Intel N100): 120-frame CLI launch with Heavenfall (`timeout 30`) selected `heavenfall/builds/ea017ee981db97c0/mh4u_code_native.so`, ran `121` screen updates, printed `shut down cleanly`, and exited immediately with code `0` in ~4 s.
- Performance: none expected.

## 2026-12-28: SVC 0x94 (BUG-03)
- Problem: "unimplemented svc 0x94 at 0x011611D8".
- Cause: Luma3DS svcInvalidateEntireInstructionCache (0x93 is the range form), per Luma3DS csvc.s. The caller was
  not identified from the binary; it is presumably mod code.
- Change: both are accepted and do nothing; registers unchanged, as before. Files: kernel/svc.cpp, svc_test.cpp.
- Limit: the code is recompiled ahead of time, so instructions written at run time never execute. The old handler
  already left registers alone, so this removes the error line rather than changing behaviour.

## 2026-12-28: library choice on a command-line launch
- Problem: `mh4u-linux GAME --code profiles/<id>/code/...` with Heavenfall on fails the code mod's CRC32 check.
- Cause: only the launcher path chose the build under profiles/<id>/heavenfall/builds/.
- Change: both paths use the same selection when the library is a profile's own; other libraries are used as given.
  The log says which was loaded or why the mod was not. Files: linux_main.cpp, core/heavenfall_install.{h,cpp}.
- Test: core test for the profile detection; 20 command-line launches. A real Heavenfall build was not available.
- Note: as in the launcher, this can switch a launcher-installed mod off or on in load_order.txt.

## 2026-12-28: room kick notice
- Problem: rooms_test failed about half the time; a kicked guest saw LostConnection.
- Cause: the disconnect arrived with the notice and ENet dropped the queued packet.
- Change: enet_peer_disconnect_later for kick, ban and room close. File: net/room_server.cpp.
- Test: 0 failures in 35 runs.

## 2026-12-28: outdated tests
- gpu_gx (2): unmapped DMA source reads as zeros (engine.cpp says so).
- gpu_queue (1): the guest pointer is forwarded to the renderer thread (queue_gpu.cpp says why).
- input_live (2): a short tap is held for two game frames (MH4N_TOUCH_HOLD).

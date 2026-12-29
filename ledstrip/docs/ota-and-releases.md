# OTA updates and releases

[← LED strip version 1](../README.md)

Paths are relative to [`../firmware/`](../firmware/).

- The Matter OTA requestor is enabled. The provider is the **Home Assistant Matter Server** (Apple Home does not distribute OTA for uncertified devices).
- Every build additionally produces `build/ledstrip-ota.bin`: the app with a Matter OTA header (VID 0xFFF1, PID 0x8001, version number, version string, SHA-256). Check it with `python3 $ESP_MATTER_PATH/connectedhomeip/connectedhomeip/src/app/ota_image_tool.py show build/ledstrip-ota.bin`.
- **Version:** Matter only compares the number `PROJECT_VER_NUMBER`. It must increase with every release. It is in `CMakeLists.txt` together with the version string and is bumped in the release commit (CMake picks up the change automatically on the next `idf.py build`).
- **Rollback:** a new firmware boots "on trial". `main/ota.cpp` confirms it as soon as the device is back on the Thread network (not commissioned: as soon as the Matter server is running). If that does not succeed within 600 s, or it crashes before that, the previous firmware starts again.
- **Releases via GitHub Actions** (`.github/workflows/ledstrip-firmware.yml`): every push/PR touching the firmware builds it in CI and uploads `ledstrip-<version>.ota` plus a full flash image as a workflow artifact. For a release: bump `PROJECT_VER` and `PROJECT_VER_NUMBER` in `CMakeLists.txt`, commit, then `git tag ledstrip-fw-v<PROJECT_VER> && git push --tags`. The workflow checks that the tag matches `PROJECT_VER`, that the OTA header carries the right version/VID/PID and that the number is higher than every earlier release, then creates a GitHub release with the `.ota` file, `ledstrip-<version>-full.bin` (complete image for the first USB flash at 0x0; erases NVS) and `SHA256SUMS`. CI pins ESP-IDF and the esp-matter commit (`IDF_VERSION`, `ESP_MATTER_SHA` in the workflow); keep them in sync with the *Built with* line in [`firmware/README.md`](../firmware/README.md).
- An update takes a few minutes, because the device as an ICD only receives intermittently (estimated, not measured).
- **Not yet tested on hardware.** Test: flash and commission v1, install v2 (`PROJECT_VER_NUMBER` 2) via OTA → log shows "New firmware confirmed". Rollback: install v3 and right afterwards take the border router off the network → after 600 s v2 starts again.

After the switch to rollback (2026-11-30), flash once completely via USB (`idf.py flash`), because the new bootloader is required. An OTA update only replaces the app.

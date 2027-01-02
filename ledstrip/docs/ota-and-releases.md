# OTA updates and releases

[← LED strip version 1](../README.md)

Paths are relative to [`../firmware/`](../firmware/).

- The Matter OTA requestor is enabled. Apple Home does not distribute OTA for uncertified devices, so a second Matter controller next to Apple Home acts as the provider: a **Matter Server** on a computer in the same network, see [Installing an update](#installing-an-update). Home Assistant's Matter Server should work too (not tested).
- Every build additionally produces `build/ledstrip-ota.bin`: the app with a Matter OTA header (VID 0xFFF1, PID 0x8001, version number, version string, SHA-256). Check it with `python3 $ESP_MATTER_PATH/connectedhomeip/connectedhomeip/src/app/ota_image_tool.py show build/ledstrip-ota.bin`.
- **Version:** Matter only compares the number `PROJECT_VER_NUMBER`. It must increase with every release, otherwise the board does not take the update. It is in `CMakeLists.txt` together with the version string and is bumped in the release commit (CMake picks up the change automatically on the next `idf.py build`). 0.4.7 with number 13 was a test build that is not in the repository. **Do not install 0.4.8 and 0.4.9** (numbers 14 and 15): 0.4.9 restarts every 60 s on battery, 0.4.8 has the same fault in its code.
- **Rollback:** a new firmware boots "on trial". `main/ota.cpp` confirms it after 5 minutes on the Thread network without interruption (`LK_OTA_TRIAL_S`; not commissioned: 5 minutes after the start). If it is off the network for 600 s, or restarts for any reason before it is confirmed, the previous firmware starts again. So do not press RESET and do not take the cell out in the first minutes after an update; the next update is also only accepted after that. Up to 0.4.9 connecting to Thread was enough: 0.4.9 was confirmed that way, crashed 60 s after every start and could not roll back.
- **Releases via GitHub Actions** (`.github/workflows/ledstrip-firmware.yml`): every push/PR touching the firmware runs the simulation in `firmware/sim/`, builds the firmware in CI and uploads `ledstrip-<version>.ota` plus a full flash image as a workflow artifact. For a release: bump `PROJECT_VER` and `PROJECT_VER_NUMBER` in `CMakeLists.txt`, commit, then `git tag ledstrip-fw-v<PROJECT_VER> && git push --tags`. The workflow checks that the tag matches `PROJECT_VER`, that the OTA header carries the right version/VID/PID and that the number is higher than every earlier release, then creates a GitHub release with the `.ota` file, `ledstrip-<version>-full.bin` (complete image for the first USB flash at 0x0; erases NVS) and `SHA256SUMS`. CI pins ESP-IDF and the esp-matter commit (`IDF_VERSION`, `ESP_MATTER_SHA` in the workflow); keep them in sync with the *Built with* line in [`firmware/README.md`](../firmware/README.md).
- An update takes about 25 minutes, because the board sleeps between Thread polls: it asks for one block of 1 kB after the other, and each waits for the next poll (every 200 ms). Measured: 23 min for 1.72 MB (about 1.25 kB/s), then the restart; 39 to 44 min each with three boards at once. The server shows the new version about 2.5 min after the end of the download. Since 0.4.11 the board polls every 20 ms during a download. That helps from the update after it, because the installed firmware does the download: 16 min instead of 23 min for board 2 alone (0.4.11 → 0.4.12).
- **Tested on hardware on 2026-12-30:** board 2 went from 0.4.6 to 0.4.7 on battery, with the strip off. The board kept the new version past the 600 s and kept its pairings; the battery reading stayed at 92 %.
- **0.4.11 on boards 2, 3 and 4 on 2026-12-30**, over the air and all three at once (board 2 from 0.4.10, boards 3 and 4 from 0.4.7): one restart each, pairings kept, no further restart in the 15 to 20 min that were watched, i.e. past the trial of 5 min. Switching on and off by hand worked afterwards. Boards 2 and 4 had the strip off during that time; board 3 was lit, so it is not checked in standby.
- **0.4.12 on board 4 on 2026-12-31** (flashed over USB; standby fix, see [Power saving](behaviour.md#power-saving)): tested with the same code plus measuring points, 23 min on battery and several runs with simulated battery, without a restart or a Thread detach; switching from the network after sleeps without peripheral power took 0.3 to 0.7 s, and the PWM registers were the same as before. **On board 2 over the air on the same day:** download 16 min, one restart, none in the 15 min after that with the strip off on battery. Board 3 did not get it, because 0.4.13 followed.
- **0.4.13** (2027-01-01): the button switches on pressing and tolerates an interrupted contact, clean USB logon after plugging in (see [Behaviour](behaviour.md)). Tested on board 4 with the same code plus a recorder: 27 h on battery, nearly all of it with the strip off, without a restart; 10 of 10 presses by hand and 20 of 20 simulated presses with an interrupted contact switched the strip; the Mac recognized the board after each replug that lasted longer than 4 s. Board 4 was flashed over USB, boards 2 (from 0.4.12) and 3 (from 0.4.11) got it over the air on the same day, both at once: download 22 min, one restart each and none in the 14 min after that. Both had the strip on during that time, so they are not checked in standby with this version. Boards 5 and 6 (both from 0.4.11) were flashed over USB on the same day: each started by itself and ran for more than a minute on USB without a restart; strip, button and battery operation are not checked on them with this version.
- **0.4.14** (number 21, 2027-01-02): light sleep while the chain is lit (see [Power saving](behaviour.md#power-saving)). Tested on board 4 on battery as a test build with measuring code (0.4.14-t1, number 20, not in the repository): nearly two hours without a restart, 11 min of them with the strip off; the owner saw no flicker at low brightness. Boards 2 and 3 got 0.4.14 over the air, both at once: download 27 min (board 4 joined in after 11 min), one restart each and none in the trial after that. Both had the strip on.
- **0.4.16** (number 24, 2027-01-02): smoother dimming (see [Switching and dimming](behaviour.md#switching-and-dimming) and [Debugging](debugging.md)). Only on board 4 so far, flashed over JTAG: 63 of 63 brightness values applied in a test over Thread. 0.4.15 (number 22) ran on board 4 only, number 23 was a test build.
- **Rollback is not tested yet.** Test: install a new version and right after the restart take the border router off the network → after 600 s the previous version starts again.

After the switch to rollback (2026-11-30), flash once completely via USB (`idf.py flash`), because the new bootloader is required. An OTA update only replaces the app.

## Installing an update
Tested with [`matter-server`](https://www.npmjs.com/package/matter-server) 1.6.2 (npm; there is no Homebrew formula) on a Mac.

1. Install it once in a folder of its own, outside the repository: `npm install matter-server`.
2. Start it in that folder (`en0` = the network interface):
   ```sh
   npx --no-install matter-server --storage-path "$PWD/storage" --ota-provider-dir "$PWD/ota" \
     --enable-test-net-dcl --listen-address 127.0.0.1 --primary-interface en0
   ```
   `--enable-test-net-dcl` is needed for the test vendor ID. `storage/` holds the keys of the pairings: keep it, otherwise every board has to be paired with the server again.
3. Send the commands as JSON to `ws://127.0.0.1:5580/ws`, for example `{"message_id": "1", "command": "check_node_update", "args": {"node_id": 2}}`:

   | Step | Command | Arguments |
   |---|---|---|
   | Pair the board, once per board. Code: Home app → accessory settings → *Turn On Pairing Mode* | `commission_with_code` | `{"code": "<11 digits>", "network_only": true}` → returns the `node_id` |
   | Upload the `.ota` file | `initiate_ota_upload` | `{}` → returns an `upload_id`; then POST the file to `http://127.0.0.1:5580/ota-upload/<upload_id>` |
   | Check that the update is offered | `check_node_update` | `{"node_id": 2}` |
   | Install it | `update_node` | `{"node_id": 2, "software_version": <PROJECT_VER_NUMBER>}` |
   | Progress in percent | `read_attribute` | `{"node_id": 2, "attribute_path": "0/42/3"}` |
   | Installed version | `read_attribute` | `{"node_id": 2, "attribute_path": "0/40/10"}` |
4. Keep the computer awake until the server reports the new version. If the board still runs it after more than 10 minutes, it is confirmed.
5. Stop the server. While it runs, the board reports to it every minute, which costs battery.

If the server does not find a board in pairing mode although `dns-sd -B _matterc._udp` lists it, restart the server (seen after the first start on macOS, probably the permission for the local network).

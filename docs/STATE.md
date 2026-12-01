# STATE (2026-11-29)

ESP32 + SI4732 receiver (Amberwave firmware, based on ATS-Mini). Latest published release: [v2.36](https://github.com/hoanb1/amberwave/releases/tag/v2.36) (tag at `7e2e81e`, binaries built by CI; V3S input model, tabs, themes, SSTV receive, `docs/design/`).

Sessions: comms `local_45e5a0c4-745e-4885-b7aa-3a2a8658994b`, PM `local_4007313e-e324-4ec3-87f8-f24c11142071`.

Two build profiles (`ats-mini/sketch.yaml`, pins in `ats-mini/Board.h`):

| Profile | Board | Radio features | Partitions |
|---|---|---|---|
| `v3s` | ESP32-S3 N16R8 (PSRAM) | receive only, FT8/FT4 decode from analog audio on GPIO11 (ADC2), web UI and audio, update over Wi-Fi | `partitions_v3s.csv` (two app slots) |
| `classic` | ESP32-D0WD-V3 (no PSRAM) | receive plus FT8/WSPR transmit via Si5351 CLK2 and a relay on GPIO26 | `partitions.csv` |

Si5351 outputs: CLK0 = optional 32768 Hz reference for the SI4732, CLK2 = transmit.

Web UI source is `webui/index.html`; regenerate `ats-mini/WebUI.h` with `python3 webui/build_webui.py`.

## Board status
- **V3S:** needs the wire SI4732 `LOUT` to `IO11` (`docs/source/mods.md`). 2.34 (local build of `3ad4d71`) was tested for Wi-Fi update, kept settings, bands, sleep/wake, an FT8 test recording, web audio and waterfall, and the remote listen-only guard. For 2.35, a local build of `ff0eaa7` was tested: it runs, and one web click opens the menu on the radio and FT8 screens. The published CI binary (`e8cf3a1`) was then installed over Wi-Fi from that 2.34-numbered build: confirmed in slot `app0`, the compared settings unchanged, web page served, no audio overruns after about 50 s.
- **V3S, 2.36:** local build of `7e2e81e` (the tagged commit) installed over Wi-Fi: slot `app1`, confirmed, no audio overruns. Through the web control API (simulated knob): tab bar with Back, turning moves only the focus, Back and Exit rows, hold goes back, Sleep from Menu > System and wake by a click, volume and mute, Memory preview with restore on leaving, theme change. The CI binaries of v2.36 were not flashed.
- **Classic:** builds but 2.34 and 2.35 were not flashed or run on hardware, including transmit and the new web page. The board in use was left untouched.
- **Web access:** no login by default. Requests with proxy or Cloudflare tunnel headers are listen-only; the public view still shows callsign and grid.

## Not verified
- 2.36 hardware: physical knob gestures (the above was simulated), LCD by eye, Tune step selector, Memory Edit entries, the volume and Tune idle returns after the final input model, the classic UI on hardware (including transmit), SSTV on air; web changes were not re-tested in a browser after the cleanup; OTA rollback on this build.
- v2.36 release zips were downloaded and checked (SHA-256 against GitHub digests and the release notes, app and bootloader image checksums, merged offsets, partition tables). The CI binaries were not flashed.
- 2.36 known minor issues: with sleep timer 0 and Sleep Behaviour "Unlocked", a click while asleep opens Volume instead of waking (a hold wakes).
- v2.35 release zips were downloaded and checked (SHA-256 against GitHub digests, image checksums, merged offsets, partition tables). Only the V3S app image was flashed; the merged files and the classic build were not.
- 2.35: physical encoder and the new tab bar, LCD screens by eye, serial click; classic UI on hardware.
- 2.35 web page: per-digit tuning, seek, memory save, Calibration and Auto Cal, update from the new button, Wi-Fi editor, map with stations, web audio by ear. Remote blocking was tried only through a local proxy.
- Seen on the V3S during 2.35 tests, cause unknown: battery reading fell from 3.83 V to 3.33 V; `lcd_view` changed from 2 to 0 after a reboot.
- v2.34 release zips were downloaded and checked (SHA-256, image checksums, merged offsets, partition tables), but not flashed. Their `CHANGELOG.md` has an extra "Unreleased" section (gone in the 2.35 zips).
- FT8/FT4 on air, FT4 test recording, live PSK Reporter upload.
- Access point and Wi-Fi setup flows, login-protected paths, Auto Cal save, EiBi load.
- Update rollback: on an earlier build one clean rollback and one unexplained hang (recovered by USB reset).
- Transmit hardware (PA, LPF, relay) and enclosure dimensions, see `docs/enclosure-wiring.md`.

## Backlog
- kHz unit shows MHz in the Memory list and the classic S-Meter dial; classic menu has no Units row; the web preset editor ignores the unit; the FT8 serial status prints `RECEIVER_NAME` as the access point name instead of `Amberwave-Radio`; `lcd_view` is not saved.
- LCD updates over DMA.
- CW, RTTY and PSK31.
- A 12 kHz listening stream.
- Despike: revisit the V3S ADC spike filter (`despikeRaw` in `Layout-FT8.cpp`).
- Deferred refactoring: the largest files (`Network.cpp`, `Layout-FT8.cpp`, `Menu.cpp`, `Ft8Tx.cpp`).
- Remote web view: check whether the new page still polls `/api/autocal` (403 every 2 s) and shows blocked controls.
- Docs: "Public access" in `manual.md` predates the listen-only guard; `flash.md` and the changelog do not mention keeping settings on the first V3S install (see the v2.34 release notes).

## Deleted local branches (2026-12-01, owner approved)
- backup/v3s-refactor-w1-prerebase was 819a6caf5422e114118e06519d5d11e2b790a607
- claude/v235-menus-w1 was 99212912a28872f38ff0844f3cca8b9214720c06 (v2.35 menu design docs)

## v2.41-beta.1 sharing (2026-12-01)
- FB, owner-approved: Text A comment https://www.facebook.com/groups/1514587792854848/posts/1949438619369761/?comment_id=1951325229181100 ; Text B https://www.facebook.com/groups/931844899182269/posts/1184929287207161/
- FB extra groups (posted by comms): #4 ATS20/25 community LIVE https://www.facebook.com/groups/1264901241103492/posts/2262555918004681/ ; #1 Si47XX for Radio Experimenters (532613604253401) and #3 Shortwave Radio Listeners Club (934648923314117) pending admin approval. #2 (FT8 group) and #5 (ESP32 VN) not approved.
- GitHub Discussions and SWLing: drafted + QA PASS, not posted (owner dropped GitHub).
- Drafts/QA: side-session-notes forum-post/v2.41/ (fb-more/, github-swling/).
- PM prefilled draft tabs for #1/#3/#4: closed without posting (2026-12-01); no duplicates from PM.

## Posting rule (owner, 2026-12-01)
- Post, comment and join groups as a Facebook Page instead of the personal account whenever possible. If a group does not allow Pages, say so before using the personal account. Put this rule in every posting/commenting/joining brief.
- FB Page "Amberwave" approved by owner 2026-12-01 (package: social-seo docs/pages/batch-1/amberwave.md @804c8ca); owner creates it, social-seo sends link. Posting on it = esp32-radio, each post owner-approved. Amberwave group: not approved yet.

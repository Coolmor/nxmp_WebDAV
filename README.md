# NXMP v0.9.4 WebDAV Compiled Build (r13)

- **Download package** (contains `switch/nxmp/nxmp.nro`, `switch/nxmp/langs/*`, `switch/nxmp/config.ini.sample`):
  - [`nxmp-webdav.zip`](./nxmp-webdav.zip)
- **Source branch**: [`webdav`](https://github.com/Coolmor/nxmp_WebDAV/tree/webdav) (commit `c2d94b4`)
- **SHA-256 (`nxmp-webdav.zip`)**: `59f4e8578f5167730ef1980592e3bd762063061ead9892d931437df8bf0d9400`
- **SHA-256 (`nxmp.nro`)**: `361f21c4a99cf23033ddb218e8474fddd926be4a4647f05ec907b6c4da6d4cf1`

## Changelog (r13)
- **Show subtitle format instead of duplicate language code / `External` in `Tracks -> Sub`**:
  - Added `extractSubExtLower`, `formatSubCodecName`, and `formatSubtitleLabel` helpers in `source/UI/playerWindows.cpp`.
  - Embedded subtitles now show their concise format on line 2 (`pgs`, `srt`, `ass`, `ssa`, `vobsub`, `textst`, `vtt`, `tx3g`, `dvbsub`, etc.) instead of repeating the ISO code (e.g. `#1 English` / `pgs` instead of `#1 English` / `eng`).
  - External subtitles now show their file extension/format (e.g. `srt`, `ass`, `sup`, `vtt`, falling back to codec name if missing) instead of `External`.
  - `None` (`#-1 None`) leaves line 2 empty.

## Previous Releases (r12–r2)
- r12: Parse Blu-ray MPLS `STN_table` to display embedded subtitle/audio languages (`Unknown / N/A` fix).
- r11: Remember last selected subtitle (`SUBPREF` table: None / Embedded / External) + BDMV sibling same-name external subtitle auto-discovery (`Tracks -> Sub`).
- r10: Added `Track::external` flag to clear `EXTSUB` when switching back to embedded/None; skipped redundant `curl_multi_poll` and condvar wakeups in `CWEBDAVFS::prefetchLoop`.
- r9: External subtitle memory (`EXTSUB` table), WebDAV background prefetch thread + circular ring buffer (`16 MB` full-mem / `4 MB` applet), full-mem mpv cache `200MiB`.
- r8: Fixed `SQLITE_OPEN_CREATE`, enabled `dbactive = true` by default, added `GUI::SaveCurrentResume()`, and raised Switch BSD TCP RX buffers (`512KB / 1MB`, `sb_efficiency=8`).
- r7: Fixed external-subtitle pause-then-back freeze, async track/sub/seek commands, `MPV_FORMAT_DOUBLE` duration, parameterized SQLite resume queries, `BDMV::getResumeKey()`.
- r6: Async `Pause`/`Resume`/`Stop`/`setShader`/`clearShader` and `CWEBDAVFS::abortActiveReads()`.
- r5: BDMV folder playback (`index.bdmv` / `MovieObject.bdmv`).
- r4: Manual external subtitle browser and loader.
- r3: Fixed Chinese ☒ in subtitles (`NXMP CJK`).
- r2: Fixed invisible media files, UI Chinese `?`, hardened WebDAV browsing.

forked from [proconsule/nxmp](https://github.com/proconsule/nxmp), add WebDAV support - by AI

WebDAV (HTTP/HTTPS) URL: 

EXAMPLE = webdav://user:pass@192.168.1.2:5244/(or /folder_name/)

## NXMP v0.9.4 WebDAV Edition (r13)

### Download
- Package: [nxmp-webdav.zip](https://github.com/Coolmor/nxmp_WebDAV/raw/release-binary/nxmp-webdav.zip)
- Extract and copy the `switch` folder to the root of your SD card (overwrite existing files).
- Source commit: `c2d94b4` (branch `webdav`)
- SHA-256 (zip): `59f4e8578f5167730ef1980592e3bd762063061ead9892d931437df8bf0d9400`
- SHA-256 (nxmp.nro): `361f21c4a99cf23033ddb218e8474fddd926be4a4647f05ec907b6c4da6d4cf1`

### What's New in r13
- **Improved second-line display in `Tracks -> Sub` to show subtitle format (removed redundant language codes and `External`)**:
  - Internal subtitles now display a concise format name on the second line (e.g., `pgs`, `srt`, `ass`, `ssa`, `vobsub`, `textst`, `vtt`, `tx3g`, `dvbsub`), such as showing `pgs` under `#1 English` instead of repeating `eng`.
  - External subtitles now display the subtitle file format on the second line (e.g., `srt`, `ass`, `sup`, `vtt`, prioritizing the file extension and falling back to the mpv codec if unavailable), instead of uniformly showing `External`.
  - `#-1 None` leaves the second line blank.

### Previous Changes
- **r12**: Parsed Blu-ray `.mpls` `STN_table` to fix BDMV internal subtitles/audio tracks showing as `Unknown / N/A`.
- **r11**: Automatically remembers and restores the last selected subtitle track on resume (none / internal / external); auto-discovers matching external subtitles in the same directory as BDMV and lists them under `Tracks -> Sub`.
- **r10**: Fixed an issue where switching back to an internal subtitle would still revert to the previous external subtitle; reduced unnecessary `curl_multi_poll` calls and condition variable wake-ups in the WebDAV prefetch thread.
- **r9**: Added memory and auto-restore for external subtitles (`EXTSUB` table), a dedicated background WebDAV prefetch thread with a 16 MB ring buffer, and increased mpv cache to `200MiB` in full memory mode.
- **r8**: Fixed `SQLITE_OPEN_CREATE`, enabled the resume database by default, added `SaveCurrentResume()`, and increased the Switch BSD TCP buffer size.
- **r7**: Fixed freezing when pausing/returning with external subtitles; made track switching, subtitle switching, and seeking asynchronous; fixed `duration` double type; parameterized SQLite queries; added `BDMV::getResumeKey()`.
- **r6**: Made `Pause`/`Resume`/`Stop`/`setShader`/`clearShader` asynchronous and added a WebDAV read-interrupt mechanism.
- **r5**: Added direct playback support for BDMV folders by clicking `index.bdmv` / `MovieObject.bdmv`.
- **r4**: Added manual external subtitle selection during playback.
- **r3**: Fixed an issue where some Chinese characters in subtitles rendered as ☒.
- **r2**: Fixed missing files and Chinese characters displaying as "?" in the UI; improved WebDAV compatibility.

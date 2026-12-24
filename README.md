forked from proconsule/nxmp, add WebDAV support - by AI

WebDAV (HTTP) URL 示例:
AlistHTTP = webdav://user:pass@192.168.1.10:5244/ (or /folder_name/)

WebDAV (HTTPS) URL 示例:
NASHTTPS = webdavs://user:pass@nas.example.com:5006/ (or /folder_name/)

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



Thanks to
-----
- Cpasjuste for pPlay https://github.com/Cpasjuste/pplay some code was taken here (mpv and Overclock part)
- DarkMatterCore for libusbhsfs https://github.com/DarkMatterCore/libusbhsfs (this gives NXMP USB support)
- Averne for HW Decoding on Tegra X1 https://github.com/averne/FFmpeg and for all the hints and help (thanks a lot!)
- mtheall https://github.com/mtheall/ftpd and averne https://github.com/averne/Turnips for deko imgui backend 
- xfangfang for https://github.com/xfangfang/wiliwili (for Audren audio mpv patch)
- Jorge E. García "nWo" for beta testing and suggestions
- Djakku @ GBATemp for beta testing and suggestions
- spkatsi @ GBATemp for splash screen, themes and more
- Chocola @ GBATemp forum for usage guide and beta testing
- sashka69 @ GBATemp forum for beta testing
- bodyXY @ GBATemp forum for banner and icons
- Godorowski @ GBATemp forum for player UI design and icons
- docgold @ GBATemp forum for Enigma2 samples and support on decoders
- tataniko @ GBATemp forum for suggestions and bug hunting
- All guys on GBAtemp

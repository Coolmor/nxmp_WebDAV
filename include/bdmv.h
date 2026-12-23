#ifndef NXMP_BDMV_H
#define NXMP_BDMV_H

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

class CFileBrowser;

namespace BDMV {
	struct TrackLangInfo {
		std::unordered_map<int, std::string> pidLangs; // MPEG-TS PID -> 3-char ISO-639-2 lang
		std::vector<std::string> audioLangs;           // primary audio langs in STN order
		std::vector<std::string> subLangs;             // PG/TextST subtitle langs in STN order
	};

	struct MplsPlaylist {
		uint64_t durationTicks = 0; // 45kHz ticks
		std::vector<std::string> clipFiles; // e.g. "00001.m2ts"
		TrackLangInfo langs;
	};

	// Parse a Blu-ray .mpls binary buffer. Returns true on valid MPLS with >=1 clip.
	bool parseMpls(const uint8_t *data, size_t size, MplsPlaylist &out);

	// Build an mpv edl:// URI from multiple stream paths using %<len>%<path> escaping.
	std::string buildEdlUri(const std::vector<std::string> &paths);

	// Compute a stable resume database key (<bdmvDir>/index.bdmv) for any .bdmv file
	// including MovieObject.bdmv and files inside BDMV/BACKUP/.
	std::string getResumeKey(const std::string &bdmvFilePath);

	// Resolve an index.bdmv / MovieObject.bdmv path to a playable mpv target
	// (single .m2ts path or edl:// URI). Returns "" if no playable stream is found.
	std::string resolveMainFeature(const std::string &bdmvFilePath, CFileBrowser *fb = nullptr, TrackLangInfo *outLangs = nullptr);

	// For A/abc/BDMV/index.bdmv (or MovieObject.bdmv / BDMV/BACKUP/*), scan ONLY
	// directory A (non-recursive) for subtitle files named abc.<ext> or abc.<anything>.<ext>
	// (case-insensitive prefix "abc."). Returns sorted {fullPath, fileName} pairs.
	std::vector<std::pair<std::string, std::string>> findSiblingSubtitles(const std::string &bdmvFilePath, CFileBrowser *fb = nullptr);
}

#endif

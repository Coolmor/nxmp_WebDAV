#include "bdmv.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unordered_map>

#ifdef __SWITCH__
#include <sys/iosupport.h>
#include "fileBrowserClass.h"
#include "HTTPDir.h"
#include "logger.h"
#define BDMV_LOG(...) NXLOG::DEBUGLOG(__VA_ARGS__)
#define BDMV_ERR(...) NXLOG::ERRORLOG(__VA_ARGS__)
#else
#define BDMV_LOG(...) do {} while (0)
#define BDMV_ERR(...) do {} while (0)
#endif

namespace BDMV {

namespace {

struct SimpleEntry {
	std::string name;
	std::string path;
	uint64_t size = 0;
	bool isDir = false;
};

static inline uint16_t rd16(const uint8_t *p) {
	return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static inline uint32_t rd32(const uint8_t *p) {
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static std::string toLowerAscii(const std::string &s) {
	std::string out = s;
	for (char &c : out) {
		c = (char)std::tolower((unsigned char)c);
	}
	return out;
}

static bool endsWithCI(const std::string &s, const std::string &suffix) {
	if (suffix.size() > s.size()) return false;
	return toLowerAscii(s.substr(s.size() - suffix.size())) == toLowerAscii(suffix);
}

static bool startsWithCI(const std::string &s, const std::string &prefix) {
	if (prefix.size() > s.size()) return false;
	return toLowerAscii(s.substr(0, prefix.size())) == toLowerAscii(prefix);
}

static std::string trimTrailingSlash(const std::string &s) {
	std::string out = s;
	while (out.size() > 1 && out.back() == '/') {
		if (out.size() >= 2 && out[out.size() - 2] == ':') {
			break;
		}
		out.pop_back();
	}
	return out;
}

static std::string joinPath(const std::string &dir, const std::string &child) {
	if (dir.empty()) return child;
	if (dir.back() == '/') return dir + child;
	return dir + "/" + child;
}

static std::string parentDir(const std::string &path) {
	std::string norm = trimTrailingSlash(path);
	size_t slash = norm.find_last_of('/');
	if (slash == std::string::npos) return "";
	if (slash == 0) return "/";
	if (slash > 0 && norm[slash - 1] == ':') {
		return norm.substr(0, slash + 1);
	}
	return norm.substr(0, slash);
}

static std::string baseName(const std::string &path) {
	std::string norm = trimTrailingSlash(path);
	size_t slash = norm.find_last_of('/');
	if (slash == std::string::npos) return norm;
	return norm.substr(slash + 1);
}

static bool isStreamExt(const std::string &name) {
	return endsWithCI(name, ".m2ts") || endsWithCI(name, ".mts");
}

static bool isMplsExt(const std::string &name) {
	return endsWithCI(name, ".mpls");
}

static const std::vector<std::string> &subtitleExts() {
	static const std::vector<std::string> exts = {
		".srt", ".ass", ".ssa", ".sub", ".idx", ".vtt", ".sup", ".lrc",
		".smi", ".sami", ".mks", ".pgs", ".ttml", ".dfxp", ".scc", ".sbv",
		".usf", ".utf", ".utf8", ".utf-8", ".rt", ".jss", ".aqt", ".pjs",
		".mpl", ".mpsub", ".vplayer", ".txt"
	};
	return exts;
}

static std::vector<SimpleEntry> listDirEntries(
	const std::string &dirPath,
	bool isHttp,
	const std::string &httpUrlPrefix,
	const std::vector<std::string> &exts,
	CFileBrowser *fb
) {
	std::vector<SimpleEntry> result;

#ifdef __SWITCH__
	if (isHttp && fb != nullptr && fb->myhttp != nullptr) {
		std::string relDir = dirPath;
		if (!httpUrlPrefix.empty()) {
			if (trimTrailingSlash(relDir) == trimTrailingSlash(httpUrlPrefix)) {
				relDir = "/";
			} else if (startsWithCI(relDir, httpUrlPrefix)) {
				relDir = relDir.substr(httpUrlPrefix.size());
			}
		}
		if (relDir.empty()) relDir = "/";
		HTTPDir tmpHttp(fb->path);
		tmpHttp.DirList(relDir, exts);
		std::vector<FS::FileEntry> httpEntries = tmpHttp.getCurrList();
		for (const auto &he : httpEntries) {
			if (he.type == FS::FileEntryType::Directory) continue;
			SimpleEntry e;
			e.name = he.name;
			e.size = (uint64_t)he.size;
			e.isDir = false;
			if (startsWithCI(he.path, "http://") || startsWithCI(he.path, "https://")) {
				e.path = he.path;
			} else if (!he.path.empty() && he.path[0] == '/') {
				std::string base = httpUrlPrefix;
				while (!base.empty() && base.back() == '/') base.pop_back();
				e.path = base + he.path;
			} else {
				e.path = joinPath(dirPath, he.path);
			}
			result.push_back(e);
		}
		return result;
	}
#else
	(void)isHttp;
	(void)httpUrlPrefix;
	(void)fb;
#endif

	if (dirPath.empty()) return result;

	DIR *dir = opendir(dirPath.c_str());
	if (!dir) return result;

	auto wantFile = [&exts](const std::string &name) {
		for (const auto &ext : exts) {
			if (endsWithCI(name, ext)) return true;
		}
		return false;
	};

#ifdef __SWITCH__
	bool isDevoptab = (dirPath.find(":/") != std::string::npos);
	if (isDevoptab) {
		auto *reent = __syscall_getreent();
		auto *devoptab = devoptab_list[dir->dirData->device];
		while (true) {
			reent->deviceData = devoptab->deviceData;
			struct stat st{0};
			if (devoptab->dirnext_r(reent, dir->dirData, dir->fileData.d_name, &st)) {
				break;
			}
			const char *name = dir->fileData.d_name;
			if (!name || name[0] == '\0' || name[0] == '.') continue;
			if (S_ISDIR(st.st_mode)) continue;
			if (!wantFile(name)) continue;

			SimpleEntry e;
			e.name = name;
			e.path = joinPath(dirPath, e.name);
			e.size = (st.st_size > 0) ? (uint64_t)st.st_size : 0;
			e.isDir = false;
			result.push_back(e);
		}
		closedir(dir);
		return result;
	}
#endif

	struct dirent *ent;
	while ((ent = readdir(dir)) != nullptr) {
		const char *name = ent->d_name;
		if (!name || name[0] == '\0' || name[0] == '.') continue;
		if (!wantFile(name)) continue;
		std::string fullPath = joinPath(dirPath, name);
		struct stat st{0};
		if (stat(fullPath.c_str(), &st) != 0) continue;
		if (S_ISDIR(st.st_mode)) continue;

		SimpleEntry e;
		e.name = name;
		e.path = fullPath;
		e.size = (st.st_size > 0) ? (uint64_t)st.st_size : 0;
		e.isDir = false;
		result.push_back(e);
	}
	closedir(dir);
	return result;
}

static bool readFilePrefix(const std::string &path, size_t maxBytes, std::vector<uint8_t> &out) {
	out.clear();
	FILE *f = fopen(path.c_str(), "rb");
	if (!f) return false;
	out.resize(maxBytes);
	size_t n = fread(out.data(), 1, maxBytes, f);
	fclose(f);
	out.resize(n);
	return n > 0;
}

} // namespace

bool parseMpls(const uint8_t *data, size_t size, MplsPlaylist &out) {
	out.durationTicks = 0;
	out.clipFiles.clear();

	if (!data || size < 20) return false;
	if (std::memcmp(data, "MPLS", 4) != 0) return false;

	uint32_t playlistStart = rd32(data + 8);
	if ((size_t)playlistStart > size || size - (size_t)playlistStart < 10) return false;

	uint16_t numPlayItems = rd16(data + playlistStart + 6);
	size_t pos = (size_t)playlistStart + 10;

	for (uint16_t i = 0; i < numPlayItems; i++) {
		if (pos + 2 > size) return false;
		uint16_t itemLen = rd16(data + pos);
		pos += 2;
		if (itemLen < 20 || pos + (size_t)itemLen > size) return false;

		const uint8_t *item = data + pos;
		std::string clip(reinterpret_cast<const char *>(item), 5);
		while (!clip.empty() && (clip.back() == '\0' || clip.back() == ' ')) {
			clip.pop_back();
		}
		if (!clip.empty()) {
			uint32_t inTime = rd32(item + 12);
			uint32_t outTime = rd32(item + 16);
			if (outTime > inTime) {
				out.durationTicks += (uint64_t)(outTime - inTime);
			}
			out.clipFiles.push_back(clip + ".m2ts");
		}
		pos += itemLen;
	}

	return !out.clipFiles.empty();
}

std::string buildEdlUri(const std::vector<std::string> &paths) {
	if (paths.empty()) return "";
	if (paths.size() == 1) return paths[0];

	std::string uri = "edl://";
	for (size_t i = 0; i < paths.size(); i++) {
		if (i > 0) uri.push_back(';');
		uri.push_back('%');
		uri += std::to_string(paths[i].size());
		uri.push_back('%');
		uri += paths[i];
	}
	return uri;
}

std::string getResumeKey(const std::string &bdmvFilePath) {
	if (bdmvFilePath.empty()) return "";
	std::string bdmvDir = parentDir(bdmvFilePath);
	if (bdmvDir.empty()) return bdmvFilePath;
	if (toLowerAscii(baseName(bdmvDir)) == "backup") {
		std::string up = parentDir(bdmvDir);
		if (!up.empty()) bdmvDir = up;
	}
	return joinPath(bdmvDir, "index.bdmv");
}

std::string resolveMainFeature(const std::string &bdmvFilePath, CFileBrowser *fb) {
	if (bdmvFilePath.empty()) return "";

	std::string bdmvDir = parentDir(bdmvFilePath);
	if (bdmvDir.empty()) return "";

	if (toLowerAscii(baseName(bdmvDir)) == "backup") {
		std::string up = parentDir(bdmvDir);
		if (!up.empty()) bdmvDir = up;
	}

	bool isHttp = startsWithCI(bdmvFilePath, "http://") || startsWithCI(bdmvFilePath, "https://");
	std::string httpUrlPrefix;
#ifdef __SWITCH__
	if (isHttp && fb != nullptr) {
		httpUrlPrefix = fb->getOpenUrlPart();
	}
#endif

	const std::vector<std::string> streamExts = {".m2ts", ".mts"};
	std::vector<SimpleEntry> streams = listDirEntries(joinPath(bdmvDir, "STREAM"), isHttp, httpUrlPrefix, streamExts, fb);
	if (streams.empty()) {
		streams = listDirEntries(joinPath(bdmvDir, "stream"), isHttp, httpUrlPrefix, streamExts, fb);
	}

	std::unordered_map<std::string, std::string> streamByLowerName;
	std::string largestPath;
	uint64_t largestSize = 0;
	uint64_t totalSize = 0;

	for (const auto &s : streams) {
		if (!isStreamExt(s.name)) continue;
		std::string lowerName = toLowerAscii(s.name);
		streamByLowerName[lowerName] = s.path;
		totalSize += s.size;
		if (largestPath.empty() || s.size > largestSize) {
			largestSize = s.size;
			largestPath = s.path;
		}
	}

	if (streamByLowerName.empty()) {
		BDMV_ERR("BDMV: no streams found under %s\n", bdmvDir.c_str());
		return "";
	}

	// Fast path: single large .m2ts (>= 60% of total STREAM size)
	if (largestSize > 0 && (double)largestSize >= (double)totalSize * 0.60) {
		BDMV_LOG("BDMV: fast-path main stream %s (%llu/%llu)\n",
			largestPath.c_str(), (unsigned long long)largestSize, (unsigned long long)totalSize);
		return largestPath;
	}

	// Seamless branching / multi-clip path via BDMV/PLAYLIST/*.mpls (non-HTTP)
	if (!isHttp) {
		const std::vector<std::string> mplsExts = {".mpls"};
		std::vector<SimpleEntry> playlists = listDirEntries(joinPath(bdmvDir, "PLAYLIST"), false, "", mplsExts, fb);
		if (playlists.empty()) {
			playlists = listDirEntries(joinPath(bdmvDir, "playlist"), false, "", mplsExts, fb);
		}
		std::sort(playlists.begin(), playlists.end(), [](const SimpleEntry &a, const SimpleEntry &b) {
			return a.size > b.size;
		});

		const size_t maxPlaylists = std::min<size_t>(playlists.size(), 25);
		const size_t maxReadBytes = 256 * 1024;

		uint64_t bestDuration = 0;
		std::vector<std::string> bestPaths;

		for (size_t i = 0; i < maxPlaylists; i++) {
			if (!isMplsExt(playlists[i].name)) continue;
			std::vector<uint8_t> buf;
			if (!readFilePrefix(playlists[i].path, maxReadBytes, buf)) continue;

			MplsPlaylist pl;
			if (!parseMpls(buf.data(), buf.size(), pl)) continue;

			std::vector<std::string> resolvedClips;
			bool allFound = true;
			for (const auto &clip : pl.clipFiles) {
				std::string lowerClip = toLowerAscii(clip);
				auto it = streamByLowerName.find(lowerClip);
				if (it == streamByLowerName.end() && endsWithCI(lowerClip, ".m2ts")) {
					std::string alt = lowerClip.substr(0, lowerClip.size() - 5) + ".mts";
					it = streamByLowerName.find(alt);
				}
				if (it == streamByLowerName.end()) {
					allFound = false;
					break;
				}
				resolvedClips.push_back(it->second);
			}
			if (!allFound || resolvedClips.empty()) continue;

			if (pl.durationTicks > bestDuration) {
				bestDuration = pl.durationTicks;
				bestPaths = std::move(resolvedClips);
			}
		}

		if (!bestPaths.empty()) {
			std::string target = buildEdlUri(bestPaths);
			BDMV_LOG("BDMV: playlist main feature (%zu clips, %llu ticks): %s\n",
				bestPaths.size(), (unsigned long long)bestDuration, target.c_str());
			return target;
		}
	}

	BDMV_LOG("BDMV: fallback stream %s\n", largestPath.c_str());
	return largestPath;
}

std::vector<std::pair<std::string, std::string>> findSiblingSubtitles(const std::string &bdmvFilePath, CFileBrowser *fb) {
	std::vector<std::pair<std::string, std::string>> matched;
	if (bdmvFilePath.empty()) return matched;

	std::string bdmvDir = parentDir(bdmvFilePath);
	if (bdmvDir.empty()) return matched;

	if (toLowerAscii(baseName(bdmvDir)) == "backup") {
		std::string up = parentDir(bdmvDir);
		if (!up.empty()) bdmvDir = up;
	}

	std::string movieDir = parentDir(bdmvDir);
	if (movieDir.empty() || movieDir == bdmvDir) return matched;

	std::string movieName = baseName(movieDir);
	if (movieName.empty()) return matched;

	std::string searchDir = parentDir(movieDir);
	if (searchDir.empty() || searchDir == movieDir) return matched;

	bool isHttp = startsWithCI(bdmvFilePath, "http://") || startsWithCI(bdmvFilePath, "https://");
	std::string httpUrlPrefix;
#ifdef __SWITCH__
	if (isHttp && fb != nullptr) {
		httpUrlPrefix = fb->getOpenUrlPart();
	}
#endif

	std::vector<SimpleEntry> entries = listDirEntries(searchDir, isHttp, httpUrlPrefix, subtitleExts(), fb);
	const std::string prefix = movieName + ".";

	std::vector<SimpleEntry> filtered;
	for (const auto &e : entries) {
		if (e.isDir) continue;
		if (!startsWithCI(e.name, prefix)) continue;
		filtered.push_back(e);
	}

	std::sort(filtered.begin(), filtered.end(), [](const SimpleEntry &a, const SimpleEntry &b) {
		return toLowerAscii(a.name) < toLowerAscii(b.name);
	});

	matched.reserve(filtered.size());
	for (const auto &e : filtered) {
		matched.emplace_back(e.path, e.name);
	}

	BDMV_LOG("BDMV: found %zu sibling subtitle(s) for '%s' in '%s'\n",
		matched.size(), movieName.c_str(), searchDir.c_str());
	return matched;
}

} // namespace BDMV

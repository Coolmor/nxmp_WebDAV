#include "subfonts.h"

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __SWITCH__
#include <switch.h>
#include "logger.h"
#define SUBFONT_LOG(...) NXLOG::DEBUGLOG(__VA_ARGS__)
#else
#define SUBFONT_LOG(...) printf(__VA_ARGS__)
#endif

namespace SubFonts {

const char *FONTS_DIR = "/switch/nxmp/fonts";
const char *FAMILY = "NXMP CJK";

static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static inline uint32_t rd32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static inline void wr16(std::vector<uint8_t> &v, uint16_t x) { v.push_back(x >> 8); v.push_back(x & 0xFF); }
static inline void put32(uint8_t *p, uint32_t x) { p[0] = x >> 24; p[1] = (x >> 16) & 0xFF; p[2] = (x >> 8) & 0xFF; p[3] = x & 0xFF; }

static uint32_t tableChecksum(const uint8_t *p, size_t len) {
	uint32_t sum = 0;
	size_t i = 0;
	for (; i + 4 <= len; i += 4) sum += rd32(p + i);
	if (i < len) {
		uint8_t tail[4] = {0, 0, 0, 0};
		memcpy(tail, p + i, len - i);
		sum += rd32(tail);
	}
	return sum;
}

// Build a TrueType 'name' table (Windows/Unicode BMP/en-US) with the given strings
static std::vector<uint8_t> buildNameTable(const std::string &family, const std::string &uniq) {
	std::string psname;
	for (char c : family) if (c != ' ') psname += c;
	psname += "-" + uniq;
	struct Rec { uint16_t id; std::string s; };
	std::vector<Rec> recs = {
		{1, family},
		{2, "Regular"},
		{3, family + " " + uniq},
		{4, family + " " + uniq},
		{6, psname},
	};
	std::vector<uint8_t> strings;
	std::vector<uint8_t> out;
	wr16(out, 0);                          // format
	wr16(out, (uint16_t)recs.size());      // count
	wr16(out, (uint16_t)(6 + 12 * recs.size())); // stringOffset
	for (auto &r : recs) {
		uint16_t off = (uint16_t)strings.size();
		for (unsigned char c : r.s) { strings.push_back(0); strings.push_back(c); } // ASCII -> UTF-16BE
		wr16(out, 3); wr16(out, 1); wr16(out, 0x0409); wr16(out, r.id);
		wr16(out, (uint16_t)(r.s.size() * 2)); wr16(out, off);
	}
	out.insert(out.end(), strings.begin(), strings.end());
	return out;
}

// Return a copy of the font with its 'name' table replaced (new table appended at end of file).
// Returns an empty vector if the data is not a plain sfnt font.
std::vector<uint8_t> patchFontName(const uint8_t *data, size_t size, const std::string &family, const std::string &uniq) {
	std::vector<uint8_t> empty;
	if (!data || size < 12) return empty;
	uint32_t ver = rd32(data);
	if (ver != 0x00010000 && ver != 0x4F54544F /*OTTO*/ && ver != 0x74727565 /*true*/) return empty;
	uint16_t numTables = rd16(data + 4);
	if (12 + (size_t)numTables * 16 > size) return empty;
	int nameRec = -1;
	for (int i = 0; i < numTables; i++) {
		if (memcmp(data + 12 + i * 16, "name", 4) == 0) { nameRec = i; break; }
	}
	if (nameRec < 0) return empty;

	std::vector<uint8_t> out(data, data + size);
	while (out.size() % 4) out.push_back(0);
	uint32_t newOff = (uint32_t)out.size();
	std::vector<uint8_t> nt = buildNameTable(family, uniq);
	out.insert(out.end(), nt.begin(), nt.end());
	while (out.size() % 4) out.push_back(0);

	uint8_t *rec = out.data() + 12 + nameRec * 16;
	put32(rec + 4, tableChecksum(out.data() + newOff, nt.size()));
	put32(rec + 8, newOff);
	put32(rec + 12, (uint32_t)nt.size());
	return out;
}

static long fileSize(const std::string &path) {
	struct stat st;
	if (stat(path.c_str(), &st) != 0) return -1;
	return (long)st.st_size;
}

static bool writeFileAtomic(const std::string &path, const std::vector<uint8_t> &buf) {
	std::string tmp = path + ".tmp";
	FILE *f = fopen(tmp.c_str(), "wb");
	if (!f) return false;
	size_t w = fwrite(buf.data(), 1, buf.size(), f);
	fclose(f);
	if (w != buf.size()) { remove(tmp.c_str()); return false; }
	remove(path.c_str());
	if (rename(tmp.c_str(), path.c_str()) != 0) { remove(tmp.c_str()); return false; }
	return true;
}

bool exportFont(const uint8_t *data, size_t size, const std::string &fname, const std::string &uniq) {
	std::string path = std::string(FONTS_DIR) + "/" + fname;
	std::vector<uint8_t> patched = patchFontName(data, size, FAMILY, uniq);
	if (patched.empty()) {
		SUBFONT_LOG("SubFonts: %s is not a valid sfnt font\n", fname.c_str());
		return false;
	}
	if (fileSize(path) == (long)patched.size()) return true; // already exported
	bool ok = writeFileAtomic(path, patched);
	SUBFONT_LOG("SubFonts: export %s (%zu bytes): %s\n", path.c_str(), patched.size(), ok ? "ok" : "failed");
	return ok;
}

static void mkdirs() {
	mkdir("/switch", 0777);
	mkdir("/switch/nxmp", 0777);
	mkdir(FONTS_DIR, 0777);
}

bool ensureSubtitleFonts() {
#ifdef __SWITCH__
	mkdirs();
	Result rc = plInitialize(PlServiceType_User);
	if (R_FAILED(rc)) {
		SUBFONT_LOG("SubFonts: plInitialize failed 0x%x\n", rc);
		return false;
	}
	// Order matters: inside one family libass picks the first font (directory order) that has the glyph.
	// Simplified Chinese first so Chinese subtitles use Chinese glyph shapes, then Traditional,
	// Standard (Latin + Japanese) and Korean.
	struct { PlSharedFontType type; const char *file; const char *uniq; } fonts[] = {
		{PlSharedFontType_ChineseSimplified,    "nxmp_1_zh_cn.ttf",     "SC"},
		{PlSharedFontType_ExtChineseSimplified, "nxmp_2_zh_cn_ext.ttf", "SCExt"},
		{PlSharedFontType_ChineseTraditional,   "nxmp_3_zh_tw.ttf",     "TC"},
		{PlSharedFontType_Standard,             "nxmp_4_std.ttf",       "Std"},
		{PlSharedFontType_KO,                   "nxmp_5_ko.ttf",        "KO"},
	};
	int okCount = 0;
	for (auto &f : fonts) {
		PlFontData font;
		if (R_FAILED(plGetSharedFontByType(&font, f.type)) || !font.address || !font.size) {
			SUBFONT_LOG("SubFonts: shared font %d unavailable\n", (int)f.type);
			continue;
		}
		if (exportFont((const uint8_t *)font.address, font.size, f.file, f.uniq)) okCount++;
	}
	plExit();
	return okCount > 0;
#else
	mkdirs();
	return false;
#endif
}

}

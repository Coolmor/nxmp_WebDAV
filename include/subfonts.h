#ifndef NXMP_SUBFONTS_H
#define NXMP_SUBFONTS_H

#include <string>

namespace SubFonts {
	// Directory where the Switch system fonts are exported for libass (mpv subtitles/OSD)
	extern const char *FONTS_DIR;
	// Unified family name given to all exported system fonts. libass checks glyph coverage
	// per font inside a family, so CJK/Korean/Latin fonts sharing one family give a complete fallback.
	extern const char *FAMILY;

	// Export Switch shared fonts (Simplified/Traditional Chinese, Korean, Standard) to FONTS_DIR
	// with a patched 'name' table. Returns true if at least one font is available.
	bool ensureSubtitleFonts();
}

#endif

/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file fontcache.h Functions to read fonts from files and cache them. */

#ifndef FONTCACHE_H
#define FONTCACHE_H

#include <any>
#include "gfx_type.h"
#include "provider_manager.h"
#include "spritecache_type.h"

/** Glyphs are characters from a font. */
typedef uint32_t GlyphID;

/** Fontcache index type. */
using FontIndex = uint8_t;

/** Marker for an invalid font cache index. */
static const FontIndex INVALID_FONT_INDEX = std::numeric_limits<FontIndex>::max();

/** Reasons for a font to be loaded. */
enum class FontLoadReason : uint8_t {
	Default, ///< A default built-in font.
	Configured, ///< Font configured by the user.
	LanguageFallback, ///< Font discovered for the current language.
	MissingFallback, ///< Font discovered while rendering text.
	End, ///< End marker.
};

/** Font metrics for  a font. */
struct FontMetrics {
	int height = 0; ///< The total height of the font.
	int baseline = 0; ///< The baseline position of the font.
};

/** Font cache for basic fonts. */
class FontCache {
protected:
	static inline std::vector<std::unique_ptr<FontCache>> caches; ///< The font cache storage.
	static inline EnumIndexArray<FontMetrics, FontSize, FontSize::End> metrics{}; ///< Font metrics for each font size.
	static inline EnumIndexArray<FontIndex, FontSize, FontSize::End> default_font_index{}; ///< Default fontcache index for each font size.

	const FontSize fs; ///< The size of the font.
	FontIndex font_index = INVALID_FONT_INDEX; ///< The index of the font.
	FontLoadReason load_reason{}; ///< Reason why the font is loaded.
	int height = 0; ///< The height of the font.
	int ascender = 0; ///< The ascender value of the font.
	int descender = 0; ///< The descender value of the font.

	FontCache(FontSize fs) : fs(fs) {}
	static void Register(std::unique_ptr<FontCache> &&fc, FontLoadReason load_reason);
	static void LoadDefaultFonts(FontSize fs);
	static void LoadFallbackFonts(FontSize fs, FontLoadReason load_reason);

public:
	/** Ensure the destructor of the sub classes are called as well. */
	virtual ~FontCache() = default;

	static void InitializeFontCaches();
	static void UninitializeFontCaches();
	static void LoadFontCaches(FontSizes fontsizes);
	static void ClearFontCaches(FontSizes fontsizes);

	/** Default unscaled font heights. */
	static const EnumIndexArray<int, FontSize, FontSize::End> DEFAULT_FONT_HEIGHT;
	/** Default unscaled font ascenders. */
	static const EnumIndexArray<int, FontSize, FontSize::End> DEFAULT_FONT_ASCENDER;

	static int GetDefaultFontHeight(FontSize fs);

	/**
	 * Get the baseline position for a font size.
	 * @param fs The font size.
	 * @return The baseline position.
	 */
	static inline int GetFontBaseline(FontSize fs)
	{
		return FontCache::metrics[fs].baseline;
	}

	static bool AddFallback(FontSizes fontsizes, FontLoadReason load_reason, std::string_view name, const std::any &os_handle = {});

	static bool TryFallback(FontSizes fontsizes, const std::set<char32_t> &glyphs, const std::string &name, const std::any &os_handle = {});

	/**
	 * Get the FontSize of the font.
	 * @return The FontSize.
	 */
	inline FontSize GetSize() const { return this->fs; }

	/**
	 * Get the FontIndex of the font.
	 * @return The FontIndex.
	 */
	inline FontIndex GetIndex() const { return this->font_index; }

	/**
	 * Get the FontLoadReason of the font.
	 * @return The FontLoadReason.
	 */
	inline FontLoadReason GetFontLoadReason() const { return this->load_reason; }

	/**
	 * Get the height of the font.
	 * @return The height of the font.
	 */
	inline int GetHeight() const { return this->height; }

	/**
	 * Get the ascender value of the font.
	 * @return The ascender value of the font.
	 */
	inline int GetAscender() const { return this->ascender; }

	/**
	 * Get the descender value of the font.
	 * @return The descender value of the font.
	 */
	inline int GetDescender() const{ return this->descender; }

	/**
	 * Get the nominal font size of the font.
	 * @return The nominal font size.
	 */
	virtual int GetFontSize() const { return this->height; }

	/** Clear the font cache. */
	virtual void ClearFontCache() = 0;

	/**
	 * Get the glyph (sprite) of the given key.
	 * @param key The key to look up.
	 * @return The sprite.
	 */
	virtual const Sprite *GetGlyph(GlyphID key) = 0;

	/**
	 * Get the width of the glyph with the given key.
	 * @param key The key to look up.
	 * @return The width.
	 */
	virtual uint GetGlyphWidth(GlyphID key) = 0;

	/**
	 * Do we need to draw a glyph shadow?
	 * @return True if it has to be done, otherwise false.
	 */
	virtual bool GetDrawGlyphShadow() = 0;

	/**
	 * Map a character into a glyph.
	 * @param key The character.
	 * @return The glyph ID used to draw the character.
	 */
	virtual GlyphID MapCharToGlyph(char32_t key) = 0;

	/**
	 * Get the native OS font handle, if there is one.
	 * @return Opaque OS font handle.
	 */
	virtual const void *GetOSHandle()
	{
		NOT_REACHED();
	}

	/**
	 * Get the name of this font.
	 * @return The name of the font.
	 */
	virtual std::string GetFontName() = 0;

	/**
	 * Get the y offset position for a font.
	 * @return The y-offset position.
	 */
	virtual int GetGlyphYOffset() const;

	/**
	 * Get span of all FontCaches.
	 * @return Span of all FontCaches.
	 */
	static inline std::span<const std::unique_ptr<FontCache>> Get()
	{
		return FontCache::caches;
	}

	/**
	 * Get the font cache for a FontIndex.
	 * @param font_index The font index.
	 * @return The font cache.
	 */
	static inline FontCache *Get(FontIndex font_index)
	{
		assert(font_index < FontCache::caches.size());
		return FontCache::caches[font_index].get();
	}

	/**
	 * Get the font bounding height for a font size.
	 * @param fs The font size.
	 * @return The size in pixels.
	 */
	static inline int GetCharacterHeight(FontSize fs)
	{
		return FontCache::metrics[fs].height;
	}

	static void UpdateCharacterHeight(FontSize fs);

	/**
	 * Get the default FontIndex for a font size.
	 * @param fs The font size.
	 * @return The default FontIndex for the given font size.
	 */
	static inline FontIndex GetDefaultFontIndex(FontSize fs)
	{
		return FontCache::default_font_index[fs];
	}

	/**
	 * Get the default FontCache for a font size.
	 * @param fs The font size.
	 * @return Pointer to the default font cache for the given font size.
	 */
	static inline class FontCache *GetDefaultFontCache(FontSize fs)
	{
		FontIndex index = FontCache::GetDefaultFontIndex(fs);
		if (index != INVALID_FONT_INDEX) return FontCache::Get(index);
		NOT_REACHED();
	}

	/**
	 * Get the FontIndex For an individual character.
	 * @param fs The font size.
	 * @param c The character.
	 * @return The FontIndex to use for the character.
	 */
	static inline FontIndex GetFontIndexForCharacter(FontSize fs, char32_t c)
	{
		for (auto it = std::rbegin(FontCache::caches); it != std::rend(FontCache::caches); ++it) {
			FontCache *fc = it->get();
			if (fc == nullptr) continue;
			if (fc->GetSize() != fs) continue;
			if (fc->MapCharToGlyph(c) == 0) continue;
			return std::distance(std::begin(FontCache::caches), std::next(it).base());
		}
		return INVALID_FONT_INDEX;
	}

	/**
	 * Is this a built-in sprite font?
	 * @return \c true iff the font is the sprite font.
	 */
	virtual bool IsBuiltInFont() = 0;
};

/**
 * Get the Sprite for a glyph
 * @param size The font size to look in.
 * @param key The key to look up.
 * @return The sprite.
 */
inline const Sprite *GetGlyph(FontSize size, char32_t key)
{
	FontIndex font_index = FontCache::GetFontIndexForCharacter(size, key);
	FontCache *fc = font_index != INVALID_FONT_INDEX ? FontCache::Get(font_index) : FontCache::GetDefaultFontCache(size);
	if (fc == nullptr) return nullptr;
	return fc->GetGlyph(fc->MapCharToGlyph(key));
}

/**
 * Get the width of a glyph.
 * @param size The font size to look in.
 * @param key The key to look up.
 * @return The sprite's width.
 */
inline uint GetGlyphWidth(FontSize size, char32_t key)
{
	FontIndex font_index = FontCache::GetFontIndexForCharacter(size, key);
	FontCache *fc = font_index != INVALID_FONT_INDEX ? FontCache::Get(font_index) : FontCache::GetDefaultFontCache(size);
	if (fc == nullptr) return 0;
	return fc->GetGlyphWidth(fc->MapCharToGlyph(key));
}

/** Settings for a single font. */
struct FontCacheSubSetting {
	std::string font; ///< The name of the font, or path to the font.
	uint size; ///< The (requested) size of the font.

	/** Fallback font information. */
	struct FontCacheFallback {
		FontLoadReason load_reason = FontLoadReason::LanguageFallback; ///< Load reason for this fallback font.
		std::string name; ///< Name of the font.
		std::any os_handle; ///< OS handle for the font.
	};

	std::vector<FontCacheFallback> fallback_fonts; ///< List of fallback fonts.
};

/** Settings for the four different fonts. */
struct FontCacheSettings {
	FontCacheSubSetting small;  ///< The smallest font; mostly used for zoomed out view.
	FontCacheSubSetting medium; ///< The normal font size.
	FontCacheSubSetting large;  ///< The largest font; mostly used for newspapers.
	FontCacheSubSetting mono;   ///< The mono space font used for license/readme viewers.
	bool prefer_sprite;         ///< Whether to prefer the built-in sprite font over resizable fonts.
	bool global_aa;             ///< Whether to anti alias all font sizes.
	bool prefer_default; ///< Prefer OpenTTD's default font over autodetected fallback fonts.
};

extern FontCacheSettings _fcsettings;

/**
 * Get the settings of a given font size.
 * @param fs The font size to look up.
 * @return The settings.
 */
inline FontCacheSubSetting *GetFontCacheSubSetting(FontSize fs)
{
	switch (fs) {
		default: NOT_REACHED();
		case FontSize::Small: return &_fcsettings.small;
		case FontSize::Normal: return &_fcsettings.medium;
		case FontSize::Large: return &_fcsettings.large;
		case FontSize::Monospace: return &_fcsettings.mono;
	}
}

uint GetFontCacheFontSize(FontSize fs);

bool GetFontAAState();
void SetFont(FontSize fontsize, const std::string &font, uint size);

/** Different types of font that can be loaded. */
enum class FontType : uint8_t {
	Sprite, ///< Bitmap sprites from GRF files.
	TrueType, ///< Scalable TrueType fonts.
};

/** Factory for FontCaches. */
class FontCacheFactory : public BaseProvider<FontCacheFactory> {
public:
	FontCacheFactory(std::string_view name, std::string_view description) : BaseProvider<FontCacheFactory>(name, description)
	{
		ProviderManager<FontCacheFactory>::Register(*this);
	}

	/** Unregister this factory. */
	~FontCacheFactory() override
	{
		ProviderManager<FontCacheFactory>::Unregister(*this);
	}

	/**
	 * Try loading a font with this factory.
	 * @param fs Font size to load.
	 * @param fonttype Font type requested.
	 * @param search Set if searching for the font.
	 * @param font_name Font name to load.
	 * @param os_handle Font handle to load.
	 * @return FontCache of the font if loaded, or nullptr.
	 */
	virtual std::unique_ptr<FontCache> LoadFont(FontSize fs, FontType fonttype, bool search, const std::string &font_name, const std::any &os_handle) const = 0;

	/**
	 * We would like to have a fallback font as the current one
	 * doesn't contain all characters we need.
	 * @param language_isocode The language, e.g. en_GB.
	 * @param callback The function to call to check for missing glyphs.
	 * @return \c true if a font has been set, \c false otherwise.
	 */
	virtual bool FindFallbackFont(const std::string &language_isocode, class MissingGlyphSearcher *callback) const = 0;
};

class FontProviderManager : ProviderManager<FontCacheFactory> {
public:
	static std::unique_ptr<FontCache> LoadFont(FontSize fs, FontType fonttype, bool search, const std::string &font_name, const std::any &os_handle = {});
	static bool FindFallbackFont(const std::string &language_isocode, MissingGlyphSearcher *callback);
};

/* Implemented in spritefontcache.cpp */
void InitializeUnicodeGlyphMap();
void SetUnicodeGlyph(FontSize size, char32_t key, SpriteID sprite);

#endif /* FONTCACHE_H */

#ifndef CLASS_VERYA_LOCALIZATION
#define CLASS_VERYA_LOCALIZATION

#include "Types.h"
#include <mutex>
#include <string>
#include <unordered_map>

namespace verya {

class VFS;

/// Supported UI & game languages
enum class Language : uint8
{
	EN = 0,
	ZH_CN
};

/// Bilingual (English / Simplified Chinese) localization dictionary supporting live switching
class Localization
{
  public:
	static Localization &instance();

	/// Sets the active language
	void setLanguage(Language lang);
	/// Returns the active language
	Language language() const;
	/// Returns the active language code ("en" or "zh-CN")
	std::string languageCode() const;
	/// Sets language from code string ("en", "zh", "zh-CN")
	bool setLanguageByCode(const std::string &code);

	/// Registers a single translation entry for a language
	void setEntry(Language lang, const std::string &key, const std::string &value);
	/// Registers both English and Simplified Chinese translations for a key
	void setBilingual(const std::string &key, const std::string &enValue, const std::string &zhValue);

	/// Loads translations from a JSON string (`{"en": {...}, "zh-CN": {...}}`)
	bool loadFromJsonString(const std::string &jsonText);
	/// Loads localization JSON files discovered via VFS (bilingual maps or per-locale files)
	bool loadFromVFS(const VFS &vfs, const std::string &baseDir = "assets/localization");

	/// Translates a key for the current language (returns key itself if missing)
	std::string get(const std::string &key) const;
	/// Translates a key with `{0}`, `{1}` positional placeholder substitution
	std::string format(const std::string &key, const std::string &arg0) const;
	std::string format(const std::string &key, const std::string &arg0, const std::string &arg1) const;

	/// Populates built-in engine & editor UI strings
	void loadBuiltinStrings();

  private:
	Localization();
	Localization(const Localization &) = delete;
	Localization &operator=(const Localization &) = delete;

	mutable std::mutex mutex_;
	Language language_ = Language::EN;
	std::unordered_map<std::string, std::string> enTable_;
	std::unordered_map<std::string, std::string> zhTable_;
};

}

#endif

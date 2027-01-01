#pragma once
// Localised texts: the compile errors and warnings are looked up by an id ("error.MissingQuote", "warning.UnusedVariable") and
// filled with their arguments ({0}, {1}, ...). The text comes from, in this order:
//   1. a language file (--language:<file.json>, or language.json next to the program / in the working folder) for texts flagged "override": true
//   2. the data file (the <Messages> section of the data xml, stored in the .dat)
//   3. the language file
//   4. the built-in English text
#include <map>
#include <string>
#include <type_traits>
#include <vector>

namespace XScript
{
namespace messages
{
	inline std::string arg(const std::string& s) { return s; }
	inline std::string arg(const char* s) { return s ? std::string(s) : std::string(); }
	template<class T, typename std::enable_if<std::is_arithmetic<T>::value, int>::type = 0>
	inline std::string arg(T v) { return std::to_string(v); }

	// the text for an id with its arguments filled in (UTF-8); an unknown id gives the id itself
	std::string get(const char* id, const std::vector<std::string>& args = std::vector<std::string>());

	struct Info { const char* id; const char* english; };
	const std::vector<Info>& catalogue();                     // every text the compiler knows, with its built-in English text
	const char* english(const std::string& id);               // null for an unknown id

	// texts that come from the data file
	void setDataMessages(const std::map<std::string, std::string>& m);   // (UTF-8)
	const std::map<std::string, std::string>& dataMessages();

	// language files (json)
	bool loadLanguageFile(const std::string& path, std::string* error = nullptr);
	bool loadDefaultLanguageFile(const std::string& programDir);   // language.json in programDir or in the working folder; true when one was loaded
	void clearLanguageFile();
	std::string languageName();                                    // "language" of the loaded file ("" when none)
	std::string languageFilePath();
	bool exportLanguageFile(const std::string& path, std::string* error = nullptr);   // writes every text with its English text, ready to translate

	// texts of the loaded language file, to be put into a data file that is built from xml (--builddata ... --language:file.json): they replace the xml's texts
	std::map<std::string, std::string> languageTexts();
	void setBuildTexts(const std::map<std::string, std::string>& m);
	const std::map<std::string, std::string>& buildTexts();

	std::string wideToUtf8(const std::wstring& w);
}
}

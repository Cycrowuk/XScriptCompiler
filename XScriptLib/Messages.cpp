#include "pch.h"
#include "Messages.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace XScript
{
namespace messages
{
namespace
{
	const std::vector<Info> kTable = {
	{ "error.AmbiguousObjectFunction", "Ambiguous object function '{0}', unable to determine matching function: {1}" },
	{ "error.CircularInclude", "Include file '{0}' is already being included (circular include)" },
	{ "error.CodeOutsideFunction", "Code found outside a function definition block" },
	{ "error.DataAfterFunction", "Unexpected data after function call" },
	{ "error.DataBeforeEndArray", "Missing end array ']' before value '{0}'" },
	{ "error.DuplicateFunctionParameterName", "Duplicate parameter name '{0}' in function definition" },
	{ "error.DuplicateLabel", "Duplicate label or sub name '{0}'" },
	{ "error.DuplicateUserFunctionName", "Duplicate user function name '{0}'" },
	{ "error.EndsubWithoutLabel", "'endsub' used before any label or sub has been defined" },
	{ "error.FunctionRequiresRetVar", "Function call '{0}' requires a return value" },
	{ "error.FunctionWithoutRetVar", "Function call '{0}' has no return value" },
	{ "error.IncludeNotFound", "Include file '{0}' could not be found or opened" },
	{ "error.IncompleteLine", "Incomplete line, expression or statement is not complete" },
	{ "error.InternalFunctionError", "Internal error '{0}'" },
	{ "error.InvalidArgumentCount", "Invalid argument count (Requires={0}, Found={1})" },
	{ "error.InvalidArgumentDataType", "Invalid argument datatype, argument {0} ({1}) Expected: {2}" },
	{ "error.InvalidArgumentDataType.got", ", Got: {0}" },
	{ "error.InvalidArgumentType", "Invalid argument type, argument {0} ({1}) Valid={2}" },
	{ "error.InvalidArray", "Invalid array, it must contain an assignment (either before or after)" },
	{ "error.InvalidAssignment", "Invalid assignment, expected expression after assignment" },
	{ "error.InvalidAssignmentVariable", "Invalid assignment variable '{0}'" },
	{ "error.InvalidComma", "Invalid symbol to seperate arguments '{0}' expected comma" },
	{ "error.InvalidCondition", "Invalid condition, not compatible with function '{0}'" },
	{ "error.InvalidDataHint", "Invalid data hint: {0}" },
	{ "error.InvalidDefine", "Invalid define '{0}', expected keyword" },
	{ "error.InvalidDoubleCondition", "Invalid double condition" },
	{ "error.InvalidExpressionBrackets", "Invalid Expression, brackets must be seeprated by symbols" },
	{ "error.InvalidExpressionEmpty", "Invalid Expression, empty expression after assignment" },
	{ "error.InvalidExpressionUnaryOperator", "Invalid Expression, non unary operator '{0}' without preceding value" },
	{ "error.InvalidFunctionDefinition", "Invalid function definition" },
	{ "error.InvalidFunctionParameterDescription", "Function parameter description must be a string, e.g. Integer $id \"The id\"" },
	{ "error.InvalidFunctionParameterType", "Invalid parameter type '{0}' in function definition" },
	{ "error.InvalidInlineArray", "Invalid inline array/table: {0}" },
	{ "error.InvalidInteger", "Invalid integer '{0}', value is out of range" },
	{ "error.InvalidKeyword", "Invalid keyword '{0}'" },
	{ "error.InvalidKeywordDollar", "Invalid keyword '{0}' cant contain '$'" },
	{ "error.InvalidKeywordIntStart", "Invalid keyword '{0}' cant start with integer" },
	{ "error.InvalidLabel", "Invalid label name '{0}' already exists" },
	{ "error.InvalidNamespace", "Invalid namespace" },
	{ "error.InvalidNumber", "Invalid integer '{0}' must only contain numbers" },
	{ "error.InvalidObject", "Invalid object '{0}'" },
	{ "error.InvalidObjectDataType", "Invalid object datatype for function '{0}'" },
	{ "error.InvalidPreprocessor", "Invalid preprocessor '{0}', expected keyword" },
	{ "error.InvalidReturnValue", "Invalid Return Value '{0}' must be a variable" },
	{ "error.InvalidSpecialArgument", "Invalid special argument for function '{0}'" },
	{ "error.InvalidStartCondition", "Invalid START condition, not compatible with function '{0}'" },
	{ "error.InvalidString", "Invalid string" },
	{ "error.InvalidSwitch", "Invalid switch: {0}" },
	{ "error.InvalidSymbol", "Invalid symbol '{0}'" },
	{ "error.InvalidText", "Invalid text: {0}" },
	{ "error.InvalidVariable", "Invalid variable '{0}'" },
	{ "error.InvalidVariableName", "Invalid variable name '{0}' cant start with an integer" },
	{ "error.MissingArrayAssignment", "Missing array assignment value" },
	{ "error.MissingArraySubscript", "Missing array subscript value" },
	{ "error.MissingArrayVariable", "Missing assignment variable for array" },
	{ "error.MissingAssignment", "Missing assignment variable" },
	{ "error.MissingBracket", "Missing end of bracket ')'" },
	{ "error.MissingDefine", "Missing define keyword" },
	{ "error.MissingEndArray", "Missing end of array ']'" },
	{ "error.MissingEndBrace", "Missing end of block '}'" },
	{ "error.MissingFunctionArgument", "Missing argument value after comma ','" },
	{ "error.MissingFunctionBodyBrace", "Missing opening '{' for function body" },
	{ "error.MissingFunctionName", "Missing function name after 'function' keyword" },
	{ "error.MissingFunctionParameterList", "Missing parameter list '(...)' after function name '{0}'" },
	{ "error.MissingFunctionParameterVariable", "Missing parameter variable after type '{0}'" },
	{ "error.MissingIf", "Missing 'if' to match the else" },
	{ "error.MissingLabel", "Label '{0}' has not been defined" },
	{ "error.MissingObjectFunction", "Missing object function name" },
	{ "error.MissingPreprocessor", "Preprocessor has not been defined" },
	{ "error.MissingQuote", "Missing end of string" },
	{ "error.MissingSemiColon", "Missing semi colon before '{0}'" },
	{ "error.MissingSemiColonEnd", "Missing semi colon at end '{0}'" },
	{ "error.MissingSpecialArgument", "Missing special argument for function '{0}'" },
	{ "error.MissingStartArray", "Missing matching start array '['" },
	{ "error.MissingStartBrace", "Missing start of block '{'" },
	{ "error.MissingStartBracket", "Missing matching open bracket '('" },
	{ "error.MissingSubBodyBrace", "Missing opening '{' for sub body '{0}'" },
	{ "error.MissingSubName", "Missing sub name after 'sub' keyword" },
	{ "error.MissingSubParameterList", "Missing '()' after sub name '{0}'" },
	{ "error.MissingWhile", "Function '{0}' required to be in a while loop" },
	{ "error.NestedFunctionDefinition", "Nested function definition, 'function' keyword found inside an existing function" },
	{ "error.NestedSubDefinition", "Nested sub definition, 'sub' keyword found inside an existing sub block" },
	{ "error.ReturnTypeBeforeFunction", "Return type '{0}' must come after the 'function' keyword, e.g. function {0} name(...)" },
	{ "error.ReturnValueNotAllowed", "'return' with a value is not allowed here" },
	{ "error.SubParametersNotAllowed", "Sub '{0}' cannot take parameters" },
	{ "error.TooMuchData", "Superfluous data '{0}'" },
	{ "error.UnknownConstant", "Unknown Constant '{0}'" },
	{ "error.UnknownFunction", "Unknown function '{0}'" },
	{ "error.UnknownObjectFunction", "Unknown object function '{0}'" },
	{ "error.UnknownPreprocessor", "Unknown preprocessor '#{0}'" },
	{ "error.UnknownProperty", "Unknown property name '{0}'" },
	{ "error.UserFunctionArgumentCountMismatch", "User function '{0}' argument count mismatch (expected {1}, got {2})" },
	{ "error.UserFunctionCallNotStandalone", "User function '{0}' must be called as a standalone statement, not inside an expression" },
	{ "error.UserFunctionNameConflict", "User function name '{0}' conflicts with an existing script command or constant" },
	{ "warning.DataHintConflict", "#datahint for \"{0}\" is already defined differently, the first one is used" },
	{ "warning.DuplicateCase", "Duplicate case value '{0}' in switch" },
	{ "warning.InvalidArrayValue", "Array subscript '{0}' must be an integer" },
	{ "warning.InvalidArrayValue.got", ", Got: {0}" },
	{ "warning.InvalidConstantGroup", "Invalid Constant '{0}' for argument {1}, Expected Group: {2}" },
	{ "warning.InvalidDataType", "Argument datatype mismatch, argument {0} ({1}) Expected: {2}" },
	{ "warning.InvalidDataType.got", ", Got: {0}" },
	{ "warning.InvalidExpressionOperator", "Operator '{0}' is incompitble with non-numeric values" },
	{ "warning.InvalidObjectDataType", "Object '{0}' datatype mismatch, Expected: {1}" },
	{ "warning.InvalidObjectDataType.got", ", Got: {0}" },
	{ "warning.NullVariable", "Variable '{0}' has not be initilised" },
	{ "warning.RecursiveFunctionCall", "Recursive call to function '{0}'" },
	{ "warning.TextConflict", "T() text {0} has a different default text elsewhere, the first one is used" },
	{ "warning.TextNotConstant", "T() page and text ids must be plain numbers to be exported with --text ({0})" },
	{ "warning.UnknownScript", "Script '{0}' is not registered (no script definitions loaded or script not found)" },
	{ "warning.UnknownWare", "The ware is not in the data file, its id is used directly: {0}" },
	{ "warning.UnusedVariable", "Variable '{0}' is assigned but never used" },
	};

	struct LangText { std::string text; bool override = false; };
	std::map<std::string, std::string> g_data;
	std::map<std::string, LangText> g_lang;
	std::string g_langName, g_langPath;
	std::map<std::string, std::string> g_build;

	// ---- a small json reader (objects, strings, booleans; other values are skipped) ----
	struct Json
	{
		const std::string& s; size_t p = 0; std::string err;
		explicit Json(const std::string& str) : s(str) {}
		void ws() { while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) ++p; }
		bool fail(const char* m) { if (err.empty()) err = std::string(m) + " at position " + std::to_string(p); return false; }
		static void putUtf8(std::string& o, unsigned cp)
		{
			if (cp < 0x80) o += char(cp);
			else if (cp < 0x800) { o += char(0xC0 | (cp >> 6)); o += char(0x80 | (cp & 0x3F)); }
			else if (cp < 0x10000) { o += char(0xE0 | (cp >> 12)); o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F)); }
			else { o += char(0xF0 | (cp >> 18)); o += char(0x80 | ((cp >> 12) & 0x3F)); o += char(0x80 | ((cp >> 6) & 0x3F)); o += char(0x80 | (cp & 0x3F)); }
		}
		bool str(std::string& out)
		{
			ws();
			if (p >= s.size() || s[p] != '"') return fail("a string was expected");
			++p; out.clear();
			while (p < s.size() && s[p] != '"')
			{
				char c = s[p++];
				if (c != '\\') { out += c; continue; }
				if (p >= s.size()) break;
				char e = s[p++];
				switch (e)
				{
				case 'n': out += '\n'; break; case 't': out += '\t'; break; case 'r': out += '\r'; break;
				case 'b': out += '\b'; break; case 'f': out += '\f'; break;
				case 'u':
				{
					auto hex = [&](unsigned& v) { if (p + 4 > s.size()) return false; v = (unsigned)strtoul(s.substr(p, 4).c_str(), nullptr, 16); p += 4; return true; };
					unsigned cp; if (!hex(cp)) return fail("bad \\u escape");
					if (cp >= 0xD800 && cp < 0xDC00 && p + 1 < s.size() && s[p] == '\\' && s[p + 1] == 'u') { p += 2; unsigned lo; if (!hex(lo)) return fail("bad \\u escape"); cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); }
					putUtf8(out, cp); break;
				}
				default: out += e; break;
				}
			}
			if (p >= s.size()) return fail("the string is not closed");
			++p; return true;
		}
		bool skip()
		{
			ws();
			if (p >= s.size()) return fail("unexpected end");
			if (s[p] == '"') { std::string t; return str(t); }
			if (s[p] == '{' || s[p] == '[')
			{
				const char open = s[p], close = open == '{' ? '}' : ']'; ++p; ws();
				if (p < s.size() && s[p] == close) { ++p; return true; }
				for (;;)
				{
					if (open == '{') { std::string k; if (!str(k)) return false; ws(); if (p >= s.size() || s[p] != ':') return fail("a ':' was expected"); ++p; }
					if (!skip()) return false;
					ws(); if (p < s.size() && s[p] == ',') { ++p; continue; }
					if (p < s.size() && s[p] == close) { ++p; return true; }
					return fail("a ',' was expected");
				}
			}
			while (p < s.size() && s[p] != ',' && s[p] != '}' && s[p] != ']') ++p;   // number, true, false, null
			return true;
		}
		bool boolean(bool& v)
		{
			ws();
			if (s.compare(p, 4, "true") == 0) { v = true; p += 4; return true; }
			if (s.compare(p, 5, "false") == 0) { v = false; p += 5; return true; }
			return fail("true or false was expected");
		}
		// {"a": ..., "b": ...}: calls f(key) positioned at the value
		template<class F> bool object(F f)
		{
			ws(); if (p >= s.size() || s[p] != '{') return fail("an object was expected");
			++p; ws(); if (p < s.size() && s[p] == '}') { ++p; return true; }
			for (;;)
			{
				std::string k; if (!str(k)) return false; ws();
				if (p >= s.size() || s[p] != ':') return fail("a ':' was expected"); ++p;
				if (!f(k)) return false;
				ws(); if (p < s.size() && s[p] == ',') { ++p; continue; }
				if (p < s.size() && s[p] == '}') { ++p; return true; }
				return fail("a ',' or '}' was expected");
			}
		}
	};

	std::string jsonEsc(const std::string& t)
	{
		std::string o;
		for (unsigned char c : t)
		{
			if (c == '"') o += "\\\""; else if (c == '\\') o += "\\\\"; else if (c == '\n') o += "\\n"; else if (c == '\t') o += "\\t"; else if (c == '\r') o += "\\r";
			else if (c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
			else o += char(c);
		}
		return o;
	}

	bool fileExists(const std::string& p) { std::ifstream f(p, std::ios::binary); return f.good(); }
}

const std::vector<Info>& catalogue() { return kTable; }

const char* english(const std::string& id)
{
	for (const Info& i : kTable) if (id == i.id) return i.english;
	return nullptr;
}

void setDataMessages(const std::map<std::string, std::string>& m) { g_data = m; }
const std::map<std::string, std::string>& dataMessages() { return g_data; }

void clearLanguageFile() { g_lang.clear(); g_langName.clear(); g_langPath.clear(); }
std::string languageName() { return g_langName; }
std::string languageFilePath() { return g_langPath; }

bool loadLanguageFile(const std::string& path, std::string* error)
{
	std::ifstream in(path, std::ios::binary);
	if (!in) { if (error) *error = "the language file could not be opened: " + path; return false; }
	std::stringstream ss; ss << in.rdbuf();
	std::string text = ss.str();
	if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);

	std::map<std::string, LangText> lang;
	std::string name;
	bool defaultOverride = false;
	Json j(text);
	const bool ok = j.object([&](const std::string& key) -> bool {
		if (key == "language") return j.str(name);
		if (key == "overrideData") return j.boolean(defaultOverride);
		if (key != "messages") return j.skip();
		return j.object([&](const std::string& id) -> bool {
			LangText t; t.override = defaultOverride;
			j.ws();
			if (j.p < text.size() && text[j.p] == '"') { if (!j.str(t.text)) return false; }
			else if (!j.object([&](const std::string& k) -> bool {
				if (k == "text") return j.str(t.text);
				if (k == "override") return j.boolean(t.override);
				return j.skip();
			})) return false;
			lang[id] = t;
			return true;
		});
	});
	if (!ok) { if (error) *error = "the language file is not valid: " + j.err + " (" + path + ")"; return false; }
	g_lang.swap(lang);
	g_langName = name;
	g_langPath = path;
	return true;
}

bool loadDefaultLanguageFile(const std::string& programDir)
{
	std::vector<std::string> tries;
	if (!programDir.empty()) tries.push_back(programDir + "/language.json");
	tries.push_back("language.json");
	for (const std::string& t : tries)
		if (fileExists(t)) return loadLanguageFile(t, nullptr);
	return false;
}

bool exportLanguageFile(const std::string& path, std::string* error)
{
	std::ofstream out(path, std::ios::binary);
	if (!out) { if (error) *error = "the file could not be written: " + path; return false; }
	out << "{\n\t\"language\": \"English\",\n\t\"overrideData\": false,\n\t\"messages\": {\n";
	for (size_t i = 0; i < kTable.size(); ++i)
		out << "\t\t\"" << kTable[i].id << "\": { \"text\": \"" << jsonEsc(kTable[i].english) << "\", \"override\": false }" << (i + 1 < kTable.size() ? "," : "") << "\n";
	out << "\t}\n}\n";
	out.flush();
	if (!out.good()) { if (error) *error = "the file could not be written: " + path; return false; }
	return true;
}

std::map<std::string, std::string> languageTexts()
{
	std::map<std::string, std::string> r;
	for (const auto& m : g_lang) r[m.first] = m.second.text;
	return r;
}
void setBuildTexts(const std::map<std::string, std::string>& m) { g_build = m; }
const std::map<std::string, std::string>& buildTexts() { return g_build; }

std::string wideToUtf8(const std::wstring& w)
{
	std::string o;
	for (size_t i = 0; i < w.size(); ++i)
	{
		unsigned cp = (unsigned)w[i];
		if (sizeof(wchar_t) == 2 && cp >= 0xD800 && cp < 0xDC00 && i + 1 < w.size()) { cp = 0x10000 + ((cp - 0xD800) << 10) + ((unsigned)w[i + 1] - 0xDC00); ++i; }
		Json::putUtf8(o, cp);
	}
	return o;
}

std::string get(const char* id, const std::vector<std::string>& args)
{
	const std::string key = id ? id : "";
	std::string text;
	const auto lang = g_lang.find(key);
	const auto data = g_data.find(key);
	if (lang != g_lang.end() && lang->second.override) text = lang->second.text;
	else if (data != g_data.end()) text = data->second;
	else if (lang != g_lang.end()) text = lang->second.text;
	else if (const char* e = english(key)) text = e;
	else return key;

	std::string out;
	for (size_t i = 0; i < text.size(); ++i)
	{
		if (text[i] == '{')
		{
			size_t j = i + 1; unsigned n = 0;
			while (j < text.size() && text[j] >= '0' && text[j] <= '9') n = n * 10 + (text[j++] - '0');
			if (j > i + 1 && j < text.size() && text[j] == '}') { if (n < args.size()) out += args[n]; i = j; continue; }
		}
		out += text[i];
	}
	return out;
}
}
}

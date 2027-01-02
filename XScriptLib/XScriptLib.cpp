// XScriptLib.cpp : Defines the functions for the static library.
//

#include "pch.h"
#include "Messages.h"
#include <cwctype>
#include "linux_wfile.h"
#include "framework.h"
#include "XScriptLib.h"
#include "CScriptParser.h"
#include "CScript.h"
#include "CScriptData.h"
#include "ParseFail.h"
#include "ScriptRead.h"
#include "Utils.h"
#include "XScriptUDL.h"
#include "VFSHelper.h"

#include <locale>
#include <codecvt>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <set>
#include "XScriptCompat.h"

#include "rapidxml_include.h"

using namespace XScript;

CScriptData* g_scriptData;

// ── Logging callback ──────────────────────────────────────────────────────────
static LogCallback g_logCallback;

// "function main(Integer|String $x)": false (default) writes VALUE, true writes the first type
void setMultiTypeUsesFirst(bool useFirst)
{
	XScript::CScriptParser::setMultiTypeUsesFirst(useFirst);
}

void setLogCallback(LogCallback cb)
{
	g_logCallback = cb;
	// Forward to VFSHelper so it can log text-page loads
	VFSHelper_SetLogCallback(cb);
}

static void _log(const std::wstring& msg)
{
	if (g_logCallback)
		g_logCallback(msg);
}

// Public entry-point so ScriptDataReader (and other TUs) can emit verbose output
// through the same callback without needing their own copy of g_logCallback.
void xscriptLibLog(const std::wstring& msg)
{
	_log(msg);
}

static ProgressCallback g_progressCallback;
void setProgressCallback(ProgressCallback cb) { g_progressCallback = cb; }
void xscriptLibProgress(const std::wstring& task, const std::wstring& detail, unsigned long stepIndex, unsigned long stepCount,
	unsigned long current, unsigned long total, bool finished)
{
	if (!g_progressCallback) return;
	ProgressInfo p;
	p.task = task; p.detail = detail; p.stepIndex = stepIndex; p.stepCount = stepCount; p.current = current; p.total = total; p.finished = finished;
	g_progressCallback(p);
}

// ─────────────────────────────────────────────────────────────────────────────

void setGameDir(const std::wstring& dir, const std::wstring& mod)
{
	VFSHelper_SetDir(dir.c_str(), mod.empty() ? nullptr : mod.c_str());
	_log(L"VirtualFileSystem loading from: " + dir);
	if (!mod.empty())
		_log(L"Mod: " + mod);
}

bool vfsIsLoaded()
{
	return VFSHelper_IsLoaded();
}

std::wstring vfsExtractFile(const std::wstring& vfsPath, const std::wstring& tempPath)
{
	return VFSHelper_ExtractFile(vfsPath.c_str(), tempPath.c_str());
}

std::wstring vfsFindText(int lang, int page, int id)
{
	return VFSHelper_FindText(lang, page, id);
}

bool hasGameFileReader()
{
	return VFSHelper_HasReader();
}

bool loadGameTexts(const std::wstring& dir, const std::wstring& addon, int lang, std::vector<GameTextInfo>& out)
{
	out.clear();
	setGameDir(dir, L"");
	VFSHelper_SetAddon(addon.c_str());
	std::vector<VFSTextEntry> all;
	if (!VFSHelper_LoadAllTexts(lang, all))
		return false;
	out.reserve(all.size());
	for (auto& e : all)
	{
		GameTextInfo g;
		g.lang = e.lang; g.page = e.page; g.id = e.id;
		g.text = std::move(e.text);
		g.comment = std::move(e.comment);
		out.push_back(std::move(g));
	}
	return !out.empty();
}

std::wstring extractGameFile(const std::wstring& dir, const std::wstring& addon, const std::wstring& vfsPath, const std::wstring& outPath)
{
	setGameDir(dir, L"");
	VFSHelper_SetAddon(addon.c_str());
	return VFSHelper_ExtractFile(vfsPath.c_str(), outPath.c_str());
}

std::string convertDataType(DataTypes dt)
{
	switch (dt)
	{
	case DataTypes::Constant:
		return "Constant";
	case DataTypes::Null:
		return "NULL";
	case DataTypes::Number:
		return "Integer";
	case DataTypes::String:
		return "String";
	case DataTypes::ObjectCommand:
		return "ObjectCommand";
	case DataTypes::ParDef:
		return "ScriptDefinition";
	case DataTypes::Race:
		return "Race";
	case DataTypes::Table:
		return "Table";
	case DataTypes::Variable:
		return "Variable";
	case DataTypes::Ship:
		return "ShipObject";
	}

	return "Unknown";
}

// --error:<warning>: warnings that stop the compile (by number, name, or "all")
static const char* const g_warningNames[] = {
	"invaliddatatype", "invalidreturntype", "invalidobjectdatatype", "invalidarrayvalue", "invalidconstantgroup",
	"nullvariable", "invalidexpressionoperator", "recursivefunctioncall", "unknownscript", "unusedvariable",
	"duplicatecase", "textconflict", "textnotconstant", "datahintconflict", "unknownware" };
static std::set<int> g_warningErrors;
static bool g_allWarningsErrors = false;   // (kept for the old "all" handling: all warnings are in g_warningErrors now)

static std::set<int> g_ignoredWarnings;

// a warning given by number, name or "all": adds it to 'out' (false for an unknown warning)
static bool resolveWarning(const std::wstring& warning, std::set<int>& out)
{
	std::string w = Utils::ws2s(warning);
	for (auto& ch : w) ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
	if (!w.empty() && w[0] == '#') w = w.substr(1);
	const int count = static_cast<int>(sizeof(g_warningNames) / sizeof(g_warningNames[0]));
	if (w == "all")
	{
		for (int i = 0; i < count; ++i) out.insert(i);
		return true;
	}
	for (int i = 0; i < count; ++i)
		if (w == g_warningNames[i]) { out.insert(i); return true; }
	if (!w.empty() && w.find_first_not_of("0123456789") == std::string::npos)
	{
		const int n = std::atoi(w.c_str());
		if (n >= 0 && n < count) { out.insert(n); return true; }
	}
	return false;
}

bool setWarningAsError(const std::wstring& warning) { return resolveWarning(warning, g_warningErrors); }
bool setWarningAsError(const std::string& warning) { return setWarningAsError(Utils::s2ws(warning)); }
void clearWarningsAsErrors() { g_warningErrors.clear(); g_allWarningsErrors = false; }
bool addIgnoredWarning(const std::wstring& warning) { return resolveWarning(warning, g_ignoredWarnings); }
bool addIgnoredWarning(const std::string& warning) { return addIgnoredWarning(Utils::s2ws(warning)); }
void clearIgnoredWarnings() { g_ignoredWarnings.clear(); }
static bool isWarningError(ParseWarnings w) { return g_allWarningsErrors || g_warningErrors.count(static_cast<int>(w)) > 0; }

void displayWarning(const Warnings& warning)
{
	std::wstring string_to_convert;

	//setup converter
	using convert_type = std::codecvt_utf8<wchar_t>;
	std::wstring_convert<convert_type, wchar_t> converter;

	//use converter (.to_bytes: wstr->str, .from_bytes: str->wstr)
	std::wstring wLine = warning.line;
	size_t colPos = warning.colPos;
	XScript::CScriptParser::mapToOriginal(warning.file, warning.linePos, wLine, colPos);
	std::string sLine = converter.to_bytes(wLine);

	std::stringstream str;

	std::stringstream strm;
	strm << "[" << converter.to_bytes(warning.file) << ":" << warning.linePos << ":" << colPos << "]";
	str << std::setw(12) << strm.str() << " ";

	std::cout << (isWarningError(warning.warning) ? "Compile Error (warning as error) [#" : "Compile Warning [#") << static_cast<unsigned int>(warning.warning) << "]: " << str.str();

	switch (warning.warning)
	{
	case ParseWarnings::InvalidDataType:
		std::cout << "- " << XScript::messages::get("warning.InvalidDataType", { XScript::messages::arg(XScript::Utils::toInt(warning.data[1])), XScript::messages::arg(converter.to_bytes(warning.data[0])), XScript::messages::arg(converter.to_bytes(warning.data[3])) });
		if (!warning.data[2].empty())
			std::cout << XScript::messages::get("warning.InvalidDataType.got", { XScript::messages::arg(converter.to_bytes(warning.data[2])) });
		break;
	case ParseWarnings::InvalidObjectDataType:
		std::cout << "- " << XScript::messages::get("warning.InvalidObjectDataType", { XScript::messages::arg(converter.to_bytes(warning.data[0])), XScript::messages::arg(converter.to_bytes(warning.data[1])) });
		if (!warning.data[2].empty())
			std::cout << XScript::messages::get("warning.InvalidObjectDataType.got", { XScript::messages::arg(converter.to_bytes(warning.data[2])) });
		break;
	case ParseWarnings::NullVariable:
		std::cout << "- " << XScript::messages::get("warning.NullVariable", { XScript::messages::arg(converter.to_bytes(warning.data[0])) });
		break;
	case ParseWarnings::InvalidArrayValue:
		std::cout << "- " << XScript::messages::get("warning.InvalidArrayValue", { XScript::messages::arg(converter.to_bytes(warning.data[0])) });
		if (!warning.data[1].empty())
			std::cout << XScript::messages::get("warning.InvalidArrayValue.got", { XScript::messages::arg(converter.to_bytes(warning.data[1])) });
		break;
	case ParseWarnings::InvalidExpressionOperator:
		std::cout << "- " << XScript::messages::get("warning.InvalidExpressionOperator", { XScript::messages::arg(converter.to_bytes(warning.data[0])) });
		break;
	case ParseWarnings::InvalidConstantGroup:
		std::cout << "- " << XScript::messages::get("warning.InvalidConstantGroup", { XScript::messages::arg(converter.to_bytes(warning.data[0])), XScript::messages::arg(XScript::Utils::toInt(warning.data[1])), XScript::messages::arg(converter.to_bytes(warning.data[2])) });
		break;
	case ParseWarnings::RecursiveFunctionCall:
		std::cout << "- " << XScript::messages::get("warning.RecursiveFunctionCall", { XScript::messages::arg(converter.to_bytes(warning.data[0])) });
		break;
	case ParseWarnings::UnusedVariable:
		std::cout << "- " << XScript::messages::get("warning.UnusedVariable", { XScript::messages::arg(converter.to_bytes(warning.data[0])) });
		break;
	case ParseWarnings::TextConflict:
		std::cout << "- " << XScript::messages::get("warning.TextConflict", { XScript::messages::arg(converter.to_bytes(warning.data[0])) });
		break;
	case ParseWarnings::DataHintConflict:
		std::cout << "- " << XScript::messages::get("warning.DataHintConflict", { XScript::messages::arg(converter.to_bytes(warning.data[0])) });
		break;
	case ParseWarnings::TextNotConstant:
		std::cout << "- " << XScript::messages::get("warning.TextNotConstant", { XScript::messages::arg(converter.to_bytes(warning.data[0])) });
		break;
	case ParseWarnings::UnknownWare:
		std::cout << "- " << XScript::messages::get("warning.UnknownWare", { XScript::messages::arg(converter.to_bytes(warning.data[0])) });
		break;
	case ParseWarnings::DuplicateCase:
		std::cout << "- " << XScript::messages::get("warning.DuplicateCase", { XScript::messages::arg(converter.to_bytes(warning.data[0])) });
		break;
	case ParseWarnings::UnknownScript:
		std::cout << "- " << XScript::messages::get("warning.UnknownScript", { XScript::messages::arg(converter.to_bytes(warning.data[0])) });
		break;
	}

	std::cout << std::endl;
	std::cout << "\t" + sLine << std::endl;
	std::cout << "\t";
	for (int i = 0; i < colPos; i++)
		std::cout << " ";
	std::cout << "^" << std::endl;
}

int displayWarnings(XScript::CScriptParser& parser)
{
	if (!parser.hasWarnings())
		return 0;

	std::cout << std::endl;

	auto& warningData = parser.warnings();
	for (auto itr = warningData.cbegin(); itr != warningData.cend(); itr++)
		displayWarning(*itr);

	return static_cast<int>(parser.warnings().size());
}
// true when one of the warnings was made an error with --error:
static bool hasErrorWarnings(XScript::CScriptParser& parser)
{
	for (const auto& w : parser.warnings())
		if (isWarningError(w.warning)) return true;
	return false;
}
int displayError(XScript::CScriptParser& parser, const std::wstring& line)
{
	if (parser.errorData().empty())
		return 0;

	std::cout << std::endl;

	auto& errorData = parser.errorData();
	for (auto itr = errorData.cbegin(); itr != errorData.cend(); itr++)
	{
		std::wstring string_to_convert;

		//setup converter
		using convert_type = std::codecvt_utf8<wchar_t>;
		std::wstring_convert<convert_type, wchar_t> converter;

		std::wstring wLine = (*itr)->line();

		std::stringstream str;
		size_t colPos = (*itr)->startingPos();

		// some errors display the end of the line not the start
		switch ((*itr)->error())
		{
		case ParseErrors::MissingSemiColonEnd:
			colPos = (*itr)->endingPos();
			break;
		}
		XScript::CScriptParser::mapToOriginal((*itr)->file(), (*itr)->linePos(), wLine, colPos);
		std::string sLine = converter.to_bytes(wLine);


		std::stringstream strm;
		strm << "[" << converter.to_bytes((*itr)->file()) << ":" << (*itr)->linePos() << ":" << colPos << "]";
		str << std::setw(12) << strm.str() << " ";

		std::cout << "Compile Error [#" << static_cast<unsigned int>((*itr)->error()) << "]: " << str.str();
	
		switch ((*itr)->error())
		{
		case ParseErrors::InternalFunctionError:
			std::cout << "- " << XScript::messages::get("error.InternalFunctionError", { XScript::messages::arg(std::to_string(static_cast<int>((*itr)->error()))) });
			break;
		case ParseErrors::TooMuchData:
			std::cout << "- " << XScript::messages::get("error.TooMuchData", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::FunctionWithoutRetVar:
			std::cout << "- " << XScript::messages::get("error.FunctionWithoutRetVar", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::FunctionRequiresRetVar:
			std::cout << "- " << XScript::messages::get("error.FunctionRequiresRetVar", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::DataBeforeEndArray:
			std::cout << "- " << XScript::messages::get("error.DataBeforeEndArray", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidKeywordDollar:
			std::cout << "- " << XScript::messages::get("error.InvalidKeywordDollar", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidKeywordIntStart:
			std::cout << "- " << XScript::messages::get("error.InvalidKeywordIntStart", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidArgumentType:
			std::cout << "- " << XScript::messages::get("error.InvalidArgumentType", { XScript::messages::arg(XScript::Utils::toInt((*itr)->data(1))), XScript::messages::arg(converter.to_bytes((*itr)->data(0))), XScript::messages::arg(converter.to_bytes((*itr)->data(2))) });
			break;
		case ParseErrors::InvalidVariableName:
			std::cout << "- " << XScript::messages::get("error.InvalidVariableName", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidArgumentDataType:
			std::cout << "- " << XScript::messages::get("error.InvalidArgumentDataType", { XScript::messages::arg(XScript::Utils::toInt((*itr)->data(1))), XScript::messages::arg(converter.to_bytes((*itr)->data(0))), XScript::messages::arg(convertDataType(static_cast<DataTypes>(XScript::Utils::toInt((*itr)->data(3))))) });
			if (XScript::Utils::toInt((*itr)->data(2)) >= 0 && XScript::Utils::toInt((*itr)->data(2)) != static_cast<int>(DataTypes::Unknown))
				std::cout << XScript::messages::get("error.InvalidArgumentDataType.got", { XScript::messages::arg(convertDataType(static_cast<DataTypes>(XScript::Utils::toInt((*itr)->data(2))))) });
			break;
		case ParseErrors::InvalidArray:
			std::cout << "- " << XScript::messages::get("error.InvalidArray");
			break;
		case ParseErrors::InvalidNumber:
			std::cout << "- " << XScript::messages::get("error.InvalidNumber", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidVariable:
			std::cout << "- " << XScript::messages::get("error.InvalidVariable", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidReturnValue:
			std::cout << "- " << XScript::messages::get("error.InvalidReturnValue", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidSymbol:
			std::cout << "- " << XScript::messages::get("error.InvalidSymbol", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidAssignmentVariable:
			std::cout << "- " << XScript::messages::get("error.InvalidAssignmentVariable", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidExpressionBrackets:
			std::cout << "- " << XScript::messages::get("error.InvalidExpressionBrackets");
			break;
		case ParseErrors::InvalidExpressionUnaryOperator:
			std::cout << "- " << XScript::messages::get("error.InvalidExpressionUnaryOperator", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidExpressionEmpty:
			std::cout << "- " << XScript::messages::get("error.InvalidExpressionEmpty");
			break;
		case ParseErrors::InvalidLabel:
			std::cout << "- " << XScript::messages::get("error.InvalidLabel", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidStartCondition:
			std::cout << "- " << XScript::messages::get("error.InvalidStartCondition", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidCondition:
			std::cout << "- " << XScript::messages::get("error.InvalidCondition", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidNamespace:
			std::cout << "- " << XScript::messages::get("error.InvalidNamespace");
			break;
		case ParseErrors::InvalidAssignment:
			std::cout << "- " << XScript::messages::get("error.InvalidAssignment");
			break;
		case ParseErrors::InvalidPreprocessor:
			std::cout << "- " << XScript::messages::get("error.InvalidPreprocessor", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidDefine:
			std::cout << "- " << XScript::messages::get("error.InvalidDefine", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidKeyword:
			std::cout << "- " << XScript::messages::get("error.InvalidKeyword", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidComma:
			std::cout << "- " << XScript::messages::get("error.InvalidComma", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::MissingSemiColon:
			std::cout << "- " << XScript::messages::get("error.MissingSemiColon", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::MissingSemiColonEnd:
			std::cout << "- " << XScript::messages::get("error.MissingSemiColonEnd", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::MissingEndArray:
			std::cout << "- " << XScript::messages::get("error.MissingEndArray");
			break;
		case ParseErrors::MissingStartArray:
			std::cout << "- " << XScript::messages::get("error.MissingStartArray");
			break;
		case ParseErrors::MissingQuote:
			std::cout << "- " << XScript::messages::get("error.MissingQuote");
			break;
		case ParseErrors::MissingBracket:
			std::cout << "- " << XScript::messages::get("error.MissingBracket");
			break;
		case ParseErrors::MissingStartBracket:
			std::cout << "- " << XScript::messages::get("error.MissingStartBracket");
			break;
		case ParseErrors::MissingStartBrace:
			std::cout << "- " << XScript::messages::get("error.MissingStartBrace");
			break;
		case ParseErrors::MissingEndBrace:
			std::cout << "- " << XScript::messages::get("error.MissingEndBrace");
			break;
		case ParseErrors::MissingIf:
			std::cout << "- " << XScript::messages::get("error.MissingIf");
			break;
		case ParseErrors::MissingArraySubscript:
			std::cout << "- " << XScript::messages::get("error.MissingArraySubscript");
			break;
		case ParseErrors::MissingArrayVariable:
			std::cout << "- " << XScript::messages::get("error.MissingArrayVariable");
			break;
		case ParseErrors::MissingArrayAssignment:
			std::cout << "- " << XScript::messages::get("error.MissingArrayAssignment");
			break;
		case ParseErrors::MissingFunctionArgument:
			std::cout << "- " << XScript::messages::get("error.MissingFunctionArgument");
			break;
		case ParseErrors::MissingAssignment:
			std::cout << "- " << XScript::messages::get("error.MissingAssignment");
			break;
		case ParseErrors::MissingWhile:
			std::cout << "- " << XScript::messages::get("error.MissingWhile", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::MissingLabel:
			std::cout << "- " << XScript::messages::get("error.MissingLabel", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::MissingPreprocessor:
			std::cout << "- " << XScript::messages::get("error.MissingPreprocessor");
			break;
		case ParseErrors::MissingDefine:
			std::cout << "- " << XScript::messages::get("error.MissingDefine");
			break;
		case ParseErrors::InvalidDataHint:
			std::cout << "- " << XScript::messages::get("error.InvalidDataHint", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidText:
			std::cout << "- " << XScript::messages::get("error.InvalidText", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidInlineArray:
			std::cout << "- " << XScript::messages::get("error.InvalidInlineArray", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidSwitch:
			std::cout << "- " << XScript::messages::get("error.InvalidSwitch", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidArgumentCount:
			std::cout << "- " << XScript::messages::get("error.InvalidArgumentCount", { XScript::messages::arg(converter.to_bytes((*itr)->data(1))), XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::UnknownProperty:
			std::cout << "- " << XScript::messages::get("error.UnknownProperty", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::UnknownFunction:
			std::cout << "- " << XScript::messages::get("error.UnknownFunction", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::UnknownConstant:
			std::cout << "- " << XScript::messages::get("error.UnknownConstant", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::UnknownObjectFunction:
			std::cout << "- " << XScript::messages::get("error.UnknownObjectFunction", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::UnknownPreprocessor:
			std::cout << "- " << XScript::messages::get("error.UnknownPreprocessor", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::AmbiguousObjectFunction:
			std::cout << "- " << XScript::messages::get("error.AmbiguousObjectFunction", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))), XScript::messages::arg(converter.to_bytes((*itr)->data(1))) });
			break;
		case ParseErrors::MissingObjectFunction:
			std::cout << "- " << XScript::messages::get("error.MissingObjectFunction");
			break;
		case ParseErrors::MissingSpecialArgument:
			std::cout << "- " << XScript::messages::get("error.MissingSpecialArgument", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidObject:
			std::cout << "- " << XScript::messages::get("error.InvalidObject", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidObjectDataType:
			std::cout << "- " << XScript::messages::get("error.InvalidObjectDataType", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidSpecialArgument:
			std::cout << "- " << XScript::messages::get("error.InvalidSpecialArgument", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::DataAfterFunction:
			std::cout << "- " << XScript::messages::get("error.DataAfterFunction");
			break;
		case ParseErrors::InvalidString:
			std::cout << "- " << XScript::messages::get("error.InvalidString");
			break;
		case ParseErrors::InvalidDoubleCondition:
			std::cout << "- " << XScript::messages::get("error.InvalidDoubleCondition");
			break;
		case ParseErrors::IncompleteLine:
			std::cout << "- " << XScript::messages::get("error.IncompleteLine");
			break;
		case ParseErrors::InvalidFunctionDefinition:
			std::cout << "- " << XScript::messages::get("error.InvalidFunctionDefinition");
			break;
		case ParseErrors::ReturnTypeBeforeFunction:
			std::cout << "- " << XScript::messages::get("error.ReturnTypeBeforeFunction", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::CodeOutsideFunction:
			std::cout << "- " << XScript::messages::get("error.CodeOutsideFunction");
			break;
		case ParseErrors::NestedFunctionDefinition:
			std::cout << "- " << XScript::messages::get("error.NestedFunctionDefinition");
			break;
		case ParseErrors::MissingFunctionBodyBrace:
			std::cout << "- " << XScript::messages::get("error.MissingFunctionBodyBrace");
			break;
		case ParseErrors::MissingFunctionName:
			std::cout << "- " << XScript::messages::get("error.MissingFunctionName");
			break;
		case ParseErrors::MissingFunctionParameterList:
			std::cout << "- " << XScript::messages::get("error.MissingFunctionParameterList", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidFunctionParameterType:
			std::cout << "- " << XScript::messages::get("error.InvalidFunctionParameterType", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::IncludeNotFound:
			std::cout << "- " << XScript::messages::get("error.IncludeNotFound", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::CircularInclude:
			std::cout << "- " << XScript::messages::get("error.CircularInclude", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidInteger:
			std::cout << "- " << XScript::messages::get("error.InvalidInteger", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::InvalidFunctionParameterDescription:
			std::cout << "- " << XScript::messages::get("error.InvalidFunctionParameterDescription");
			break;
		case ParseErrors::MissingFunctionParameterVariable:
			std::cout << "- " << XScript::messages::get("error.MissingFunctionParameterVariable", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::DuplicateFunctionParameterName:
			std::cout << "- " << XScript::messages::get("error.DuplicateFunctionParameterName", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::EndsubWithoutLabel:
			std::cout << "- " << XScript::messages::get("error.EndsubWithoutLabel");
			break;
		case ParseErrors::DuplicateLabel:
			std::cout << "- " << XScript::messages::get("error.DuplicateLabel", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::MissingSubName:
			std::cout << "- " << XScript::messages::get("error.MissingSubName");
			break;
		case ParseErrors::MissingSubParameterList:
			std::cout << "- " << XScript::messages::get("error.MissingSubParameterList", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::SubParametersNotAllowed:
			std::cout << "- " << XScript::messages::get("error.SubParametersNotAllowed", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::NestedSubDefinition:
			std::cout << "- " << XScript::messages::get("error.NestedSubDefinition");
			break;
		case ParseErrors::MissingSubBodyBrace:
			std::cout << "- " << XScript::messages::get("error.MissingSubBodyBrace", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::UserFunctionCallNotStandalone:
			std::cout << "- " << XScript::messages::get("error.UserFunctionCallNotStandalone", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::UserFunctionArgumentCountMismatch:
			std::cout << "- " << XScript::messages::get("error.UserFunctionArgumentCountMismatch", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))), XScript::messages::arg(converter.to_bytes((*itr)->data(1))), XScript::messages::arg(converter.to_bytes((*itr)->data(2))) });
			break;
		case ParseErrors::ReturnValueNotAllowed:
			std::cout << "- " << XScript::messages::get("error.ReturnValueNotAllowed");
			break;
		case ParseErrors::DuplicateUserFunctionName:
			std::cout << "- " << XScript::messages::get("error.DuplicateUserFunctionName", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		case ParseErrors::UserFunctionNameConflict:
			std::cout << "- " << XScript::messages::get("error.UserFunctionNameConflict", { XScript::messages::arg(converter.to_bytes((*itr)->data(0))) });
			break;
		}
		std::cout << std::endl;
		std::cout << "\t" + sLine << std::endl;
		std::cout << "\t";
		for (int i = 0; i < colPos; i++)
			std::cout << " ";
		std::cout << "^" << std::endl;

	}
	return 1;
}

static long _wtol_safe(const wchar_t* p)
{
	long v = 0;
	while (*p >= L'0' && *p <= L'9') { v = v * 10 + (*p - L'0'); ++p; }
	return v;
}

// ---------------------------------------------------------------------------
// T(page, id, "default", ...) text export (--text <file.xml|file.pck>)
// ---------------------------------------------------------------------------
static std::wstring g_textExportFile;
static std::vector<std::wstring> g_globalIncludes;
static std::vector<std::wstring> g_includeDirs;

void addGlobalInclude(const std::string& file)
{
	std::wstring w = XScript::Utils::s2ws(file);
	for (auto& c : w)
		if (c == L'\\')
			c = L'/';
	g_globalIncludes.push_back(w);
}

void addGlobalInclude(const std::wstring& file)
{
	std::wstring w = file;
	for (auto& c : w)
		if (c == L'\\')
			c = L'/';
	g_globalIncludes.push_back(w);
}

void clearGlobalIncludes()
{
	g_globalIncludes.clear();
}

const std::vector<std::wstring>& includedFiles()
{
	return XScript::usedIncludeFiles();
}

void addIncludeDir(const std::wstring& dir)
{
	std::wstring w = dir;
	for (auto& c : w)
		if (c == L'\\')
			c = L'/';
	if (!w.empty())
		g_includeDirs.push_back(w);
}

void addIncludeDir(const std::string& dir)
{
	addIncludeDir(XScript::Utils::s2ws(dir));
}

void clearIncludeDirs()
{
	g_includeDirs.clear();
}

// Runs the --include files through the parser, as if the script started with #include lines
static void parseGlobalIncludes(XScript::CScriptParser& parser, bool prePass)
{
	for (const auto& g : g_globalIncludes)
	{
		std::wstring l = L"#include \"" + g + L"\"";
		if (prePass)
			parser.prePassLine(0, l);
		else if (!parser.parseLine(0, l))
			break;
	}
}

void setTextExportFile(const std::string& file)
{
	g_textExportFile = XScript::Utils::s2ws(file);
}

void setTextExportFile(const std::wstring& file)
{
	g_textExportFile = file;
}

static std::wstring _xmlEscapeText(const std::wstring& t)
{
	std::wstring out;
	for (wchar_t c : t)
	{
		if (c == L'&') out += L"&amp;";
		else if (c == L'<') out += L"&lt;";
		else if (c == L'>') out += L"&gt;";
		else out += c;
	}
	return out;
}

// Adds or replaces one <t> entry. Returns 1 added, 2 replaced, 0 unchanged, -1 on a malformed file.
static int _setTextEntry(std::wstring& xml, long page, long id, const std::wstring& rawText, const std::wstring& eol)
{
	std::wstring text = _xmlEscapeText(rawText);
	std::wstring pageTag = L"<page id=\"" + std::to_wstring(page) + L"\"";
	size_t pagePos = xml.find(pageTag);
	if (pagePos == std::wstring::npos)
	{
		// new page: before the first page with a greater id, else before </language>
		size_t insertAt = std::wstring::npos;
		size_t p = 0;
		while ((p = xml.find(L"<page id=\"", p)) != std::wstring::npos)
		{
			long other = _wtol_safe(xml.c_str() + p + 10);
			if (other > page) { insertAt = p; break; }
			p += 10;
		}
		if (insertAt == std::wstring::npos)
		{
			insertAt = xml.rfind(L"</language>");
			if (insertAt == std::wstring::npos) return -1;
		}
		std::wstring block = L"<page id=\"" + std::to_wstring(page) + L"\" title=\"XScript texts\" descr=\"Texts added by the XScript compiler\" voice=\"no\">" + eol
			+ L" <t id=\"" + std::to_wstring(id) + L"\">" + text + L"</t>" + eol + L"</page>" + eol + eol;
		xml.insert(insertAt, block);
		return 1;
	}
	size_t pageEnd = xml.find(L"</page>", pagePos);
	if (pageEnd == std::wstring::npos) return -1;

	std::wstring tTag = L"<t id=\"" + std::to_wstring(id) + L"\"";
	size_t tPos = std::wstring::npos;
	size_t insertBefore = std::wstring::npos;
	size_t p = pagePos;
	while ((p = xml.find(L"<t id=\"", p)) != std::wstring::npos && p < pageEnd)
	{
		long other = _wtol_safe(xml.c_str() + p + 7);
		if (other == id) { tPos = p; break; }
		if (other > id && insertBefore == std::wstring::npos) insertBefore = p;
		p += 7;
	}
	if (tPos != std::wstring::npos)
	{
		size_t open = xml.find(L'>', tPos);
		size_t close = xml.find(L"</t>", tPos);
		if (open == std::wstring::npos || close == std::wstring::npos || close < open || close > pageEnd) return -1;
		if (xml.compare(open + 1, close - open - 1, text) == 0) return 0;
		xml.replace(open + 1, close - open - 1, text);
		return 2;
	}
	std::wstring entry = L" <t id=\"" + std::to_wstring(id) + L"\">" + text + L"</t>" + eol;
	size_t at;
	if (insertBefore != std::wstring::npos)
	{
		at = xml.rfind(L'\n', insertBefore);
		at = (at == std::wstring::npos) ? insertBefore : at + 1;
	}
	else
	{
		at = xml.rfind(L'\n', pageEnd);
		at = (at == std::wstring::npos || at < pagePos) ? pageEnd : at + 1;
	}
	xml.insert(at, entry);
	return 1;
}

static std::vector<TextEntryInfo> g_compiledTexts;
static std::vector<TextEntryInfo> g_extraTexts;

void clearCompiledTexts() { g_compiledTexts.clear(); }
const std::vector<TextEntryInfo>& compiledTexts() { return g_compiledTexts; }
void clearExtraTexts() { g_extraTexts.clear(); }
void addExtraText(long page, long id, const std::wstring& text)
{
	TextEntryInfo t;
	t.page = page;
	t.id = id;
	t.text = text;
	g_extraTexts.push_back(t);
}

static bool exportTextMap(const std::map<std::pair<long, long>, XScript::CScriptParser::TextEntry>& entries);

static bool exportScriptTexts(const XScript::CScriptParser& parser)
{
	if (g_textExportFile.empty())
		return true;
	const auto& entries = parser.textEntries();
	if (entries.empty())
	{
		std::cout << "\tNo T() texts found, text file not changed" << std::endl;
		return true;
	}
	for (const auto& e : entries)
	{
		TextEntryInfo t;
		t.page = e.first.first;
		t.id = e.first.second;
		t.text = e.second.text;
		t.file = e.second.file;
		t.line = static_cast<int>(e.second.line);
		g_compiledTexts.push_back(t);
	}
	return exportTextMap(entries);
}

bool exportExtraTexts()
{
	if (g_textExportFile.empty() || g_extraTexts.empty())
		return true;
	std::map<std::pair<long, long>, XScript::CScriptParser::TextEntry> entries;
	for (const auto& t : g_extraTexts)
	{
		bool fromScript = false;   // a text of a script always wins over an additional one
		for (const auto& c : g_compiledTexts)
			if (c.page == t.page && c.id == t.id) { fromScript = true; break; }
		if (fromScript)
		{
			std::cout << "\tAdditional text " << t.page << "/" << t.id << " skipped - a script defines it" << std::endl;
			continue;
		}
		XScript::CScriptParser::TextEntry e;
		e.text = t.text;
		entries[std::make_pair(t.page, t.id)] = e;
	}
	return exportTextMap(entries);
}

static bool exportTextMap(const std::map<std::pair<long, long>, XScript::CScriptParser::TextEntry>& entries)
{
	std::wstring xml;
	bool exists = false;
	{
		std::ifstream probe(XScript::Utils::ws2s(g_textExportFile), std::ios::binary);
		exists = probe.is_open();
	}
	if (exists)
	{
		std::vector<wchar_t> buf;
		if (!VFSHelper_ReadFile(g_textExportFile.c_str(), buf))
		{
			// an empty existing file is treated like a new one
			std::ifstream probe(XScript::Utils::ws2s(g_textExportFile), std::ios::binary | std::ios::ate);
			if (!probe.is_open() || probe.tellg() != 0)
			{
				std::cout << "Error: unable to read text file " << XScript::Utils::ws2s(g_textExportFile) << std::endl;
				return false;
			}
		}
		else
			xml.assign(buf.data());
	}
	std::wstring eol = xml.find(L"\r\n") != std::wstring::npos ? L"\r\n" : L"\n";
	if (xml.empty())
	{
		// new file; take the language id from a name such as 0001-L044.xml
		std::wstring name = g_textExportFile;
		size_t sl = name.find_last_of(L"/\\");
		if (sl != std::wstring::npos) name = name.substr(sl + 1);
		long lang = 44;
		size_t lp = name.find(L"-L");
		if (lp != std::wstring::npos && lp + 2 < name.size() && name[lp + 2] >= L'0' && name[lp + 2] <= L'9')
			lang = _wtol_safe(name.c_str() + lp + 2);
		xml = L"<?xml version=\"1.0\" encoding=\"UTF-8\" ?>" + eol + L"<language id=\"" + std::to_wstring(lang) + L"\">" + eol + eol + L"</language>" + eol;
	}

	// The game adds a prefix to the text page ids (39 for X3FL, taken from the data file's
	// TextPrefix): page 9620 is stored as page 399620. Page ids that already have
	// the prefix (10000 or more) are left as they are.
	long textPrefix = 0;
	if (g_scriptData && !g_scriptData->gameData().textPrefixes.empty())
		textPrefix = static_cast<long>(g_scriptData->gameData().textPrefixes.front());

	int added = 0, replaced = 0, unchanged = 0;
	for (const auto& e : entries)
	{
		long page = e.first.first;
		if (textPrefix > 0 && page >= 0 && page < 10000)
			page += textPrefix * 10000;
		int r = _setTextEntry(xml, page, e.first.second, e.second.text, eol);
		if (r < 0)
		{
			std::cout << "Error: text file " << XScript::Utils::ws2s(g_textExportFile) << " is not in the expected format" << std::endl;
			return false;
		}
		if (r == 1) ++added; else if (r == 2) ++replaced; else ++unchanged;
	}

	std::wstring_convert<std::codecvt_utf8<wchar_t>, wchar_t> conv;
	std::string bytes = conv.to_bytes(xml);
	{
		std::ofstream out(XScript::Utils::ws2s(g_textExportFile), std::ios::binary | std::ios::trunc);
		if (!out.is_open())
		{
			std::cout << "Error: unable to write text file " << XScript::Utils::ws2s(g_textExportFile) << std::endl;
			return false;
		}
		out.write(bytes.data(), bytes.size());
	}
	if (!VFSHelper_CompressPck(g_textExportFile.c_str()))
	{
		std::cout << "Error: unable to pack text file as .pck" << std::endl;
		return false;
	}
	std::cout << "\tText file " << XScript::Utils::ws2s(g_textExportFile) << ": " << added << " added, " << replaced << " replaced, " << unchanged << " unchanged";
	if (textPrefix > 0)
		std::cout << " (page ids prefixed with " << textPrefix << ")";
	std::cout << std::endl;
	return true;
}

bool compileScriptFile(const std::wstring& filename, const std::wstring& out)
{
	if (!g_scriptData)
		throw std::runtime_error("Unable to Compile script, No game data loaded");

	// load the script parser
	XScript::CScriptParser parser(g_scriptData);
	parser.setTextExport(!g_textExportFile.empty());
	parser.setGlobalIncludes(g_globalIncludes);
	parser.setIncludeDirs(g_includeDirs);
	parser.setIgnoredWarnings(g_ignoredWarnings);

	// Pass 1: pre-pass — collect sub variable types into _subVariables so the
	// real pass can merge them at gosub call sites and suppress false-positive
	// "variable not initialised" warnings for variables set inside subs.
	parser.addCurrentFile(filename);
	std::vector<std::wstring> srcLines;
	if (!parser.loadSourceLines(filename, srcLines))
		throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Unable to open script file: ", filename)).c_str());
	{
		int iLine = 0;
		parseGlobalIncludes(parser, true);
		for (const auto& l : srcLines)
		{
			++iLine;
			parser.prePassLine(iLine, l);
		}
	}
	parser.resetForRealPass();

	// Pass 2: real compile pass.
	std::wstring line;
	int iLine = 0;
	parseGlobalIncludes(parser, false);
	for (const auto& l : srcLines)
	{
		line = l;
		++iLine;
		if (!parser.parseLine(iLine, line))
			break;

	}
	parser.removeCurrentFile();

	if (!parser.errorData().empty())
	{
		displayError(parser, line);
		return false;
	}

	if (!parser.finalise())
	{
		displayError(parser, line);
		return false;
	}

	if (parser.hasWarnings())
		displayWarnings(parser);
	if (hasErrorWarnings(parser))
		return false;

	XScript::CScript* script = parser.currentScript();
	if (script->save(out, g_scriptData->functionData()))
	{
		// If the output file has a .pck extension, compress it in-place
		if (!VFSHelper_CompressPck(out.c_str()))
		{
			std::cout << "Error: unable to pack output file as .pck" << std::endl;
			return false;
		}
		return exportScriptTexts(parser);
	}

	return false;
}

bool compileScriptFile(const std::string& filename, const std::string& out)
{
	return compileScriptFile(XScript::Utils::s2ws(filename), XScript::Utils::s2ws(out));
}

bool compileScriptFile(const std::wstring& filename, const std::wstring& out, const std::vector<std::wstring>& defines)
{
	if (!g_scriptData)
		throw std::runtime_error("Unable to Compile script, No game data loaded");

	XScript::usedIncludeFiles().clear();
	XScript::CScriptParser parser(g_scriptData);
	parser.setTextExport(!g_textExportFile.empty());
	parser.setGlobalIncludes(g_globalIncludes);
	parser.setIncludeDirs(g_includeDirs);
	parser.setIgnoredWarnings(g_ignoredWarnings);
	for (const auto& d : defines)
		parser.addDefine(d);

	// Pass 1: pre-pass — collect sub variable types into _subVariables.
	parser.addCurrentFile(filename);
	std::vector<std::wstring> srcLines;
	if (!parser.loadSourceLines(filename, srcLines))
		throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Unable to open script file: ", filename)).c_str());
	{
		int iLine = 0;
		parseGlobalIncludes(parser, true);
		for (const auto& l : srcLines)
		{
			++iLine;
			parser.prePassLine(iLine, l);
		}
	}
	parser.resetForRealPass();

	// Pass 2: real compile pass.
	std::wstring line;
	int iLine = 0;
	parseGlobalIncludes(parser, false);
	for (const auto& l : srcLines)
	{
		line = l;
		++iLine;
		if (!parser.parseLine(iLine, line))
			break;
	}
	parser.removeCurrentFile();

	if (!parser.errorData().empty())
	{
		displayError(parser, line);
		return false;
	}

	if (!parser.finalise())
	{
		displayError(parser, line);
		return false;
	}

	if (parser.hasWarnings())
		displayWarnings(parser);
	if (hasErrorWarnings(parser))
		return false;

	XScript::CScript* script = parser.currentScript();
	if (!script->save(out, g_scriptData->functionData()))
		return false;

	// If the output file has a .pck extension, compress it in-place
	if (!VFSHelper_CompressPck(out.c_str()))
	{
		std::cout << "Error: unable to pack output file as .pck" << std::endl;
		return false;
	}
	return exportScriptTexts(parser);
}

bool compileScriptFile(const std::string& filename, const std::string& out, const std::vector<std::string>& defines)
{
	std::vector<std::wstring> wdefines;
	for (const auto& d : defines)
		wdefines.push_back(XScript::Utils::s2ws(d));
	return compileScriptFile(XScript::Utils::s2ws(filename), XScript::Utils::s2ws(out), wdefines);
}


bool decompileScriptFile(const std::wstring& filename, const std::wstring& output)
{
	if (!g_scriptData)
		throw std::runtime_error("Unable to Compile script, No game data loaded");

	XScript::ScriptRead reader(g_scriptData);

	bool success = reader.read(filename);
	if (success)
		success = reader.write(output);
	return success;
}

bool decompileScriptFile(const std::string& filename, const std::string& output)
{
	return decompileScriptFile(XScript::Utils::s2ws(filename), XScript::Utils::s2ws(output));
}

bool decompileScriptFile(const std::wstring& filename, const std::wstring& output, bool useNamespace)
{
	if (!g_scriptData)
		throw std::runtime_error("Unable to decompile script, No game data loaded");

	XScript::ScriptRead reader(g_scriptData);
	reader.setUseNamespace(useNamespace);

	bool success = reader.read(filename);
	if (success)
		success = reader.write(output);
	return success;
}

bool decompileScriptFile(const std::string& filename, const std::string& output, bool useNamespace)
{
	return decompileScriptFile(XScript::Utils::s2ws(filename), XScript::Utils::s2ws(output), useNamespace);
}
bool loadData(const std::wstring& dataFile)
{
	if (g_scriptData)
		delete g_scriptData;
	g_scriptData = new XScript::CScriptData();
	return g_scriptData->loadData(dataFile);
}
bool loadData(const std::string& dataFile)
{
	return loadData(XScript::Utils::s2ws(dataFile));
}

bool loadXmlData(const std::wstring& filename, const std::wstring& output)
{
	if (g_scriptData)
		delete g_scriptData;
	g_scriptData = new XScript::CScriptData();
	bool success = g_scriptData->readXMLData(filename);
	if (success)
		success = g_scriptData->saveData(output);
	return success;
}

bool loadXmlData(const std::string& filename, const std::string& output)
{
	return loadXmlData(XScript::Utils::s2ws(filename), XScript::Utils::s2ws(output));
}

// ── Script file scanner ───────────────────────────────────────────────────────
// Parses .xs (v0.8) and .xml (legacy) script files in workingDir to extract
// argument types and return types from function main() headers, registers them
// in g_scriptData, then re-saves the .dat so the VS Code extension can use them.

// Parse "function [ReturnType[|ReturnType2]] main(ParDef $var, ...)" from an
// .xs source file. Returns false if no function main() header is found.
static bool _parseXsHeader(const std::wstring& path, CScriptData::ScriptDef& def)
{
	def.fromXs = true;   // only called for .xs source files
	WIFSTREAM_OPEN(f, path);
	if (!f.is_open()) return false;
	f.imbue(std::locale(std::locale(), new std::codecvt_utf8<wchar_t>));

	std::wstring line;
	while (std::getline(f, line))
	{
		// Strip leading whitespace
		size_t start = line.find_first_not_of(L" \t\r\n");
		if (start == std::wstring::npos) continue;
		line = line.substr(start);

		// "#DESCRIPTION "text"" directive — the script's description for the reference/data file
		if (line.size() > 12 && line.compare(0, 12, L"#DESCRIPTION") == 0)
		{
			size_t q1 = line.find(L'"');
			size_t q2 = line.rfind(L'"');
			if (q1 != std::wstring::npos && q2 > q1)
				def.description = line.substr(q1 + 1, q2 - q1 - 1);
			continue;
		}

		// Look for "function" keyword
		if (line.substr(0, 8) != L"function") continue;
		line = line.substr(8);

		// Clear return types for this function — don't carry over from previous functions
		def.returnTypes.clear();

		// Skip whitespace
		start = line.find_first_not_of(L" \t");
		if (start == std::wstring::npos) continue;
		line = line.substr(start);

		// Skip optional return type(s) — keep consuming tokens until we find
		// one that is immediately followed by '(' (i.e. the function name).
		// If that name isn't "main", skip this whole line.
		std::wstring funcName;
		while (!line.empty())
		{
			size_t end = line.find_first_of(L" \t(");
			if (end == std::wstring::npos) { funcName = line; line.clear(); break; }
			std::wstring token = line.substr(0, end);
			// Skip whitespace after token to find what follows
			size_t next = line.find_first_not_of(L" \t", end);
			if (next == std::wstring::npos) break;
			if (line[next] == L'(')
			{
				// token is the function name
				funcName = token;
				line = line.substr(next + 1); // skip past '('
				break;
			}
			// token is a return type — try to parse it
			// the types may be joined without spaces: DATATYPE_STATION|DATATYPE_SHIP
			for (size_t tp = 0; tp <= token.size(); )
			{
				size_t bar = token.find(L'|', tp);
				if (bar == std::wstring::npos) bar = token.size();
				std::wstring one = token.substr(tp, bar - tp);
				tp = bar + 1;
				if (one.empty()) continue;
				const ConstantData* dtConst = g_scriptData->findConstant(one);
				if (dtConst && dtConst->type() == DataTypes::DataType)
					def.returnTypes.insert(static_cast<DataTypes>(dtConst->id()));
			}
			// Advance past '|' separators and whitespace
			line = line.substr(end);
			start = line.find_first_not_of(L" \t|");
			if (start == std::wstring::npos) { line.clear(); break; }
			line = line.substr(start);
		}

		// Only process "main"
		if (funcName != L"main") continue;

		// .xs source: no declared return type means the script returns nothing (null)
		if (def.returnTypes.empty())
			def.returnTypes.insert(DataTypes::Null);

		// line is already positioned just after the opening '('.
		// Split the parameter list on top-level commas up to the closing ')', ignoring
		// anything inside "description" strings (which may contain commas or brackets).
		std::vector<std::wstring> rawParams;
		{
			std::wstring cur;
			bool closed = false;
			for (size_t i = 0; i < line.size() && !closed; i++)
			{
				wchar_t ch = line[i];
				if (ch == L'"')
				{
					cur += ch;
					for (i++; i < line.size() && line[i] != L'"'; i++)
					{
						if (line[i] == L'\\' && i + 1 < line.size())
							cur += line[i++];
						cur += line[i];
					}
					cur += L'"';
				}
				else if (ch == L')')
					closed = true;
				else if (ch == L',')
				{
					rawParams.push_back(cur);
					cur.clear();
				}
				else
					cur += ch;
			}
			if (!closed) continue;
			rawParams.push_back(cur);
		}

		// Each parameter: "[Type[|Type...]] $name [\"description\"]"
		for (std::wstring token : rawParams)
		{
			// Trim
			size_t s = token.find_first_not_of(L" \t");
			size_t e = token.find_last_not_of(L" \t\r\n");
			if (s == std::wstring::npos) continue;
			token = token.substr(s, e - s + 1);
			if (token.empty()) continue;

			// Peel off an optional trailing "description"
			std::wstring desc;
			if (token.back() == L'"')
			{
				size_t q = token.find(L'"');
				if (q != std::wstring::npos && q < token.size() - 1)
				{
					std::wstring quoted = token.substr(q + 1, token.size() - q - 2);
					for (size_t i = 0; i < quoted.size(); i++)
					{
						if (quoted[i] == L'\\' && i + 1 < quoted.size()) i++;
						desc += quoted[i];
					}
					token = token.substr(0, q);
					size_t te = token.find_last_not_of(L" \t");
					token = (te == std::wstring::npos) ? L"" : token.substr(0, te + 1);
				}
			}
			if (token.empty()) continue;

			CScriptData::ScriptArgDef arg;
			arg.pardef = ParDef::Unknown;
			arg.desc = desc;

			// Check if first character is '$' — no pardef type, default to VALUE (id=9)
			if (token[0] == L'$')
			{
				arg.pardef = static_cast<ParDef>(9); // VALUE
				arg.name   = token;
			}
			else
			{
				// Split into "ParDefType[|ParDefType...] $name" — the name is the last
				// whitespace-separated word, everything before it is the type list
				size_t sp = token.find_last_of(L" \t");
				if (sp == std::wstring::npos) continue;
				std::wstring typeList = token.substr(0, sp);
				std::wstring varName  = token.substr(sp + 1);

				bool first = true, ok = true;
				std::wstringstream ts(typeList);
				std::wstring typeCode;
				while (std::getline(ts, typeCode, L'|'))
				{
					size_t a = typeCode.find_first_not_of(L" \t");
					size_t e = typeCode.find_last_not_of(L" \t");
					if (a == std::wstring::npos) { ok = false; break; }
					typeCode = typeCode.substr(a, e - a + 1);

					const ParDefData* pd = g_scriptData->findParDefData(typeCode);
					if (!pd) { ok = false; break; } // unknown pardef — skip this arg

					if (first)
					{
						arg.pardef = pd->id;
						first = false;
					}
					else
						arg.altPardefs.push_back(pd->id);
				}
				if (!ok || first)
					continue;
				arg.name = varName;
			}

			def.args.push_back(arg);
		}

		return true; // successfully parsed main header
	}
	return false;
}

// Parse SetArgument entries from the top of a compiled .xml script.
// Format: each argument is an sval array of [int pardefId, string desc].
static bool _parseXmlArguments(const std::wstring& path, CScriptData::ScriptDef& def)
{
	// Read file via VFSHelper so .pck files are transparently unpacked
	std::vector<wchar_t> wbuf;
	if (!VFSHelper_ReadFile(path.c_str(), wbuf))
		return false;
	if (wbuf.empty()) return false;

	// Helper to get attribute value
	auto attr = [](rapidxml::xml_node<wchar_t>* node, const wchar_t* name) -> std::wstring
	{
		if (!node) return L"";
		auto* a = node->first_attribute(name);
		return a ? std::wstring(a->value()) : L"";
	};

	// Helper: is this sval node an array?
	auto isArray = [&](rapidxml::xml_node<wchar_t>* node) -> bool
	{
		return node && attr(node, L"type") == L"array";
	};

	try
	{
		rapidxml::xml_document<wchar_t> doc;
		doc.parse<0>(wbuf.data());

		// X3 XML format: <script><codearray><sval type="array" ...> is the root array
		// Structure of root array children (in order):
		//   [0] string  — script name
		//   [1] int     — engine version
		//   [2] string  — description
		//   [3] int     — return type ID
		//   [4] int     — unknown
		//   [5] array   — variable names (string per entry)
		//   [6] array   — commands (we skip this)
		//   [7] array   — arguments: each child is [int pardefId, string desc]
		//   [8] array   — return lines (we skip this)

		rapidxml::xml_node<wchar_t>* scriptNode = doc.first_node(L"script");
		if (!scriptNode) return false;
		rapidxml::xml_node<wchar_t>* codearray = scriptNode->first_node(L"codearray");
		if (!codearray) return false;

		// Root element is the first sval of type array
		rapidxml::xml_node<wchar_t>* root = codearray->first_node(L"sval");
		if (!root || attr(root, L"type") != L"array") return false;

		// Collect top-level children
		std::vector<rapidxml::xml_node<wchar_t>*> children;
		for (auto* c = root->first_node(L"sval"); c; c = c->next_sibling(L"sval"))
			children.push_back(c);

		// [2] Script description
		if (children.size() > 2 && attr(children[2], L"type") == L"string")
			def.description = attr(children[2], L"val");

		// Need at least 8 children to have the arguments array at index 7
		if (children.size() < 8) return false;

		// [5] Variable names array
		std::vector<std::wstring> varNames;
		if (isArray(children[5]))
		{
			for (auto* v = children[5]->first_node(L"sval"); v; v = v->next_sibling(L"sval"))
				varNames.push_back(attr(v, L"val"));
		}

		// [7] Arguments array — each child is [int pardefId, string desc]
		// Not all scripts have arguments; if missing or not an array, just leave args empty.
		if (!isArray(children[7])) return true;

		int argIndex = 0;
		for (auto* argNode = children[7]->first_node(L"sval"); argNode; argNode = argNode->next_sibling(L"sval"), argIndex++)
		{
			if (attr(argNode, L"type") != L"array") continue;

			// First child: pardef id
			auto* pdNode = argNode->first_node(L"sval");
			if (!pdNode || attr(pdNode, L"type") != L"int") continue;
			int pardefId = XScript::Utils::toInt(attr(pdNode, L"val"));

			// Second child: description string
			std::wstring desc;
			auto* descNode = pdNode->next_sibling(L"sval");
			if (descNode && attr(descNode, L"type") == L"string")
				desc = attr(descNode, L"val");

			const ParDefData* pd = g_scriptData->getParDefData(static_cast<ParDef>(pardefId));
			if (!pd) continue;

			CScriptData::ScriptArgDef arg;
			arg.pardef = pd->id;
			arg.desc   = desc;
			// Match variable name by index from variables array
			if (argIndex < static_cast<int>(varNames.size()))
				arg.name = varNames[argIndex];
			def.args.push_back(arg);
		}

		if (def.returnTypes.empty())
			def.returnTypes.insert(DataTypes::Unknown);
	}
	catch (...) { return false; }

	return true;
}

// ── scan exclusions (library scripts) ────────────────────────────────────────
static std::vector<std::wstring> g_scanExcludes;

static std::wstring _normScanPath(const std::wstring& p)
{
	std::wstring r;
	for (wchar_t ch : p)
		r += (ch == L'\\') ? L'/' : static_cast<wchar_t>(towlower(ch));
	while (r.size() > 2 && r.compare(0, 2, L"./") == 0) r.erase(0, 2);
	return r;
}

void setScanExcludes(const std::vector<std::wstring>& files)
{
	g_scanExcludes.clear();
	for (const auto& f : files)
		if (!f.empty()) g_scanExcludes.push_back(_normScanPath(f));
}

static bool _isScanExcluded(const std::wstring& path)
{
	if (g_scanExcludes.empty()) return false;
	const std::wstring p = _normScanPath(path);
	for (const auto& e : g_scanExcludes)
	{
		if (e.back() == L'/')
		{
			// whole folder: the path contains it as a complete folder name
			size_t pos = p.find(e);
			if (pos != std::wstring::npos && (pos == 0 || p[pos - 1] == L'/')) return true;
			continue;
		}
		if (p == e) return true;
		if (p.size() > e.size() && p.compare(p.size() - e.size(), e.size(), e) == 0 && (e[0] == L'/' || p[p.size() - e.size() - 1] == L'/')) return true;
	}
	return false;
}

bool scanScriptFiles(const std::wstring& workingDir, const std::wstring& output)
{
	if (!g_scriptData)
		return false;

	std::wstring dir = workingDir.empty() ? L"." : workingDir;
	// Ensure no trailing backslash issues
	if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/')
		dir += L'\\';

	unsigned int found = 0;

	// ── Step 1: scan .xs files ────────────────────────────────────────────────
	std::set<std::wstring> xsNames; // base names of .xs files found (for dedup)
	{
		std::wstring pattern = dir + L"*.xs";
		_wfinddata_t fd;
		intptr_t h = _wfindfirst(pattern.c_str(), &fd);
		if (h != -1)
		{
			do
			{
				std::wstring fname(fd.name);
				if (_isScanExcluded(dir + fname)) continue;
				// Strip .xs extension to get the base script name
				std::wstring baseName = fname.substr(0, fname.size() - 3);
				xsNames.insert(baseName);

				CScriptData::ScriptDef def;
				def.name = baseName;

				_parseXsHeader(dir + fname, def); // fills return types + args; may return false if no main() found
				g_scriptData->addScript(def);     // always register — name is always set
				found++;
			}
			while (_wfindnext(h, &fd) == 0);
			_findclose(h);
		}
	}

	// ── Step 2: scan .xml and .pck files where no .xs exists ────────────────
	auto scanXmlOrPck = [&](const std::wstring& pattern, size_t extLen)
	{
		_wfinddata_t fd;
		intptr_t h = _wfindfirst(pattern.c_str(), &fd);
		if (h != -1)
		{
			do
			{
				std::wstring fname(fd.name);
				std::wstring baseName = fname.substr(0, fname.size() - extLen);
				// Skip if we already have a .xs version, or already registered this base name
				if (xsNames.find(baseName) != xsNames.end()) continue;

				CScriptData::ScriptDef def;
				def.name = baseName;

				if (_parseXmlArguments(dir + fname, def))
				{
					g_scriptData->addScript(def);
					xsNames.insert(baseName); // prevent .xml and .pck both registering same script
					found++;
				}
			}
			while (_wfindnext(h, &fd) == 0);
			_findclose(h);
		}
	};
	scanXmlOrPck(dir + L"*.xml", 4);
	scanXmlOrPck(dir + L"*.pck", 4);

	std::cout << "\tRegistered " << found << " script definition(s)" << std::endl;

	// Re-save the .dat with the new SCRIPTS section — skipped when output is
	// empty, which signals memory-only mode (e.g. during compile).
	if (output.empty())
		return true;
	return g_scriptData->saveData(output);
}

bool scanScriptFiles(const std::vector<std::wstring>& dirs, const std::wstring& output)
{
	if (!g_scriptData)
		return false;

	unsigned int totalFound = 0;
	std::set<std::wstring> xsNames; // global dedup set across all directories

	// the number of files to look at, for the progress
	unsigned long scanTotal = 0, scanDone = 0;
	for (size_t d = 0; d < dirs.size(); ++d)
	{
		std::wstring dir = dirs[d].empty() ? L"." : dirs[d];
		if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/')
			dir += L'\\';
		for (const wchar_t* ext : { L"*.xs", L"*.xml", L"*.pck" })
		{
			_wfinddata_t cfd;
			intptr_t ch = _wfindfirst((dir + ext).c_str(), &cfd);
			if (ch != -1)
			{
				do { ++scanTotal; } while (_wfindnext(ch, &cfd) == 0);
				_findclose(ch);
			}
		}
	}
	xscriptLibProgress(L"scan-scripts", L"", 0, 1, 0, scanTotal);

	for (size_t d = 0; d < dirs.size(); ++d)
	{
		std::wstring dir = dirs[d].empty() ? L"." : dirs[d];
		if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/')
			dir += L'\\';

		// ── Step 1: .xs files ────────────────────────────────────────────────
		{
			std::wstring pattern = dir + L"*.xs";
			_wfinddata_t fd;
			intptr_t h = _wfindfirst(pattern.c_str(), &fd);
			if (h != -1)
			{
				do
				{
					std::wstring fname(fd.name);
					xscriptLibProgress(L"scan-scripts", fname, 0, 1, ++scanDone, scanTotal);
					if (_isScanExcluded(dir + fname)) continue;
					std::wstring baseName = fname.substr(0, fname.size() - 3);
					xsNames.insert(baseName);

					CScriptData::ScriptDef def;
					def.name = baseName;
					_parseXsHeader(dir + fname, def); // fills return types + args; may return false if no main() found
					g_scriptData->addScript(def);     // always register — name is always set
					totalFound++;
				}
				while (_wfindnext(h, &fd) == 0);
				_findclose(h);
			}
		}

		// ── Step 2: .xml and .pck files where no .xs exists ─────────────────
		auto scanXmlOrPck = [&](const std::wstring& pattern, size_t extLen)
		{
			_wfinddata_t fd;
			intptr_t h = _wfindfirst(pattern.c_str(), &fd);
			if (h != -1)
			{
				do
				{
					std::wstring fname(fd.name);
					xscriptLibProgress(L"scan-scripts", fname, 0, 1, ++scanDone, scanTotal);
					std::wstring baseName = fname.substr(0, fname.size() - extLen);
					if (xsNames.find(baseName) != xsNames.end()) continue;

					CScriptData::ScriptDef def;
					def.name = baseName;
					if (_parseXmlArguments(dir + fname, def))
					{
						g_scriptData->addScript(def);
						xsNames.insert(baseName); // prevent .xml and .pck both registering same script
						totalFound++;
					}
				}
				while (_wfindnext(h, &fd) == 0);
				_findclose(h);
			}
		};
		scanXmlOrPck(dir + L"*.xml", 4);
		scanXmlOrPck(dir + L"*.pck", 4);
	}

	xscriptLibProgress(L"scan-scripts", L"", 0, 1, scanTotal, scanTotal, true);
	std::cout << "\tRegistered " << totalFound << " script definition(s)" << std::endl;

	if (output.empty())
		return true;
	return g_scriptData->saveData(output);
}

bool exportUDL(const std::wstring& udlFile, const std::wstring& autoFile)
{
	if (!g_scriptData)
		throw std::runtime_error("Unable to export UDL file, No game data loaded");

	XScript::XScriptUDL exporter(g_scriptData);
	if (exporter.writeUDL(udlFile))
	{
		if (exporter.writeAutoComplete(autoFile))
			return true;
	}

	return false;
}
bool exportUDL(const std::string& udlFile, const std::string& autoFile)
{
	return exportUDL(XScript::Utils::s2ws(udlFile), XScript::Utils::s2ws(autoFile));
}

// ── viewData (with --data: filter support) ────────────────────────────────────
// Resolve a --data: filter token to one or more canonical section names.
// Returns true if the token was recognised (raw name or alias).
// Appended section names are always upper-case and match what CScriptData::viewData expects.
static bool _resolveDataFilter(const std::string& token, std::vector<std::string>& out)
{
    // Aliases — friendly names that expand to one or more raw section names
    static const std::vector<std::pair<std::string, std::vector<std::string>>> aliases =
    {
        { "functions",   { "GFUNC", "OFUNC", "NSFUNC", "SFUNC", "OTFUNC", "GALIAS" } },
        { "datatypes",   { "DATATYPE" } },
        { "constants",   { "CONSTANTS", "CONSTANTNS" } },
        { "constgroups", { "CONSTGROUP" } },
        { "pardefs",     { "PARDEF" } },
        { "properties",  { "PROPERTIES" } },
        { "macros",      { "MACRO" } },
        { "scripts",     { "SCRIPTS" } },
        { "wares",       { "WARES" } },
        { "races",       { "RACES" } },
        { "gamedata",    { "GAMEDATA" } },
    };

    // Raw section names (all upper-case)
    static const std::vector<std::string> rawNames =
    {
        "GAMEDATA", "DATATYPE", "PARDEF", "WARES", "CONSTGROUP", "CONSTANTNS",
        "CONSTANTS", "OBJCMDS", "GFUNC", "GALIAS", "NSFUNC", "OFUNC", "SFUNC",
        "SPECIALKEY", "OTFUNC", "RACES", "PROPERTIES", "CUSTOM", "MACRO", "SCRIPTS", "CATEGORY"
    };

    // Check aliases first (lower-case match)
    std::string lower = token;
    for (auto& c : lower) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    for (const auto& alias : aliases)
    {
        if (alias.first == lower)
        {
            for (const auto& s : alias.second)
                out.push_back(s);
            return true;
        }
    }

    // Check raw names (case-insensitive upper-case match)
    std::string upper = token;
    for (auto& c : upper) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
    for (const auto& raw : rawNames)
    {
        if (raw == upper)
        {
            out.push_back(raw);
            return true;
        }
    }

    return false; // unrecognised
}

bool viewData(const std::wstring& dataFile, const std::vector<std::wstring>& filters, bool verbose)
{
    // Convert wide filters to narrow for _resolveDataFilter
    std::vector<std::string> narrowFilters;
    for (const auto& f : filters)
        narrowFilters.push_back(XScript::Utils::ws2s(f));

    return viewData(XScript::Utils::ws2s(dataFile), narrowFilters, verbose);
}

bool viewData(const std::string& dataFile, const std::vector<std::string>& filters, bool verbose)
{
    // Resolve filter tokens → canonical section name set
    std::vector<std::string> sections;
    for (const auto& token : filters)
    {
        if (!_resolveDataFilter(token, sections))
            std::cout << "Warning: unknown --data: filter '" << token << "' — ignored." << std::endl;
    }

    // Deduplicate while preserving order
    std::vector<std::string> unique;
    for (const auto& s : sections)
    {
        bool found = false;
        for (const auto& u : unique)
            if (u == s) { found = true; break; }
        if (!found)
            unique.push_back(s);
    }

    XScript::CScriptData tmp;
    return tmp.viewData(XScript::Utils::s2ws(dataFile), unique, verbose);
}

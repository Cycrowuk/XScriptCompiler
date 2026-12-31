#include "pch.h"
#include <cwctype>
#include "linux_wfile.h"
#include "CScriptParser.h"
#include <fstream>

#include "CScript.h"
#include "CScriptData.h"
#include "ParseSymbol.h"

#include <sstream>
#include <functional>
#include <set>
#include <algorithm>
#include "ParseFunction.h"
#include "ParseBrackets.h"
#include "ParseCondition.h"
#include "ParseExpression.h"
#include "ParseOperator.h"
#include "ParseArguments.h"
#include "ParseMacro.h"
#include "ParseFail.h"
#include "ParseArray.h"
#include "ParseInteger.h"
#include "ParseConstant.h"
#include "ParseString.h"
#include "ParseKeyword.h"
#include "ParseVariable.h"
#include "ParseNull.h"
#include "ParseLabel.h"
#include "ParseNamespace.h"
#include "ParseProperty.h"
#include "ParseDefine.h"

using namespace XScript;


std::wstring CombineStrings(const std::wstring& str1, const std::wstring& str2)
{
	std::wstringstream strm;
	strm << str1 << str2;
	return strm.str();
}

/////////////////////////////////////////////////////////////////////////////////////////

CScriptParser::CScriptParser(const CScriptData* data) :
	_currentScript(NULL),
	_data(data),
	_generatedVariables(0),
	_whileGeneratedVariables(0),
	_isInComment(false),
	_prePassMode(false),
	_subEndedOnLine(false),
	_inLineContinuation(false),
	_prePassDepth(0),
	_pVariables(&_variables)
{
	_currentScript = new CScript(data);
}

CScriptParser::~CScriptParser()
{
	if (_currentScript)
		delete _currentScript;
	_clearData();

}

/////////////////////////////////////////////////////////////////////////////////////////
// Statics

BaseParse* CScriptParser::CopyParse(const BaseParse* parse)
{
	BaseParse* newParse = NULL;

	switch (parse->type())
	{
	case ParseType::Keyword:
		newParse = new ParseKeyword(*dynamic_cast<const ParseKeyword*>(parse));
		break;
	case ParseType::Symbol:
		newParse = new ParseSymbol(*dynamic_cast<const ParseSymbol*>(parse));
		break;
	case ParseType::Operator:
		newParse = new ParseOperator(*dynamic_cast<const ParseOperator*>(parse));
		break;
	case ParseType::Condition:
		newParse = new ParseCondition(*dynamic_cast<const ParseCondition*>(parse));
		break;
	case ParseType::Constant:
		newParse = new ParseConstant(*dynamic_cast<const ParseConstant*>(parse));
		break;
	case ParseType::Integer:
		newParse = new ParseInteger(*dynamic_cast<const ParseInteger*>(parse));
		break;
	case ParseType::String:
		newParse = new ParseString(*dynamic_cast<const ParseString*>(parse));
		break;
	case ParseType::Variable:
		newParse = new ParseVariable(*dynamic_cast<const ParseVariable*>(parse));
		break;
	}

	if (newParse)
		newParse->setFromParse(parse);
	return newParse;
}

/////////////////////////////////////////////////////////////////////////////////////////


CScript* CScriptParser::currentScript() const
{
	return _currentScript;
}

const std::vector<const ParseFail*>& CScriptParser::errorData() const
{
	return _errors;
}

void CScriptParser::_clearData()
{
	for (auto itr = _errors.begin(); itr != _errors.end(); itr++)
		delete (*itr);
	for (auto itr = _currentDataList.begin(); itr != _currentDataList.end(); itr++)
		delete (*itr);
	for (auto itr = _createdData.begin(); itr != _createdData.end(); itr++)
		delete (*itr);
	for (auto itr = _defines.begin(); itr != _defines.end(); itr++)
		delete itr->second;
	_currentDataList.clear();
	_createdData.clear();
	_errors.clear();
	_warnings.clear();
	_defines.clear();
	for (void* p : _syntheticConstants)
		delete static_cast<ConstantData*>(p);
	_syntheticConstants.clear();
	_subVariables.clear();
	_subCalls.clear();
	_subEntryTypes.clear();
	_scriptReturnOverrides.clear();
	_scriptArgOverrides.clear();
	_scriptDefCache.clear();
	_currentSubLabel.clear();
	_subEndedOnLine = false;
	_inLineContinuation = false;
	_continuationText.clear();
	_macroStack.clear();
	_macroParseStack.clear();
	_prePassDepth = 0;
	_pVariables = &_variables;
	_conditionStack.clear();
	_pendingArrayCond = nullptr;
	_pendingArrayExpr = nullptr;
	_whileGeneratedVariables = 0;
	_createdExpressions.clear();
	_ifDefStack.clear();
	_inFunctionDef = false;
	_functionDefDepth = 0;
	_functionDefName.clear();
	_functionReturnTypes.clear();
	_anyLabelSeen = false;
	_inSubDef = false;
	_subDefDepth = 0;
	_mainCompleted = false;
	_pendingSubActions.clear();
	_deferredLabelNames.clear();
	_userFunctions.clear();
	_currentUserFunction.clear();
	_mangledToOriginal.clear();
}

bool CScriptParser::hasWarnings() const
{
	return !_warnings.empty();
}

const std::vector<Warnings>& CScriptParser::warnings() const
{
	return _warnings;
}


/////////////////////////////////////////////////////////////////////////////////////////

void CScriptParser::addCurrentFile(const std::wstring& file)
{
	_currentFile.push_back(file);
}

void CScriptParser::removeCurrentFile()
{
	_currentFile.pop_back();
}

void CScriptParser::addDefine(const std::wstring& name)
{
	// Create an empty (presence-only) define — same as writing #define NAME in the script.
	// The ParseKeyword is stored in _createdData so it gets cleaned up correctly.
	ParseKeyword* key = new ParseKeyword(name, name);
	ParseDefine* define = new ParseDefine(key);
	_createdData.push_back(key);
	_createdData.push_back(define);
	_defines[define->define()] = define;
}

std::wstring CScriptParser::resolveInclude(const std::wstring& name, const std::wstring& includingFile) const
{
	auto exists = [](const std::wstring& p)
	{
		WIFSTREAM_OPEN(probe, p);
		return probe.is_open();
	};
	auto isAbsolute = [](const std::wstring& p)
	{
		return !p.empty() && (p[0] == L'/' || p[0] == L'\\' || (p.size() > 1 && p[1] == L':'));
	};

	if (isAbsolute(name))
		return exists(name) ? name : std::wstring();

	size_t slash = includingFile.find_last_of(L"\\/");
	if (slash != std::wstring::npos)
	{
		std::wstring p = includingFile.substr(0, slash + 1) + name;
		if (exists(p))
			return p;
	}
	if (exists(name))
		return name;
	for (const auto& d : _includeDirs)
	{
		if (d.empty())
			continue;
		std::wstring p = d;
		if (p.back() != L'/' && p.back() != L'\\')
			p += L'/';
		p += name;
		if (exists(p))
			return p;
	}
	return std::wstring();
}

std::vector<std::wstring>& XScript::usedIncludeFiles()
{
	static std::vector<std::wstring> files;
	return files;
}

bool CScriptParser::includeFile(const std::wstring& filename)
{
	// A file given with --include is only included once, even when the script also has an #include for it
	if (!_globalIncludes.empty())
	{
		auto norm = [](std::wstring w)
		{
			for (auto& c : w)
				if (c == L'\\')
					c = L'/';
			while (w.compare(0, 2, L"./") == 0)
				w.erase(0, 2);
			return w;
		};
		auto sameFile = [](const std::wstring& a, const std::wstring& b)
		{
			if (a == b)
				return true;
			if (a.size() > b.size())
				return a.compare(a.size() - b.size() - 1, std::wstring::npos, L"/" + b) == 0;
			if (b.size() > a.size())
				return b.compare(b.size() - a.size() - 1, std::wstring::npos, L"/" + a) == 0;
			return false;
		};
		const std::wstring n = norm(filename);
		for (const auto& g : _globalIncludes)
		{
			if (!sameFile(n, norm(g)))
				continue;
			if (!_globalIncluded.insert(norm(g)).second)
				return true;
			break;
		}
	}

	// Detect circular includes — if this file is already in the stack, bail
	for (const auto& f : _currentFile)
	{
		if (f == filename)
		{
			ParseKeyword stub(filename, filename);
			_addError(ParseErrors::CircularInclude, &stub);
			return false;
		}
	}

	WIFSTREAM_OPEN(infile, filename);
	if (!infile.is_open())
	{
		// Emit an error — we don't have a parse node here so use a minimal stub
		ParseKeyword stub(filename, filename);
		_addError(ParseErrors::IncludeNotFound, &stub);
		return false;
	}

	addCurrentFile(filename);
	{
		// remember the file for includedFiles() (the compile cache of XScript Studio)
		auto& used = usedIncludeFiles();
		if (std::find(used.begin(), used.end(), filename) == used.end())
			used.push_back(filename);
	}

	infile.close();

	std::vector<std::wstring> srcLines;
	size_t diagBefore = _switchDiags.size();
	loadSourceLines(filename, srcLines);
	if (_prePassMode)
		_switchDiags.resize(diagBefore);	// reported by the real pass
	else
		flushSwitchDiagnostics();

	size_t lineNum = 0;
	bool ok = true;
	for (const auto& line : srcLines)
	{
		++lineNum;
		if (!parseLine(lineNum, line))
		{
			ok = false;
			break;
		}
	}

	removeCurrentFile();
	return ok;
}

bool CScriptParser::_expandMacro(const MacroData* macro, const std::vector<std::wstring>& argsIn, const std::vector<const BaseParse*>& argNodes, const std::vector<std::wstring>& body, size_t linePos, const std::wstring& sourceLine, const ParseMacro* macroNode, bool nestedDeferred)
{
	// Helper: substitute %ARG0%, %ARG1% etc. with the actual argument strings.
	// When %ARGn% is immediately followed by _ in the template (i.e. the arg is
	// being used as a variable name prefix to build a generated name like
	// %ARG1%_counter), append _<depth> to the substituted value so nested macro
	// calls that use the same array argument don't share temp variable names.
	// Use _macroParseStack depth for parse-time nesting, or _conditionStack depth for
	// deferred nested execution (where _macroParseStack is empty but the outer while
	// is already on _conditionStack).  This prevents temp variable name collisions
	// between outer and inner foreach expansions.
	const std::wstring depthStr = nestedDeferred
		? std::to_wstring(_conditionStack.size())
		: std::to_wstring(_macroParseStack.size());
	std::vector<std::wstring> args = argsIn;

	auto substitute = [&](const std::wstring& tmpl) -> std::wstring
		{
			std::wstring result = tmpl;
			for (size_t i = 0; i < args.size(); i++)
			{
				std::wstring placeholder = L"%ARG" + std::to_wstring(i) + L"%";
				size_t pos = 0;
				while ((pos = result.find(placeholder, pos)) != std::wstring::npos)
				{
					// If the placeholder is immediately followed by _ it is being used
					// as a variable name prefix — append _depth to keep it unique.
					bool isPrefix = (pos + placeholder.size() < result.size() &&
						result[pos + placeholder.size()] == L'_');
					std::wstring replacement = args[i] + (isPrefix ? L"_" + depthStr : L"");
					result.replace(pos, placeholder.size(), replacement);
					pos += replacement.size();
				}
			}
			return result;
		};

	// Set up macro call context — used by _addError/_addWarning to redirect
	// warnings about macro argument variables back to this call site.
	// Save previous context to support nested macro expansion.
	const BaseParse* prevMacroCallNode = _macroCallNode;
	std::vector<std::wstring> prevMacroCallArgNames = _macroCallArgNames;
	std::vector<const BaseParse*> prevMacroCallArgNodes = _macroCallArgNodes;

	ParseKeyword* callNode = new ParseKeyword(sourceLine, sourceLine);
	callNode->setLinePosition(linePos);
	callNode->setFile(_currentFile.empty() ? L"" : _currentFile.back());
	callNode->setPosition(0, sourceLine.size());

	_macroCallNode = callNode;
	_macroCallArgNames = args;
	_macroCallArgNodes = argNodes;

	// The statements in front of the macro ("if ($x) {") are put in front of the first expanded line,
	// and call arguments are evaluated into temp variables AFTER them, so the call runs inside that
	// block. Both must run with the macro call context set: the block depth scan in _parseDataList
	// is skipped while _macroCallNode is set, otherwise the { of the prefix would be counted twice.
	// Statements that stood in front of the macro keyword are run together with the first
	// expanded line, so they come out in front of the macro and keep their own block.
	if (macroNode && !nestedDeferred && !macroNode->prefix().empty())
	{
		const auto& pre = macroNode->prefix();
		_currentDataList.insert(_currentDataList.begin(), pre.begin(), pre.end());
		const_cast<ParseMacro*>(macroNode)->clearPrefix();
	}

	// Arguments that are calls (e.g. foreach($w in getWrecks())) can't be pasted
	// textually into the template: names such as %ARG1%_counter would be built
	// from the call text, and the call would be re-evaluated on every use.
	// Evaluate the call once into a generated variable and pass that instead.
	if (!_prePassMode)
	{
		for (size_t i = 0; i < args.size(); i++)
		{
			const std::wstring& a = args[i];
			if (a.empty() || a[0] == L'"' || a.find(L'(') == std::wstring::npos)
				continue;
			std::wstring tmpName = L"$macro.arg" + depthStr + L"_" + std::to_wstring(linePos) + L"_" + std::to_wstring(i);
			if (!parseLine(linePos, tmpName + L" = " + a + L";"))
			{
				_macroCallNode = prevMacroCallNode;
				_macroCallArgNames = prevMacroCallArgNames;
				_macroCallArgNodes = prevMacroCallArgNodes;
				return false;
			}
			args[i] = tmpName;
		}
	}
	_macroCallArgNames = args; // the arguments after the calls were replaced by temp variables

	// For top-level (non-nested) macro expansion, the routine emits:
	//   Expression(funcArgs assign) → Expression(while) → StartBlock({) →
	//   Expression(inner macro while) → BlockCommands(macroNode) → EndBlock(})
	//
	// Each Expression calls parseLine(), which eventually triggers _runDataList
	// via the ';' flush path in _parseDataList, clearing _currentDataList.
	// This means the while condition gets processed in one _runDataList call,
	// and the {/macroNode/} end up in a SEPARATE _runDataList call — so when
	// the } pops _conditionStack, the while is already gone, making continue/break fail.
	//
	// Fix: collect the block-structured items ({, macroNode, }) into a deferred
	// list.  After the loop, append the deferred items to _currentDataList so
	// they are processed together with whatever the last parseLine left there,
	// OR immediately flush them together if _currentDataList is currently empty
	// (meaning the while was already flushed by a parseLine inside the loop).
	//
	// For nested expansion (_macroParseStack non-empty + isBlock), route as before
	// into the outer macro's items — the nesting logic is unchanged.

	// Items deferred from StartBlock/BlockCommands/EndBlock for top-level expansion.
	std::vector<const BaseParse*> _deferredBlockItems;

	// Set by EndBlock when nestedDeferred=true: emit closing } AFTER the deferred body runs.
	bool _deferredEndBlock = false;
	size_t _deferredEndBlockLinePos = 0;

	bool anyError = false;
	// Iterate with index so we can peek at the next routine line.
	const auto& routine = macro->routine;
	for (size_t rlineIdx = 0; rlineIdx < routine.size(); rlineIdx++)
	{
		const MacroRoutineLine& rline = routine[rlineIdx];
		bool ok = true;
		switch (rline.type)
		{
		case MacroRoutineLine::Type::Expression:
		{
			std::wstring expanded = substitute(rline.text);

			// Substitute $0, $1 etc. using FunctionArgument entries
			// Each $N is replaced with a generated temp variable that holds the
			// result of calling the specified function with the specified argument
			if (!rline.funcArgs.empty())
			{
				for (size_t fi = 0; fi < rline.funcArgs.size(); fi++)
				{
					const MacroRoutineLine::FuncArg& fa = rline.funcArgs[fi];
					const Function* fn = _data->getFunction(fa.funcId);
					if (!fn) continue;

					// Build the function call string: funcName(arg)
					std::wstring callArg;
					if (fa.argPos >= 0 && fa.argPos < static_cast<int>(args.size()))
						callArg = args[fa.argPos];

					// Generate a unique temp variable name, qualified by nesting depth
					// so nested macros don't clobber each other's temp variables.
					std::wstring tempVar = L"$_macro_" + fn->name + L"_" +
						depthStr + L"_" + std::to_wstring(fi);

					// Emit: $tempVar = funcName(arg);
					std::wstring assignLine = tempVar + L" = " + fn->name + L"(" + callArg + L");";
					if (!parseLine(0, assignLine))
						return false;

					// Replace $N in expanded with the temp variable
					std::wstring placeholder = L"$" + std::to_wstring(fi);
					size_t pos = 0;
					while ((pos = expanded.find(placeholder, pos)) != std::wstring::npos)
					{
						expanded.replace(pos, placeholder.size(), tempVar);
						pos += tempVar.size();
					}
				}
			}

			// Determine if semicolon is needed
			bool needsSemicolon = !expanded.empty()
				&& expanded.back() != L';'
				&& expanded.back() != L'{'
				&& expanded.back() != L'}';
			if (needsSemicolon)
			{
				std::wstring trimmed = expanded;
				size_t first = trimmed.find_first_not_of(L" \t");
				if (first != std::wstring::npos)
				{
					std::wstring word;
					size_t pos = first;
					while (pos < trimmed.size() && iswalpha(trimmed[pos]))
						word += trimmed[pos++];
					if (word == L"while" || word == L"whilenot" ||
						word == L"if" || word == L"ifnot" ||
						word == L"else")
						needsSemicolon = false;
				}
			}
			if (needsSemicolon)
				expanded += L";";
			ok = parseLine(linePos, expanded);

			// KEY FIX: if the NEXT routine line is a StartBlock and this is a
			// top-level expansion (not nested inside an outer macro's body collection),
			// mark the while condition we just added to _currentDataList as isBlock=true
			// NOW — before any further parseLine (e.g. the inner foreach's counter
			// assignment) can flush _currentDataList and lose the while expression.
			// Without this, the while is processed in single-line mode (no isBlock),
			// the conditionStack entry is popped immediately, and continue/break fail.
			if (ok &&
				(rlineIdx + 1 < routine.size()) &&
				(routine[rlineIdx + 1].type == MacroRoutineLine::Type::StartBlock))
			{
				// Mark the most-recent pending expression with a condition as a block.
				// This applies both at top-level AND when nested inside an outer macro body
				// (e.g. if(...) { inside a while(TRUE) { ... }).  setBlock(true) is
				// idempotent, so calling it on an already-marked condition is harmless.
				bool markedInDataList = false;
				for (int i = static_cast<int>(_currentDataList.size()) - 1; i >= 0; --i)
				{
					const BaseParse* item = _currentDataList[i];
					if (item->type() == ParseType::Expression)
					{
						const ParseExpression* expr = dynamic_cast<const ParseExpression*>(item);
						if (expr && expr->condition())
						{
							const_cast<ParseCondition*>(
								dynamic_cast<const ParseCondition*>(expr->condition())
							)->setBlock(true);
							markedInDataList = true;
							break;
						}
					}
				}
				// Fallback: if the condition was already flushed to _functions (e.g. the
				// if-expression was expanded from a nested macro routine and went through
				// _parseDataList→_runDataList before this KEY FIX runs), mark it there.
				if (!markedInDataList && _currentScript)
					_currentScript->forceLastConditionBlock();
			}
			break;
		}
		case MacroRoutineLine::Type::StartBlock:
		{
			if (!_macroParseStack.empty() && _macroParseStack.back()->isBlock())
			{
				// Nested: add { to the outer macro's items for depth tracking.
				ParseSymbol* startBrace = new ParseSymbol(sourceLine, L"{");
				startBrace->setData(L"{");
				startBrace->setLinePosition(linePos);
				startBrace->setFile(_currentFile.empty() ? L"" : _currentFile.back());
				_macroParseStack.back()->addItem(startBrace);
			}
			else
			{
				// Top-level: _currentDataList holds raw while tokens [while, (, ..., )].
				// Do NOT flush now with a lone ';' — that leaves a trailing empty
				// ParseExpression after while+{ which fails _checkExpressionValidity.
				//
				// Instead, just append '{' to _currentDataList and do nothing else.
				// The NEXT inner-block Expression parseLine call (e.g. "$item = $arr[$i];")
				// will naturally flush _currentDataList as:
				//   [while, (, ..., ), {, $item, =, $arr, [, $i, ]]
				// _parseExpressions sees while+{ → setBlock(true), finalises the while
				// expression, then the "$item = ..." tokens fill the new expression —
				// no trailing empty expression, no error.  This mirrors exactly how
				// normal XScript source "while(...) { $item = ...;" works.
				if (!_currentDataList.empty())
				{
					ParseSymbol* startBrace = new ParseSymbol(sourceLine, L"{");
					startBrace->setData(L"{");
					startBrace->setLinePosition(linePos);
					startBrace->setFile(_currentFile.empty() ? L"" : _currentFile.back());
					_currentDataList.push_back(startBrace);
				}
				else
				{
				}
			}
			ok = true;
			break;
		}
		case MacroRoutineLine::Type::EndBlock:
		{
			if (!_macroParseStack.empty() && _macroParseStack.back()->isBlock())
			{
				// Nested: the closing } must be captured into the outer macro's items
				// so that _runDataList can close the while block when it processes the
				// outer macroNode->items() later (paired with the { added by StartBlock).
				ParseSymbol* endBrace = new ParseSymbol(sourceLine, L"}");
				endBrace->setData(L"}");
				endBrace->setLinePosition(linePos);
				endBrace->setFile(_currentFile.empty() ? L"" : _currentFile.back());
				_macroParseStack.back()->addItem(endBrace);
			}
			// The user-source } that closes the foreach body is consumed by _parseDataList's
			// depth-drain (line ~6283) before _expandMacro is called — it never reaches
			// _runParse as an EndBlock, so _conditionStack is never popped by that path.
			// We must ALWAYS emit the closing } ourselves — after the deferred body items
			// run so the body executes inside the while block — for both top-level and
			// nested-deferred expansions.
			_deferredEndBlock = true;
			_deferredEndBlockLinePos = linePos;
			ok = true;
			// Do NOT touch _functionDefDepth/_subDefDepth here — the depth scan
			// in _parseDataList is skipped during macro expansion (_macroCallNode != nullptr),
			// so those counters are unaffected by macro { } and need no correction here.
			break;
		}
		case MacroRoutineLine::Type::BlockCommands:
			// Push the macro node so _runDataList can insert the body items at this position.
			// The while-loop header and { have already been emitted by Expression/StartBlock
			// routine lines above; the } will be emitted by EndBlock below.
			// _runDataList runs macroNode->items() directly when it sees a ParseMacro node.
			if (macroNode)
			{
				if (!_macroParseStack.empty() && _macroParseStack.back()->isBlock())
					_macroParseStack.back()->addItem(macroNode);
				else
					_deferredBlockItems.push_back(macroNode);
			}
			ok = true;
			break;
		}
		if (!ok) anyError = true;
	}

	// Flush deferred block items (macroNode) for top-level expansion.
	// The while was already flushed (with isBlock=true) by the StartBlock handler.
	// Run macroNode now so the body executes while the while's _conditionStack
	// entry is still live — continue/break can find the While entry.
	// The closing } is NOT deferred here; it arrives from user source after
	// _expandMacro returns (top-level) or is already in macroNode->items() (nested).
	// Flush deferred body items.
	// _deferredBlockItems contains the current foreach's own ParseMacro node
	// (placed here by BlockCommands).  We run macroNode->items() directly —
	// the user body content — rather than re-expanding the macro, which would
	// cause infinite recursion.  Nested ParseMacro nodes within items() are
	// handled by _runDataList's ParseMacro handler which calls _expandMacro.
	if (!_deferredBlockItems.empty())
	{
		for (const BaseParse* deferredItem : _deferredBlockItems)
		{
			if (deferredItem->type() == ParseType::Macro)
			{
				const ParseMacro* deferredMacro = dynamic_cast<const ParseMacro*>(deferredItem);
				if (!deferredMacro->items().empty())
				{
					if (!_runDataList(deferredMacro->items(), true))
					{
						anyError = true;
						break;
					}
				}
			}
			else
			{
				// Non-macro deferred item: run directly
				const BaseParse* prev = nullptr;
				if (!_runParse(deferredItem, prev, nullptr, true, InlineState::Normal))
				{
					anyError = true;
					break;
				}
			}
		}
		// Emit the deferred EndBlock closing } NOW — after body items ran inside the while.
		if (_deferredEndBlock && !anyError)
		{
			if (!parseLine(_deferredEndBlockLinePos, L"}"))
				anyError = true;
		}
	}

	// Restore previous macro context (supports nested macro expansion)
	delete callNode;
	for (const BaseParse* node : argNodes)
		delete node; // delete cloned single-token argument nodes
	_macroCallNode = prevMacroCallNode;
	_macroCallArgNames = prevMacroCallArgNames;
	_macroCallArgNodes = prevMacroCallArgNodes;

	return !anyError;
}

BaseParse* CScriptParser::parseCondition(const std::wstring& line) const
{
	if (line == L"if")
		return new ParseCondition(line, Conditions::If);
	else if (line == L"ifnot")
		return new ParseCondition(line, Conditions::IfNot);
	else if (line == L"else")
		return new ParseCondition(line, Conditions::Else);
	else if (line == L"elseif")
		return new ParseCondition(line, Conditions::ElseIf);
	else if (line == L"elseifnot")
		return new ParseCondition(line, Conditions::ElseIfNot);
	else if (line == L"while")
		return new ParseCondition(line, Conditions::While);
	else if (line == L"whilenot")
		return new ParseCondition(line, Conditions::WhileNot);
	else if (line == L"not")
		return new ParseCondition(line, Conditions::Not);
	else if (line == L"START")
		return new ParseCondition(line, Conditions::Start);

	return NULL;
}

BaseParse* CScriptParser::parseConstant(const std::wstring& line) const
{
	// check if its a variable
	if (line[0] == '$')
	{
		const std::unordered_set<DataTypes>* dt = NULL;
		auto itr = _variables.find(line);
		if (itr != _variables.end())
			dt = &itr->second;
		return new ParseVariable(line, line, dt);
	}

	BaseParse* condition = parseCondition(line);
	if (condition)
		return condition;

	if (line == L"null")
		return new ParseNull(line);

	const ConstantData* c = _data->findConstant(line);
	if (c)
		return new ParseConstant(line, c);

	// _WARE_<id>: a ware the data file does not know, written by the decompiler as its number. It is used with that id
	// (a warning is given where it is used as an argument).
	if (line.size() > 6 && line.compare(0, 6, L"_WARE_") == 0 && line.find_first_not_of(L"0123456789", 6) == std::wstring::npos)
	{
		unsigned long wareId = 0;
		try { wareId = std::stoul(line.substr(6)); }
		catch (const std::exception&) { wareId = 0; }
		ConstantData* synthetic = new ConstantData(DataTypes::Ware, line, static_cast<unsigned int>(wareId));
		_syntheticConstants.push_back(static_cast<void*>(synthetic));
		return new ParseConstant(line, synthetic);
	}

	// Check whether the name matches a DataType's prefix pattern.
	// e.g. "SHIPCOMMAND_1000" matches a DataType with prefix "SHIPCOMMAND_",
	// and is accepted as a constant with numeric id 1000, using the DataType's
	// id as subtype — allowing custom mod commands without pre-defined entries.
	// Allocated on the heap; tracked in _syntheticConstants (as void* to avoid
	// including CScriptData.h in the parser header) and deleted in _clearData.
	unsigned int prefixId = 0;
	const DataTypeData* prefixDt = _data->findDatatypeByPrefix(line, prefixId);
	if (prefixDt)
	{
		// Use the prefix's actual DataType as the constant's type so the script
		// serialiser writes the correct sval type to the binary output.
		// Using DataTypes::Constant here causes the engine to misinterpret it
		// as a generic constant instead of e.g. DATATYPE_SHIPCOMMAND.
		ConstantData* synthetic = new ConstantData(prefixDt->id, line, prefixId, prefixDt->id);
		_syntheticConstants.push_back(static_cast<void*>(synthetic));
		return new ParseConstant(line, synthetic);
	}

	ParseFail* fail = new ParseFail(line, ParseErrors::UnknownConstant);
	fail->addData(line);

	return fail;
}

std::vector<const BaseParse*>::iterator CScriptParser::addBracket(std::vector<const BaseParse*>::iterator startItr, const std::vector<const BaseParse*>& list, ParseBrackets* currentBracket)
{
	currentBracket->setPosition((*startItr)->startingPos(), 0);

	auto itr = startItr;
	itr++;

	for (; itr != list.end(); itr++)
	{
		if ((*itr)->type() == ParseType::Symbol)
		{
			const ParseSymbol* symbol = dynamic_cast<const ParseSymbol*>(*itr);
			if (symbol->symbol() == SymbolType::OpenBracket)
			{
				ParseBrackets* brackets = new ParseBrackets(symbol->line());
				brackets->setFromParse(symbol);
				currentBracket->addParse(brackets);
				auto checkItr = addBracket(itr, list, brackets);

				delete symbol;
				if (checkItr == list.end())
				{
					ParseFail* fail = new ParseFail(currentBracket, ParseErrors::MissingBracket);
					_errors.push_back(fail);
					return checkItr;
				}
				itr = checkItr;
				delete* itr;
				continue;
			}
			else if (symbol->symbol() == SymbolType::Function)
			{
				ParseBrackets* brackets = new ParseBrackets(symbol->line());
				brackets->setFromParse(symbol);
				currentBracket->addParse(brackets);
				delete* itr;
				continue;
			}
			else if (symbol->symbol() == SymbolType::CloseBracket)
			{
				currentBracket->setPosition(currentBracket->startingPos(), (*itr)->endingPos());
				currentBracket->setData(currentBracket->line().substr(currentBracket->startingPos(), currentBracket->endingPos() - currentBracket->startingPos()));
				return itr;
			}
		}
		currentBracket->addParse(const_cast<BaseParse*>(*itr));
	}

	if (itr == list.end())
	{
		ParseFail* fail = new ParseFail(currentBracket, ParseErrors::MissingBracket);
		_errors.push_back(fail);
		return itr;
	}
	return itr;
}

bool CScriptParser::parseListBrackets(std::vector<const BaseParse*>& list)
{
	bool error = false;

	std::vector<const BaseParse*> oldList(list);
	list.clear();
	for (auto itr = oldList.begin(); itr != oldList.end(); itr++)
	{
		if (!error && (*itr)->type() == ParseType::Symbol)
		{
			const ParseSymbol* symbol = dynamic_cast<const ParseSymbol*>(*itr);
			if (symbol->symbol() == SymbolType::OpenBracket)
			{
				ParseBrackets* brackets = new ParseBrackets(symbol->line());
				brackets->setLinePosition(symbol->linePos());
				brackets->setFile(_currentFile.back());
				brackets->setPosition(symbol->startingPos(), symbol->endingPos());
				itr = addBracket(itr, oldList, brackets);
				delete symbol;
				list.push_back(brackets);
				if (itr == oldList.end())
					return false;
				delete* itr;
				continue;
			}
			else if (symbol->symbol() == SymbolType::Function)
			{
				ParseBrackets* brackets = new ParseBrackets(symbol->line());
				brackets->setLinePosition(symbol->linePos());
				brackets->setFile(_currentFile.back());
				list.push_back(brackets);
				delete* itr;
				continue;
			}
			else if (symbol->symbol() == SymbolType::CloseBracket)
			{
				ParseFail* fail = new ParseFail(symbol, ParseErrors::MissingStartBracket);
				_errors.push_back(fail);
				error = true;
			}
		}
		list.push_back(*itr);
	}

	return !error;
}

std::vector<const BaseParse*>::iterator CScriptParser::_parseEndArray(std::vector<const BaseParse*>& list, std::vector<const BaseParse*>::iterator startItr, ParseArray* arr)
{
	std::vector<const BaseParse*> internalList;
	const BaseParse* previous = NULL;
	for (auto itr = startItr; itr != list.end(); itr++)
	{
		const BaseParse* parse = *itr;
		if (parse->type() == ParseType::Symbol)
		{
			const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parse);
			if (sym->symbol() == SymbolType::OpenArray)
			{
				if (!previous || (previous->type() != ParseType::Function && previous->type() != ParseType::Variable))
				{
					ParseFail* fail = new ParseFail(sym, ParseErrors::InvalidVariable);
					_errors.push_back(fail);
					// Do not push to the outer list — we are inside _parseEndArray
					// which reads from the outer list but must not modify it.
					continue;
				}

				ParseArray* arr = new ParseArray(sym->line());
				arr->setLinePosition(sym->linePos());
				arr->setFile(_currentFile.back());
				arr->setPosition(sym->startingPos(), sym->endingPos());
				arr->setVariable(const_cast<BaseParse*>(previous));

				auto startItr = itr;
				itr = _parseEndArray(list, ++startItr, arr);
				if (itr == list.end())
				{
					delete arr;
					ParseFail* fail = new ParseFail(sym, ParseErrors::MissingEndArray);
					_errors.push_back(fail);
				}
				else
				{
					arr->setPosition(arr->startingPos(), (*itr)->endingPos());
					previous = arr;
					delete (*itr);
					delete sym;
					internalList.pop_back();
					internalList.push_back(arr);
					continue;
				}

			}
			else if (sym->symbol() == SymbolType::CloseArray)
			{
				if (internalList.size() == 0)
				{
					ParseFail* fail = new ParseFail(*startItr, ParseErrors::MissingArraySubscript);
					_errors.push_back(fail);
					return startItr;
				}
				else if (internalList.size() == 1)
				{
					if (internalList.front()->type() == ParseType::Brackets)
					{
						const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(internalList.front());
						ParseExpression* expr = new ParseExpression(brackets->line());
						expr->setFromParse(brackets);
						arr->setValue(expr);
						for (auto iItr = brackets->list().begin(); iItr != brackets->list().end(); iItr++)
							expr->addParse(const_cast<BaseParse*>(*iItr));
						const_cast<ParseBrackets*>(brackets)->clear();
						delete brackets;
					}
					else
						arr->setValue(const_cast<BaseParse*>(internalList.front()));
				}
				else
				{
					ParseExpression* expr = new ParseExpression(internalList.front()->line());
					expr->setLinePosition(internalList.front()->linePos());
					expr->setFile(_currentFile.back());
					expr->setPosition(internalList.front()->startingPos(), internalList.back()->endingPos());
					arr->setValue(expr);
					for (auto iItr = internalList.begin(); iItr != internalList.end(); iItr++)
						expr->addParse(const_cast<BaseParse*>(*iItr));
				}
				return itr;
			}
		}
		internalList.push_back(parse);
		previous = parse;
	}

	return list.end();
}
bool CScriptParser::_findArrays(std::vector<const BaseParse*>& list, bool topLevel)
{
	bool error = false;

	// first, replace the [brackets] with ParseArray
	{
		std::vector<const BaseParse*> oldList(list);
		list.clear();

		const BaseParse* previous = NULL;
		for (auto itr = oldList.begin(); itr != oldList.end(); itr++)
		{
			// if we have an error, just add all the remaining items and move on
			if (error)
			{
				list.push_back(*itr);
				continue;
			}

			const BaseParse* parse = *itr;

			// if we have brackets, then we need do a recursive search inside
			if (parse->type() == ParseType::Brackets)
			{
				const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(parse);

				// parse the brackets list for arrays
				std::vector<const BaseParse*> bracketsList(brackets->constList());

				// Desugar ++/-- and compound assignments inside brackets
				if (!_parseCompoundAssignment(bracketsList))
					error = true;

				if (!error)
					error = !_findArrays(bracketsList, false);

				const_cast<ParseBrackets*>(brackets)->clear();
				// if the brackets only have 1 entry in them, then we dont need to brackets, so just add the data and remove the brackets
				if (bracketsList.size() == 1 && bracketsList.front()->type() == ParseType::Array)
				{
					list.push_back(bracketsList.front());
					delete brackets;
					previous = bracketsList.front();
					continue;
				}

				// add the new list back into the brackets data
				for (auto bItr = bracketsList.begin(); bItr != bracketsList.end(); bItr++)
					const_cast<ParseBrackets*>(brackets)->addParse(const_cast<BaseParse*>(*bItr));
			}
			// for functions we also need to check all the arguments
			else if (parse->type() == ParseType::Function)
			{
				const ParseFunction* func = dynamic_cast<const ParseFunction*>(parse);
				if (func->arguments())
				{
					std::vector<const BaseParse*> argList(func->arguments()->constList());
					const_cast<ParseArguments*>(func->arguments())->clear();
					for (auto aItr = argList.begin(); aItr != argList.end(); aItr++)
					{
						auto p = *aItr;
						if (p->type() == ParseType::Expression)
						{
							const ParseExpression* expr = dynamic_cast<const ParseExpression*>(p);
							std::vector<const BaseParse*> exprList(expr->list());
							// Desugar ++/-- inside property setter
							if (!_parseCompoundAssignment(exprList))
								error = true;

							if (!error)
								error = !_parseArrays(exprList, false);

							const_cast<ParseExpression*>(expr)->clearList();
							if (exprList.size() == 1)
							{
								const_cast<ParseArguments*>(func->arguments())->addParse(const_cast<BaseParse*>(exprList.front()));
								delete expr;
							}
							else
							{
								for (auto bItr = exprList.begin(); bItr != exprList.end(); bItr++)
									const_cast<ParseExpression*>(expr)->addParse(const_cast<BaseParse*>(*bItr));
								const_cast<ParseArguments*>(func->arguments())->addParse(const_cast<ParseExpression*>(expr));
							}
						}
						else if (p->type() == ParseType::Brackets)
						{
							const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(p);
							std::vector<const BaseParse*> exprList(brackets->constList());
							// Desugar ++/-- inside bracket arguments
							if (!_parseCompoundAssignment(exprList))
								error = true;

							if (!error)
								error = !_parseArrays(exprList, false);

							const_cast<ParseBrackets*>(brackets)->clear();
							if (exprList.size() == 1)
							{
								const_cast<ParseArguments*>(func->arguments())->addParse(const_cast<BaseParse*>(exprList.front()));
								delete brackets;
							}
							else
							{
								for (auto bItr = exprList.begin(); bItr != exprList.end(); bItr++)
									const_cast<ParseBrackets*>(brackets)->addParse(const_cast<BaseParse*>(*bItr));
								const_cast<ParseArguments*>(func->arguments())->addParse(const_cast<ParseBrackets*>(brackets));
							}
						}
						else
							const_cast<ParseArguments*>(func->arguments())->addParse(const_cast<BaseParse*>(p));
					}
				}
			}
			else if (parse->type() == ParseType::Property)
			{
				const ParseProperty* prop = dynamic_cast<const ParseProperty*>(parse);
				if (prop->setter() && prop->setter()->type() == ParseType::Expression)
				{
					const ParseExpression* expr = dynamic_cast<const ParseExpression*>(prop->setter());
					std::vector<const BaseParse*> exprList(expr->list());
					error = !_parseArrays(exprList, false);

					const_cast<ParseExpression*>(expr)->clearList();
					if (exprList.size() == 1)
					{
						const_cast<ParseProperty*>(prop)->setSetter(const_cast<BaseParse*>(exprList.front()));
						delete expr;
					}
					else
					{
						const_cast<ParseExpression*>(expr)->clearList();
						for (auto bItr = exprList.begin(); bItr != exprList.end(); bItr++)
							const_cast<ParseExpression*>(expr)->addParse(const_cast<BaseParse*>(*bItr));
					}
				}
				if (prop->getter() && prop->getter()->type() == ParseType::Expression)
				{
					const ParseExpression* expr = dynamic_cast<const ParseExpression*>(prop->getter());
					std::vector<const BaseParse*> exprList(expr->list());
					// Desugar ++/-- and compound assignments inside brackets
					if (!_parseCompoundAssignment(exprList))
						error = true;

					if (!error)
						error = !_parseArrays(exprList, false);

					const_cast<ParseExpression*>(expr)->clearList();
					if (exprList.size() == 1)
					{
						const_cast<ParseProperty*>(prop)->setGetter(const_cast<BaseParse*>(exprList.front()));
						delete expr;
					}
					else
					{
						const_cast<ParseExpression*>(expr)->clearList();
						for (auto bItr = exprList.begin(); bItr != exprList.end(); bItr++)
							const_cast<ParseExpression*>(expr)->addParse(const_cast<BaseParse*>(*bItr));
					}
				}
			}
			// check fo a symbol, specifically, we are looking for the array brackets '[' and ']'
			else if (parse->type() == ParseType::Symbol)
			{
				const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parse);
				if (sym->symbol() == SymbolType::OpenArray)
				{
					// check if the previous is a bracket
					if (previous && previous->type() == ParseType::Brackets)
					{
						const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(previous);
						if (brackets->list().size() == 1 && (brackets->list().front()->type() == ParseType::Function || brackets->list().front()->type() == ParseType::Array || brackets->list().front()->type() == ParseType::Variable))
						{
							previous = brackets->list().front();
							// clear the list first so it doesn't delete it
							const_cast<ParseBrackets*>(brackets)->clear();
							delete brackets;
						}
					}
					// the previous data should be either a function or a variable (for a function, we use the functions return value as the variable)
					// otherwise its an error
					if (!previous || (previous->type() != ParseType::Function && previous->type() != ParseType::Variable && previous->type() != ParseType::Array))
					{
						ParseFail* fail = new ParseFail(previous ? previous : parse, ParseErrors::InvalidVariable);
						_errors.push_back(fail);
						error = true;
						list.push_back(parse);
						continue;
					}

					// create the array data
					ParseArray* arr = new ParseArray(sym->line());
					arr->setLinePosition(sym->linePos());
					arr->setFile(_currentFile.back());
					arr->setPosition(previous->startingPos(), sym->endingPos());

					// search for the end of the error
					auto startItr = itr;
					itr = _parseEndArray(oldList, ++startItr, arr);

					// the iterator should be the position of the end array ']'
					// if its the end of the list, it means we are missing the symbol
					if (itr == oldList.end())
					{
						delete arr;
						ParseFail* fail = new ParseFail(sym, ParseErrors::MissingEndArray);
						_errors.push_back(fail);
						error = true;
						itr = --startItr;
					}
					// if the iterator is the same as the one we started it, then it failed
					else if (itr == startItr)
					{
						// delete the failed array
						delete arr;
						error = true;
						// add the old data back to the list (so it can be removed later)
						list.push_back(parse);
						list.push_back(*itr);
						continue;
					}
					else
					{
						// set the new array values
						arr->setPosition(arr->startingPos(), (*itr)->endingPos());
						arr->setVariable(const_cast<BaseParse*>(previous));
						previous = arr;
						// remove the previous item from the list, as its now added as part of the array data
						list.pop_back();
						// delete the open and closed brackets items
						delete (*itr);
						delete sym;
						// add the array data to the list
						list.push_back(arr);
						continue;
					}
				}
				// we shouldn't get a close array symbol here
				// if we do, it means we are missing the open one so its an error
				else if (sym->symbol() == SymbolType::CloseArray)
				{
					ParseFail* fail = new ParseFail(sym, ParseErrors::MissingStartArray);
					_errors.push_back(fail);
					error = true;
				}
			}
			// add any other parse data back to the list
			list.push_back(parse);
			previous = parse;
		}
	}

	return !error;
}

bool CScriptParser::_parseArrays(std::vector<const BaseParse*>& list, bool topLevel)
{
	bool error = false;

	// -------------------------------------------------------
	// Pre-pass: detect ++/-- adjacent to ParseArray nodes
	// and split into getter + setter pair with temp variable
	// -------------------------------------------------------
	{
		std::vector<const BaseParse*> oldList(list);
		list.clear();

		for (auto itr = oldList.begin(); itr != oldList.end(); itr++)
		{
			const BaseParse* parse = *itr;

			// Post-increment: $array[0]++
			if (parse->type() == ParseType::Array)
			{
				auto nextItr = itr + 1;
				if (nextItr != oldList.end() && (*nextItr)->type() == ParseType::Symbol)
				{
					const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(*nextItr);
					if (sym->symbol() == SymbolType::Increment ||
						sym->symbol() == SymbolType::Decrement)
					{
						std::wstring funcName = (sym->symbol() == SymbolType::Increment)
							? L"inc" : L"dec";
						ParseArray* arr = const_cast<ParseArray*>(
							dynamic_cast<const ParseArray*>(parse));

						ParseVariable* tempVar = _generateTempVariable(parse);

						// Getter: $VarGen.1 = $array[0]
						arr->setAssignment(tempVar);

						// inc/dec on tempVar — deferred
						ParseVariable* tempVarForInc = new ParseVariable(*tempVar);
						tempVarForInc->setFromParse(tempVar);

						ParseFunction* func = new ParseFunction(parse->line(), funcName);
						func->setLinePosition(parse->linePos());
						func->setFile(_currentFile.back());
						func->setPosition(parse->startingPos(), sym->endingPos());
						func->setPostRun(false); // not post-run, runs in deferred list

						ParseArguments* args = new ParseArguments(parse->line());
						args->setLinePosition(parse->linePos());
						args->setFile(_currentFile.back());
						args->setPosition(parse->startingPos(), sym->endingPos());
						args->addParse(tempVarForInc);
						func->setArguments(args);

						// Setter: write tempVar back to array — deferred
						ParseVariable* tempVarForSet = new ParseVariable(*tempVar);
						tempVarForSet->setFromParse(tempVar);

						BaseParse* varCopy = CopyParse(arr->variable());
						BaseParse* valCopy = CopyParse(arr->value());
						if (!valCopy) valCopy = arr->value();

						ParseArray* setArr = new ParseArray(arr->line());
						setArr->setFromParse(arr);
						setArr->setVariable(varCopy);
						setArr->setValue(valCopy);
						setArr->setAssign(tempVarForSet);

						// Store inc and set as a deferred list to run after
						// the current statement completes
						std::vector<const BaseParse*> deferred;
						deferred.push_back(func);
						deferred.push_back(setArr);
						_deferredLists.push_back(deferred);

						delete sym;
						itr = nextItr;

						// Only the getter array goes into the current list
						list.push_back(arr);
						continue;
					}
				}
			}

			// Pre-increment: ++$array[0]  — same structure, func->setPostRun(false)
			if (parse->type() == ParseType::Symbol)
			{
				const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parse);
				if (sym->symbol() == SymbolType::Increment ||
					sym->symbol() == SymbolType::Decrement)
				{
					auto nextItr = itr + 1;
					if (nextItr != oldList.end() &&
						(*nextItr)->type() == ParseType::Array)
					{
						std::wstring funcName = (sym->symbol() == SymbolType::Increment)
							? L"inc" : L"dec";
						ParseArray* arr = const_cast<ParseArray*>(
							dynamic_cast<const ParseArray*>(*nextItr));

						// Check if there's an external assignment target already
						// accumulated in list: [...][Variable][Symbol "="]
						ParseVariable* assignTarget = nullptr;
						if (list.size() >= 2)
						{
							const BaseParse* prevSym = list[list.size() - 1];
							const BaseParse* prevVar = list[list.size() - 2];
							if (prevSym->type() == ParseType::Symbol &&
								dynamic_cast<const ParseSymbol*>(prevSym)->symbol()
								== SymbolType::Assignment &&
								prevVar->type() == ParseType::Variable)
							{
								assignTarget = const_cast<ParseVariable*>(
									dynamic_cast<const ParseVariable*>(prevVar));
							}
						}

						// Use the external variable if available, otherwise temp
						ParseVariable* workVar = nullptr;
						if (assignTarget)
						{
							// Clone it — arr takes ownership of the clone,
							// the original stays in list for the expression pipeline
							workVar = new ParseVariable(*assignTarget);
							workVar->setFromParse(assignTarget);
						}
						else
						{
							workVar = _generateTempVariable(arr);
							arr->setAssignment(workVar);
						}

						// inc on workVar — deferred
						ParseVariable* tempVarForInc = new ParseVariable(*workVar);
						tempVarForInc->setFromParse(workVar);

						ParseFunction* func = new ParseFunction(arr->line(), funcName);
						func->setLinePosition(arr->linePos());
						func->setFile(_currentFile.back());
						func->setPosition(sym->startingPos(), arr->endingPos());
						func->setPostRun(false);

						// set the function to pre assign
						arr->setPreRun(func);

						ParseArguments* args = new ParseArguments(arr->line());
						args->setLinePosition(arr->linePos());
						args->setFile(_currentFile.back());
						args->setPosition(sym->startingPos(), arr->endingPos());
						args->addParse(tempVarForInc);
						func->setArguments(args);

						// Setter: write workVar back to array — deferred
						ParseVariable* tempVarForSet = new ParseVariable(*workVar);
						tempVarForSet->setFromParse(workVar);

						BaseParse* varCopy = CopyParse(arr->variable());
						BaseParse* valCopy = CopyParse(arr->value());
						if (!valCopy) valCopy = arr->value();

						ParseArray* setArr = new ParseArray(arr->line());
						setArr->setFromParse(arr);
						setArr->setVariable(varCopy);
						setArr->setValue(valCopy);
						setArr->setAssign(tempVarForSet);

						std::vector<const BaseParse*> deferred;
						//deferred.push_back(func);
						deferred.push_back(setArr);
						_deferredLists.push_back(deferred);

						delete sym;
						itr = nextItr;

						// Push arr — if assignTarget was found, the variable is
						// already in list and arr->assignment points to it,
						// so the assignment pass sees [Variable][Array(assignment=var)]
						// and links them correctly.
						// If no assignTarget, arr is standalone with tempVar.
						list.push_back(arr);
						continue;
					}
				}
			}
			list.push_back(parse);
		}
	}

	// next, find the assignments and add them to arrays
	if (!error)
	{
		std::vector<const BaseParse*> oldList(list);
		list.clear();

		const BaseParse* previous = NULL;
		for (auto itr = oldList.rbegin(); itr != oldList.rend(); itr++)
		{
			const BaseParse* parse = *itr;
			if (error)
			{
				list.push_back(parse);
				continue;
			}

			if (previous && previous->type() == ParseType::Array)
			{
				ParseArray* arr = const_cast<ParseArray*>(dynamic_cast<const ParseArray*>(previous));
				if (!arr->assignment())
				{
					if (parse->type() == ParseType::Condition)
					{
						arr->setPosition(parse->startingPos(), arr->endingPos());
						arr->setAssignment(const_cast<BaseParse*>(parse));
						continue;
					}
					else if (parse->type() == ParseType::Symbol)
					{
						const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parse);
						if (sym->symbol() == SymbolType::Assignment)
						{
							//Missing variable?
							if (++itr == oldList.rend())
							{
								_addError(ParseErrors::MissingArrayVariable, sym);
								delete sym;
								error = true;
								break;
							}
							else if ((*itr)->type() == ParseType::Variable || (*itr)->type() == ParseType::Array)
							{
								delete sym;
								arr->setPosition((*itr)->startingPos(), arr->endingPos());
								arr->setAssignment(const_cast<BaseParse*>(*itr));
								previous = *itr;
								continue;
							}
							else
							{
								_addError(ParseErrors::InvalidAssignmentVariable, *itr);
								delete sym;
								error = true;
								previous = *itr;
								list.push_back(*itr);
								continue;
							}
						}
					}
				}
			}

			list.push_back(parse);
			previous = parse;
		}
		std::reverse(list.begin(), list.end());
	}

	// finally, set any assign values
	if (!error)
	{
		std::vector<const BaseParse*> oldList(list);
		list.clear();

		const BaseParse* previous = NULL;
		ParseExpression* expr = NULL;
		for (auto itr = oldList.begin(); itr != oldList.end(); itr++)
		{
			const BaseParse* parse = *itr;
			if (error)
			{
				list.push_back(parse);
				continue;
			}
			if (previous && previous->type() == ParseType::Array)
			{
				ParseArray* arr = const_cast<ParseArray*>(dynamic_cast<const ParseArray*>(previous));
				if (parse->type() == ParseType::Symbol)
				{
					const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parse);
					if (sym->symbol() == SymbolType::Assignment)
					{
						// missing
						if (++itr == oldList.end())
						{
							_addError(ParseErrors::MissingArrayAssignment, sym);
							error = true;
							delete sym;
							break;
						}
						else
						{
							expr = new ParseExpression((*itr)->line());
							expr->setLinePosition((*itr)->linePos());
							expr->setFile(_currentFile.back());
							expr->setPosition((*itr)->startingPos(), (*itr)->endingPos());
							expr->addParse(const_cast<BaseParse*>(*itr));
							arr->setAssign(expr);
							previous = *itr;
							delete sym;
							continue;
						}
					}
				}
			}

			if (parse && parse->type() == ParseType::Symbol)
			{
				const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parse);
				if (sym->symbol() == SymbolType::OpenBracket)
					expr = NULL;
			}

			if (expr)
			{
				expr->addParse(const_cast<BaseParse*>(parse));
				expr->setPosition(expr->startingPos(), parse->endingPos());
			}
			else
				list.push_back(parse);
			previous = parse;
		}
	}

	// check if the arrays have at least an assignment or assign
	if (!error && topLevel)
	{
		for (auto itr = list.begin(); itr != list.end(); itr++)
		{
			if ((*itr)->type() == ParseType::Array)
			{
				const ParseArray* arr = dynamic_cast<const ParseArray*>(*itr);
				if (!arr->assign() && !arr->assignment())
				{
					// An array read in the middle of an expression ($x = $b + $a[1]) is read into
					// a generated variable first: $VarGen.N = $a[1]; $x = $b + $VarGen.N
					// A lone array with nothing around it is still an error.
					if (list.size() > 1)
					{
						ParseArray* mutableArr = const_cast<ParseArray*>(arr);
						mutableArr->setAssignment(_generateTempVariable(arr));
						continue;
					}
					_addError(ParseErrors::InvalidArray, arr);
					error = true;
					break;
				}
			}
		}
	}

	return !error;
}
bool CScriptParser::_parseAllConditions(std::vector<const BaseParse*>& list)
{
	bool error = false;

	std::vector<const BaseParse*> oldList(list);
	list.clear();
	std::vector<const BaseParse*> newList;

	// replace all keywords with conditions
	for (auto itr = oldList.begin(); itr != oldList.end(); itr++)
	{
		if ((*itr)->type() == ParseType::Keyword)
		{
			const ParseKeyword* keyword = dynamic_cast<const ParseKeyword*>(*itr);
			auto cond = parseCondition(keyword->keyword());
			if (cond)
			{
				cond->setLinePosition(keyword->linePos());
				cond->setFile(_currentFile.back());
				cond->setPosition(keyword->startingPos(), keyword->endingPos());
				newList.push_back(cond);
				delete* itr;
				continue;
			}
		}
		newList.push_back(*itr);
	}

	// combine multiple conditions, ie else if
	const BaseParse* previous = NULL;
	for (auto itr = newList.begin(); itr != newList.end(); itr++)
	{
		// add the remaining items to the list so they can be deleted later
		if (error)
		{
			list.push_back(*itr);
			continue;
		}

		// check for 2 conditions next to each other
		if ((*itr)->type() == ParseType::Condition && previous && previous->type() == ParseType::Condition)
		{
			const ParseCondition* c1 = dynamic_cast<const ParseCondition*>(*itr);
			const ParseCondition* c2 = dynamic_cast<const ParseCondition*>(previous);

			// START cannot be combined with any other condition keyword —
			// it is a standalone execution modifier, not a conditional.
			// Catch this before the Not/Else combination logic below.
			if (c2->condition() == Conditions::Start || c1->condition() == Conditions::Start)
			{
				error = true;
				ParseFail* fail = new ParseFail(c2->line(), ParseErrors::InvalidStartCondition);
				fail->setLinePosition(c2->linePos());
				fail->setFile(_currentFile.back());
				fail->setPosition(c2->startingPos(), c1->endingPos());
				_errors.push_back(fail);
			}
			else if (c1->condition() == Conditions::Not)
			{
				ParseCondition* newCond = NULL;
				switch (c2->condition())
				{
				case Conditions::If:
					newCond = new ParseCondition(c1->line(), Conditions::IfNot);
					break;
				case Conditions::ElseIf:
					newCond = new ParseCondition(c1->line(), Conditions::ElseIfNot);
					break;
				case Conditions::While:
					newCond = new ParseCondition(c1->line(), Conditions::WhileNot);
					break;
				case Conditions::SkipIf:
					newCond = new ParseCondition(c1->line(), Conditions::SkipIfNot);
					break;
				}

				if (newCond)
				{
					newCond->setLinePosition(c2->linePos());
					newCond->setFile(_currentFile.back());
					newCond->setPosition(c2->startingPos(), c1->endingPos());
					delete c1;
					delete c2;
					list.pop_back();
					list.push_back(newCond);
					previous = newCond;
					continue;
				}
				// invalid double condition
				else
				{
					error = true;
					ParseFail* fail = new ParseFail(c2->line(), ParseErrors::InvalidDoubleCondition);
					fail->setLinePosition(c2->linePos());
					fail->setFile(_currentFile.back());
					fail->setPosition(c2->startingPos(), c1->endingPos());
					_errors.push_back(fail);
				}
			}
			else if (c2->condition() == Conditions::Else)
			{
				if (c1->condition() == Conditions::If)
				{
					ParseCondition* newCond = new ParseCondition(c1->line(), Conditions::ElseIf);
					newCond->setLinePosition(c2->linePos());
					newCond->setFile(_currentFile.back());
					newCond->setPosition(c2->startingPos(), c1->endingPos());
					delete c1;
					delete c2;
					list.pop_back();
					list.push_back(newCond);
					previous = newCond;
					continue;
				}
				else
				{
					error = true;
					ParseFail* fail = new ParseFail(c2->line(), ParseErrors::InvalidDoubleCondition);
					fail->setFile(_currentFile.back());
					fail->setLinePosition(c2->linePos());
					fail->setPosition(c2->startingPos(), c1->endingPos());
					_errors.push_back(fail);
				}
			}
			else
			{
				error = true;
				ParseFail* fail = new ParseFail(c2->line(), ParseErrors::InvalidDoubleCondition);
				fail->setLinePosition(c2->linePos());
				fail->setFile(_currentFile.back());
				fail->setPosition(c2->startingPos(), c1->endingPos());
				_errors.push_back(fail);
			}
		}
		previous = *itr;
		list.push_back(*itr);
	}

	// finally, check if else comes without an if
	// Skip this check while inside a macro body — the matching 'if' is in the
	// accumulated body items and hasn't been run yet, so isIfOpen() would be
	// false even though the if/else pairing is valid.
	// Also skipped inside a sub/function that appears before main closes: its
	// statements are queued in _pendingSubActions, not yet in _currentScript.
	if (!_prePassMode && _macroParseStack.empty() && !(_inSubDef && !_mainCompleted))
	{
		for (auto itr = list.begin(); itr != list.end(); itr++)
		{
			if ((*itr)->type() == ParseType::Condition)
			{
				const ParseCondition* cond = dynamic_cast<const ParseCondition*>(*itr);
				if (cond->condition() == Conditions::ElseIf || cond->condition() == Conditions::ElseIfNot || cond->condition() == Conditions::Else)
				{
					if (!_currentScript->isIfOpen())
					{
						ParseFail* fail = new ParseFail(cond, ParseErrors::MissingIf);
						_errors.push_back(fail);
						error = true;
						break;
					}
				}
			}
		}
	}
	return !error;
}

bool CScriptParser::_parseCompoundAssignment(std::vector<const BaseParse*>& list)
{
	std::vector<const BaseParse*> oldList(list);
	list.clear();
	bool error = false;

	for (auto itr = oldList.begin(); itr != oldList.end(); itr++)
	{
		if (error)
		{
			list.push_back(*itr);
			continue;
		}

		const BaseParse* parse = *itr;

		// -------------------------------------------------------
		// Pre-increment/decrement: ++$var or --$var
		// Operator comes BEFORE the variable
		// -------------------------------------------------------
		if (parse->type() == ParseType::Symbol)
		{
			const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parse);
			SymbolType symType = sym->symbol();

			if (symType == SymbolType::Increment || symType == SymbolType::Decrement)
			{
				auto nextItr = itr + 1;
				if (nextItr != oldList.end() &&
					(*nextItr)->type() == ParseType::Variable)
				{
					// Check if this variable is actually an array subscript target
					// i.e. followed by '[' — if so, skip and let _parseArrays handle it
					auto afterVarItr = nextItr + 1;
					bool isArray = (afterVarItr != oldList.end() &&
						(*afterVarItr)->type() == ParseType::Symbol &&
						dynamic_cast<const ParseSymbol*>(*afterVarItr)->symbol()
						== SymbolType::OpenArray);

					if (!isArray)
					{
						const BaseParse* varNode = *nextItr;
						std::wstring funcName = (symType == SymbolType::Increment)
							? L"inc" : L"dec";

						ParseFunction* func = new ParseFunction(parse->line(), funcName);
						func->setLinePosition(parse->linePos());
						func->setFile(_currentFile.back());
						func->setPosition(parse->startingPos(), varNode->endingPos());
						func->setPostRun(false); // pre — runs immediately

						ParseArguments* args = new ParseArguments(parse->line());
						args->setLinePosition(parse->linePos());
						args->setFile(_currentFile.back());
						args->setPosition(parse->startingPos(), varNode->endingPos());
						args->addParse(const_cast<BaseParse*>(varNode));
						func->setArguments(args);

						delete sym; // consume the ++/-- symbol
						itr = nextItr; // advance past variable

						list.push_back(func);
						continue;
					}
				}
			}

			// Not a pre-increment pattern, pass through
			list.push_back(parse);
			continue;
		}
		else if (parse->type() == ParseType::Brackets)
		{
			const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(parse);
			std::vector<const BaseParse*> bracketsList(brackets->constList());
			error = !_parseCompoundAssignment(bracketsList);

			const_cast<ParseBrackets*>(brackets)->clear();

			// add the new list back into the brackets data
			for (auto bItr = bracketsList.begin(); bItr != bracketsList.end(); bItr++)
				const_cast<ParseBrackets*>(brackets)->addParse(const_cast<BaseParse*>(*bItr));
		}

		// -------------------------------------------------------
		// Must be a Variable for post-increment or compound assign
		// -------------------------------------------------------
		if (parse->type() != ParseType::Variable)
		{
			list.push_back(parse);
			continue;
		}

		auto nextItr = itr + 1;
		if (nextItr == oldList.end() || (*nextItr)->type() != ParseType::Symbol)
		{
			list.push_back(parse);
			continue;
		}

		const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(*nextItr);
		SymbolType symType = sym->symbol();

		// -------------------------------------------------------
		// Post-increment/decrement: $var++ or $var--
		// Variable comes BEFORE the operator
		// -------------------------------------------------------
		if (symType == SymbolType::Increment || symType == SymbolType::Decrement)
		{
			std::wstring funcName = (symType == SymbolType::Increment)
				? L"inc" : L"dec";

			ParseFunction* func = new ParseFunction(parse->line(), funcName);
			func->setLinePosition(parse->linePos());
			func->setFile(_currentFile.back());
			func->setPosition(parse->startingPos(), sym->endingPos());
			func->setPostRun(true); // post — deferred via flushPostRun at statement level

			ParseArguments* args = new ParseArguments(parse->line());
			args->setLinePosition(parse->linePos());
			args->setFile(_currentFile.back());
			args->setPosition(parse->startingPos(), sym->endingPos());
			args->addParse(const_cast<BaseParse*>(parse));
			func->setArguments(args);

			delete sym;
			itr = nextItr;

			list.push_back(func);
			continue;
		}

		// -------------------------------------------------------
		// Compound assignment: $var OP= expr
		// Always statement-level, never post-run
		// -------------------------------------------------------
		std::wstring expandedOp;
		switch (symType)
		{
		case SymbolType::PlusAssign:     expandedOp = L"+"; break;
		case SymbolType::MinusAssign:    expandedOp = L"-"; break;
		case SymbolType::MultiplyAssign: expandedOp = L"*"; break;
		case SymbolType::DivideAssign:   expandedOp = L"/"; break;
		default:
			list.push_back(parse);
			continue;
		}

		auto rhsStart = nextItr + 1;
		if (rhsStart == oldList.end())
		{
			_addError(ParseErrors::InvalidAssignment, sym);
			error = true;
			list.push_back(parse);
			continue;
		}

		// Rewrite: $var OP= rhs  →  $var = $var OP rhs
		list.push_back(parse);

		ParseSymbol* assignSym = new ParseSymbol(parse->line(), L"=");
		assignSym->setLinePosition(parse->linePos());
		assignSym->setFile(_currentFile.back());
		assignSym->setPosition(sym->startingPos(), sym->startingPos() + 1);
		assignSym->setData(L"="); // fix: data() must return the symbol, not the source line
		list.push_back(assignSym);

		BaseParse* varCopy = CopyParse(parse);
		if (!varCopy)
		{
			_addError(ParseErrors::InternalFunctionError, parse);
			error = true;
			continue;
		}
		list.push_back(varCopy);

		ParseOperator* opNode = new ParseOperator(parse->line(), expandedOp);
		opNode->setLinePosition(parse->linePos());
		opNode->setFile(_currentFile.back());
		opNode->setPosition(sym->startingPos(), sym->endingPos());
		opNode->setData(expandedOp); // fix: same issue for the operator node
		list.push_back(opNode);

		delete sym;
		itr = nextItr;

		for (auto rhsItr = rhsStart; rhsItr != oldList.end(); rhsItr++)
		{
			list.push_back(*rhsItr);
			itr = rhsItr;
		}
	}

	// check for negative values
	if (error) return error;

	oldList = list;
	list.clear();
	const BaseParse* previous = NULL;
	for (auto itr = oldList.begin(); itr != oldList.end(); itr++)
	{
		const BaseParse* parse = *itr;
		if (parse->type() == ParseType::Operator && dynamic_cast<const ParseOperator*>(parse)->operType() == Operators::Subtract)
		{
			auto nextItr = itr + 1;
			if (nextItr != oldList.end() && (*nextItr)->type() == ParseType::Integer && previous && previous->type() == ParseType::Operator)
			{
				itr = nextItr;
				ParseInteger* intNode = const_cast<ParseInteger*>(dynamic_cast<const ParseInteger*>(*nextItr));
				intNode->negate();
				list.push_back(intNode);
				delete parse; // consume the minus operator
				previous = intNode;
				continue;
			}
		}

		list.push_back(parse);
		previous = parse;
	}


	return !error;
}

bool CScriptParser::_parsePreprocessor(std::vector<const BaseParse*>& list)
{
	bool error = false;

	// preprocessor always starts with a '#'
	if (!list.empty() && list.front()->type() == ParseType::Symbol)
	{
		auto symb = dynamic_cast<const ParseSymbol*>(list.front());
		if (symb->symbol() == SymbolType::Preprocessor)
		{
			if (list.size() < 2)
			{
				_addError(ParseErrors::MissingPreprocessor, symb);
				return false;
			}
			if (list[1]->type() != ParseType::Keyword)
			{
				_addError(ParseErrors::InvalidPreprocessor, list[1]);
				return false;
			}

			auto keyword = dynamic_cast<const ParseKeyword*>(list[1]);
			// inside a skipped #ifdef/#else block only the conditional directives are processed,
			// so a #define / #undef / #include there must not take effect
			if (!_ifDefStack.empty() && !_ifDefStack.back().active &&
				keyword->keyword() != L"ifdef" && keyword->keyword() != L"ifndef" && keyword->keyword() != L"elseif" &&
				keyword->keyword() != L"elseifdef" && keyword->keyword() != L"elseifndef" && keyword->keyword() != L"else" && keyword->keyword() != L"endif")
			{
				for (auto item : list)
					delete item;
				list.clear();
				return true;
			}
			if (keyword->keyword() == L"define")
			{
				if (list.size() < 2)
				{
					_addError(ParseErrors::MissingDefine, list[1]);
					return false;
				}
				if (list.size() >= 3 && list[2]->type() != ParseType::Keyword)
				{
					_addError(ParseErrors::InvalidDefine, list[2]);
					return false;
				}

				// #define TEST  (no value) — valid, defines the symbol as empty for #ifdef use
				if (list.size() < 3)
				{
					ParseDefine* define = new ParseDefine(dynamic_cast<const ParseKeyword*>(list[1]));
					delete symb;
					delete keyword;
					list.clear();
					_defines[define->define()] = define;
					return true;
				}

				ParseDefine* define = new ParseDefine(dynamic_cast<const ParseKeyword*>(list[2]));

				delete symb;
				delete keyword;
				delete list[2];
				// remove them from the list
				list.erase(list.begin());
				list.erase(list.begin());
				list.erase(list.begin());

				// contains variables
				if (!list.empty() && list.front()->type() == ParseType::Symbol && dynamic_cast<const ParseSymbol*>(list.front())->symbol() == SymbolType::OpenBracket)
				{
					auto bracket = dynamic_cast<const ParseSymbol*>(list.front());
					list.erase(list.begin());

					auto itr = list.begin();
					bool expectedKeyword = true;
					while (itr != list.end() && !((*itr)->type() == ParseType::Symbol && dynamic_cast<const ParseSymbol*>(*itr)->symbol() == SymbolType::CloseBracket))
					{
						if (expectedKeyword)
						{
							if ((*itr)->type() == ParseType::Keyword)
							{
								define->addVariable(dynamic_cast<const ParseKeyword*>(*itr));
								expectedKeyword = false;
							}
							else
							{
								_addError(ParseErrors::InvalidKeyword, *itr);
								delete bracket;
								return false;
							}
						}
						else
						{
							if ((*itr)->type() == ParseType::Symbol && dynamic_cast<const ParseSymbol*>(*itr)->symbol() == SymbolType::Comma)
								expectedKeyword = true;
							else
							{
								_addError(ParseErrors::InvalidComma, *itr);
								delete bracket;
								return false;
							}
						}
						delete* itr;
						itr = list.erase(itr);
					}

					// first item should be a close bracket, if not, its missing
					if (list.empty() || (list.front()->type() == ParseType::Symbol && dynamic_cast<const ParseSymbol*>(list.front())->symbol() != SymbolType::CloseBracket))
					{
						_addError(ParseErrors::MissingBracket, bracket);
						delete bracket;
						return false;
					}

					if (expectedKeyword)
					{
						_addError(ParseErrors::MissingFunctionArgument, *itr);
						delete bracket;
						return false;
					}

					delete bracket;

					delete list.front();
					list.erase(list.begin());
				}

				for (auto itr = list.begin(); itr != list.end(); itr++)
				{
					bool found = false;
					// replace any keywords in previous defines
					if ((*itr)->type() == ParseType::Keyword)
					{
						auto keyword = dynamic_cast<const ParseKeyword*>(*itr);
						for (auto dItr = _defines.begin(); dItr != _defines.end(); dItr++)
						{
							if (keyword->keyword() == dItr->first)
							{
								auto& list = dItr->second->list();
								for (auto pItr = list.begin(); pItr != list.end(); pItr++)
									define->addParse(CScriptParser::CopyParse(*pItr));
								found = true;
								break;
							}
						}
					}

					if (!found)
						define->addParse(*itr);
				}

				_defines[define->define()] = define;
				list.clear();
			}
			else if (keyword->keyword() == L"undef")
			{
				if (list.size() < 3)
				{
					_addError(ParseErrors::MissingDefine, list[1]);
					return false;
				}
				if (list[2]->type() != ParseType::Keyword)
				{
					_addError(ParseErrors::InvalidDefine, list[2]);
					return false;
				}
				if (list.size() > 3)
				{
					_addError(ParseErrors::TooMuchData, list[3]);
					return false;
				}

				const ParseKeyword* keyword = dynamic_cast<const ParseKeyword*>(list[2]);
				auto itr = _defines.find(keyword->keyword());
				if (itr != _defines.end())
					_defines.erase(itr);
			}
			else if (keyword->keyword() == L"ifdef" || keyword->keyword() == L"ifndef")
			{
				if (list.size() < 3 || list[2]->type() != ParseType::Keyword)
				{
					_addError(ParseErrors::MissingDefine, list[1]);
					return false;
				}

				const ParseKeyword* nameKey = dynamic_cast<const ParseKeyword*>(list[2]);
				bool isDefined = (_defines.find(nameKey->keyword()) != _defines.end());

				// Optional comparison: #ifdef NAME == value  or  #ifdef NAME != value
				bool condResult = isDefined;
				if (list.size() >= 5 && list[3]->type() == ParseType::Symbol)
				{
					const ParseSymbol* op = dynamic_cast<const ParseSymbol*>(list[3]);
					std::wstring compareVal;
					for (size_t ci = 4; ci < list.size(); ci++)
						compareVal += list[ci]->data();

					std::wstring defineVal;
					auto defItr = _defines.find(nameKey->keyword());
					if (defItr != _defines.end() && !defItr->second->list().empty())
						defineVal = defItr->second->list().front()->data();

					std::wstring opStr = op->stringData();
					if (opStr == L"==" || opStr == L"=")
						condResult = (defineVal == compareVal);
					else if (opStr == L"!=")
						condResult = (defineVal != compareVal);
					else if (opStr == L">")
						condResult = (std::stod(defineVal) > std::stod(compareVal));
					else if (opStr == L"<")
						condResult = (std::stod(defineVal) < std::stod(compareVal));
					else if (opStr == L">=")
						condResult = (std::stod(defineVal) >= std::stod(compareVal));
					else if (opStr == L"<=")
						condResult = (std::stod(defineVal) <= std::stod(compareVal));
				}

				if (keyword->keyword() == L"ifndef")
					condResult = !condResult;

				_ifDefStack.push_back({ condResult, condResult });
				list.clear();
			}
			else if (keyword->keyword() == L"elseif" || keyword->keyword() == L"elseifdef" || keyword->keyword() == L"elseifndef")
			{
				if (_ifDefStack.empty())
				{
					_addError(ParseErrors::MissingIf, list[1]);
					return false;
				}
				if (list.size() < 3 || list[2]->type() != ParseType::Keyword)
				{
					_addError(ParseErrors::MissingDefine, list[1]);
					return false;
				}

				IfDefEntry& top = _ifDefStack.back();
				if (top.anyActive)
				{
					// A previous branch was already active — skip this one
					top.active = false;
				}
				else
				{
					const ParseKeyword* nameKey = dynamic_cast<const ParseKeyword*>(list[2]);
					bool isDefined = (_defines.find(nameKey->keyword()) != _defines.end());
					bool condResult = isDefined;

					if (list.size() >= 5 && list[3]->type() == ParseType::Symbol)
					{
						const ParseSymbol* op = dynamic_cast<const ParseSymbol*>(list[3]);
						std::wstring compareVal;
						for (size_t ci = 4; ci < list.size(); ci++)
							compareVal += list[ci]->data();

						std::wstring defineVal;
						auto defItr = _defines.find(nameKey->keyword());
						if (defItr != _defines.end() && !defItr->second->list().empty())
							defineVal = defItr->second->list().front()->data();

						std::wstring opStr = op->stringData();
						if (opStr == L"==" || opStr == L"=")
							condResult = (defineVal == compareVal);
						else if (opStr == L"!=")
							condResult = (defineVal != compareVal);
						else if (opStr == L">")
							condResult = (std::stod(defineVal) > std::stod(compareVal));
						else if (opStr == L"<")
							condResult = (std::stod(defineVal) < std::stod(compareVal));
						else if (opStr == L">=")
							condResult = (std::stod(defineVal) >= std::stod(compareVal));
						else if (opStr == L"<=")
							condResult = (std::stod(defineVal) <= std::stod(compareVal));
					}

					if (keyword->keyword() == L"elseifndef")
						condResult = !condResult;

					top.active = condResult;
					if (condResult) top.anyActive = true;
				}
				list.clear();
			}
			else if (keyword->keyword() == L"else")
			{
				if (_ifDefStack.empty())
				{
					_addError(ParseErrors::MissingIf, list[1]);
					return false;
				}
				IfDefEntry& top = _ifDefStack.back();
				top.active = !top.anyActive;
				list.clear();
			}
			else if (keyword->keyword() == L"endif")
			{
				if (_ifDefStack.empty())
				{
					_addError(ParseErrors::MissingIf, list[1]);
					return false;
				}
				_ifDefStack.pop_back();
				list.clear();
			}
			else if (keyword->keyword() == L"include")
			{
				if (list.size() < 3)
				{
					_addError(ParseErrors::MissingPreprocessor, list[1]);
					return false;
				}

				// Argument must be a string: #include "myfile.xs"
				if (list[2]->type() != ParseType::String)
				{
					_addError(ParseErrors::InvalidPreprocessor, list[2]);
					return false;
				}

				std::wstring includeName = dynamic_cast<const ParseString*>(list[2])->stringData();

				// Resolve the path: relative to the including file's directory first, then as given
				// (relative to the working directory), then in each include folder (--includedir).
				std::wstring includePath = resolveInclude(includeName, _currentFile.empty() ? std::wstring() : _currentFile.back());
				if (includePath.empty())
				{
					// report the file as the user wrote it, at the #include string
					ParseFail* fail = new ParseFail(_resolveMacroReportNode(list[2]), ParseErrors::IncludeNotFound);
					_errors.push_back(fail);
					fail->addData(includeName);
					return false;
				}

				for (const auto& f : _currentFile)
				{
					if (f == includePath)
					{
						ParseFail* fail = new ParseFail(_resolveMacroReportNode(list[2]), ParseErrors::CircularInclude);
						_errors.push_back(fail);
						fail->addData(includePath);
						return false;
					}
				}

				list.clear();

				if (!includeFile(includePath))
					return false;
			}
			else if (keyword->keyword() == L"DESCRIPTION" ||
				keyword->keyword() == L"VERSION" ||
				keyword->keyword() == L"COMMAND")
			{
				if (list.size() < 3)
				{
					_addError(ParseErrors::MissingSpecialArgument, list[1]);
					return false;
				}

				const BaseParse* arg = list[2];

				if (keyword->keyword() == L"DESCRIPTION")
				{
					if (arg->type() != ParseType::String)
					{
						_addError(ParseErrors::InvalidArgumentDataType, arg);
						return false;
					}
					_currentScript->setDescription(dynamic_cast<const ParseString*>(arg)->stringData());
				}
				else if (keyword->keyword() == L"VERSION")
				{
					if (arg->type() != ParseType::Integer)
					{
						_addError(ParseErrors::InvalidArgumentDataType, arg);
						return false;
					}
					_currentScript->setVersion(dynamic_cast<const ParseInteger*>(arg)->value());
				}
				else if (keyword->keyword() == L"COMMAND")
				{
					// the name of a command (#COMMAND COMMAND_JUMP_SECTOR) is a plain word at this point, not a resolved constant
					bool commandSet = false;
					if (arg->type() == ParseType::Keyword)
					{
						const ConstantData* cd = _data->findConstant(dynamic_cast<const ParseKeyword*>(arg)->keyword());
						if (cd && cd->type() == DataTypes::ObjectCommand)
						{
							_currentScript->setCommand(cd->id());
							commandSet = true;
						}
					}
					if (commandSet)
					{
					}
					else if (arg->type() == ParseType::Constant)
					{
						const ParseConstant* c = dynamic_cast<const ParseConstant*>(arg);
						if (c->dataType() != DataTypes::ObjectCommand)
						{
							_addError(ParseErrors::InvalidArgumentDataType, arg);
							return false;
						}
						_currentScript->setCommand(c->id());
					}
					else if (arg->type() == ParseType::Integer)
					{
						_currentScript->setCommand(dynamic_cast<const ParseInteger*>(arg)->value());
					}
					else
					{
						_addError(ParseErrors::InvalidArgumentDataType, arg);
						return false;
					}
				}

				list.clear();
			}
			else if (keyword->keyword() == L"scriptreturn" || keyword->keyword() == L"scriptargs")
			{
				// #scriptreturn "script.name" DATATYPE_X|DATATYPE_Y
				// #scriptargs "script.name" DATATYPE_X|DATATYPE_Y DATATYPE_Z ...   (arguments separated by a space, types of one argument by '|')
				const bool isReturn = keyword->keyword() == L"scriptreturn";
				if (list.size() < 4 || list[2]->type() != ParseType::String)
				{
					_addError(ParseErrors::MissingSpecialArgument, list[1]);
					return false;
				}
				std::wstring scriptName = list[2]->data();
				if (scriptName.size() >= 2 && scriptName.front() == L'"' && scriptName.back() == L'"')
					scriptName = scriptName.substr(1, scriptName.size() - 2);

				std::vector<std::unordered_set<DataTypes>> groups;
				bool joinNext = false;
				for (size_t ti = 3; ti < list.size(); ti++)
				{
					const BaseParse* token = list[ti];
					const std::wstring dtName = token->data();
					if (dtName == L"|")
					{
						joinNext = true;
						continue;
					}
					const DataTypeData* dtData = _data->findDatatype(dtName);
					if (!dtData)
					{
						ParseFail* fail = new ParseFail(token, ParseErrors::InvalidArgumentDataType);
						fail->addData(dtName);
						_errors.push_back(fail);
						return false;
					}
					if (joinNext && !groups.empty())
						groups.back().insert(dtData->id);
					else
						groups.push_back({ dtData->id });
					joinNext = false;
				}
				if (groups.empty() || (isReturn && groups.size() != 1))
				{
					_addError(ParseErrors::MissingSpecialArgument, list[1]);
					return false;
				}
				if (isReturn)
					_scriptReturnOverrides[scriptName] = groups[0];
				else
					_scriptArgOverrides[scriptName] = groups;
				_scriptDefCache.erase(scriptName);

				list.clear();
			}
			else if (keyword->keyword() == L"datatype")
			{
				// #datatype is only valid inside a function definition body
				bool inUserFunctionBody = _inSubDef && !_currentUserFunction.empty() && _subDefDepth > 0;
				if (!inUserFunctionBody && (!_inFunctionDef || _functionDefDepth == 0))
				{
					_addError(ParseErrors::CodeOutsideFunction, list[1]);
					return false;
				}

				// #datatype $varname DATATYPE_X
				// #datatype $varname DATATYPE_X|DATATYPE_Y
				// Sets the type hint for $varname so object method resolution works correctly.
				if (list.size() < 4)
				{
					_addError(ParseErrors::MissingSpecialArgument, list[1]);
					return false;
				}

				// At preprocessor time, variables may still be ParseKeyword (with $ prefix)
				// rather than ParseVariable — accept both
				std::wstring varName;
				if (list[2]->type() == ParseType::Variable)
				{
					varName = dynamic_cast<const ParseVariable*>(list[2])->name();
				}
				else if (list[2]->type() == ParseType::Keyword)
				{
					const ParseKeyword* kw = dynamic_cast<const ParseKeyword*>(list[2]);
					if (kw->keyword().empty() || kw->keyword()[0] != L'$')
					{
						_addError(ParseErrors::InvalidVariable, list[2]);
						return false;
					}
					varName = kw->keyword();
				}
				else
				{
					_addError(ParseErrors::InvalidVariable, list[2]);
					return false;
				}
				// inside a user function its variables are mangled with the function name
				if (inUserFunctionBody)
				{
					const std::wstring suffix = L"_fn." + _currentUserFunction;
					if (varName.size() < suffix.size() || varName.compare(varName.size() - suffix.size(), suffix.size(), suffix) != 0)
						varName = _mangleVarName(varName, _currentUserFunction);
				}
				std::unordered_set<DataTypes> types;

				// Collect all datatype tokens — separated by '|' symbols
				for (size_t ti = 3; ti < list.size(); ti++)
				{
					const BaseParse* token = list[ti];
					// Skip '|' operator tokens (separators)
					if (token->type() == ParseType::Operator)
						continue;
					if (token->type() == ParseType::Symbol)
						continue;

					// Resolve the datatype name
					std::wstring dtName = token->data();
					const DataTypeData* dtData = _data->findDatatype(dtName);
					if (dtData)
					{
						types.insert(dtData->id);
					}
					else
					{
						ParseFail* fail = new ParseFail(token, ParseErrors::InvalidArgumentDataType);
						fail->addData(dtName);
						_errors.push_back(fail);
						return false;
					}
				}

				if (!types.empty())
				{
					// statements of a sub / user function that comes before main are run later: the hint must keep its place among them
					if (!_prePassMode && _inSubDef && !_mainCompleted)
					{
						PendingSubAction action;
						action.hintVar = varName;
						action.hintTypes = types;
						_pendingSubActions.push_back(action);
					}
					else
						(*_pVariables)[varName] = types;
				}

				list.clear();
			}
			// invalid preprocessor
			else
			{
				_addError(ParseErrors::UnknownPreprocessor, list[1]);
				return false;
			}
		}
	}

	return !error;
}
bool CScriptParser::_parseNamespaces(std::vector<const BaseParse*>& list)
{
	std::vector<const BaseParse*> oldList(list);
	list.clear();

	bool error = false;

	const BaseParse* previous = NULL;
	for (auto itr = oldList.begin(); itr != oldList.end(); itr++)
	{
		const BaseParse* parse = *itr;
		if (error)
		{
			list.push_back(parse);
			continue;
		}

		if (parse->type() == ParseType::Symbol)
		{
			const ParseSymbol* symb = dynamic_cast<const ParseSymbol*>(parse);
			if (symb->symbol() == SymbolType::Namespace)
			{
				if (!previous || previous->type() != ParseType::Keyword || symb->hasWhitespaceBefore())
				{
					delete parse;
					continue;
				}
				else if ((++itr) == oldList.end() || (*itr)->type() != ParseType::Keyword || symb->hasWhitespaceAfter())
				{
					_addError(ParseErrors::InvalidNamespace, parse);
					error = true;
				}
				else
				{
					ParseNamespace* ns = new ParseNamespace(parse->line());
					ns->setPosition(previous->startingPos(), (*itr)->endingPos());
					ns->setLinePosition(previous->linePos());
					ns->setFile(_currentFile.back());
					ns->setKeyword((*itr)->data());
					ns->setNamespace(previous->data());
					list.pop_back();
					list.push_back(ns);
					delete parse;
					delete previous;
					delete* itr;
					previous = ns;
					continue;
				}
			}
		}

		list.push_back(parse);
		previous = parse;
	}

	return !error;
}

bool CScriptParser::findProperties(const std::vector<const BaseParse*>& list, std::vector<const BaseParse*>& newList)
{
	bool error = false;
	const BaseParse* previous = NULL;
	for (auto itr = list.begin(); itr != list.end(); itr++)
	{
		if (error)
		{
			newList.push_back(*itr);
			continue;
		}

		const BaseParse* parse = *itr;
		if (previous && parse->type() == ParseType::Symbol)
		{
			const ParseSymbol* symb = dynamic_cast<const ParseSymbol*>(*itr);
			if (symb->symbol() == SymbolType::Object)
			{
				if (++itr == list.end())
				{
					newList.push_back(symb);
					error = true;
					_addError(ParseErrors::MissingObjectFunction, symb);
					break;
				}

				// Allow namespace-qualified method calls: $obj->namespace::method(args)
				// ParseNamespace nodes are produced by findNamespaces for "ns::keyword" and
				// must be treated like a keyword when followed by brackets (function call).
				if ((*itr)->type() == ParseType::Namespace)
				{
					// A namespace-qualified token can only be a function call, not a property.
					if ((itr + 1) != list.end() && (*(itr + 1))->type() == ParseType::Brackets)
					{
						// Pass through: $obj, ->, namespace::method, (args)
						// parseFunctions will create ParseFunction from namespace+brackets,
						// then attach $obj as the object when it sees the -> symbol.
						newList.push_back(*(itr - 1));  // push ->
						newList.push_back(*itr);         // push namespace node
						previous = *itr;
						continue;
					}
					// namespace::something without brackets is invalid in object context
					_addError(ParseErrors::InvalidObject, *itr);
					error = true;
					newList.push_back(symb);
					newList.push_back(*itr);
					previous = *itr;
					continue;
				}

				if ((*itr)->type() != ParseType::Keyword)
				{
					_addError(ParseErrors::InvalidObject, *itr);
					error = true;
					newList.push_back(symb);
					newList.push_back(*itr);
					previous = *itr;
					continue;
				}

				const ParseKeyword* keyword = dynamic_cast<const ParseKeyword*>(*itr);

				// if the keyword is followed by brackets, then its a function, otherwise its a property
				if ((itr + 1) != list.end() && (*(itr + 1))->type() == ParseType::Brackets)
				{
					newList.push_back(*(itr - 1));
					newList.push_back(*itr);
					previous = *itr;
					continue;
				}

				delete symb;
				newList.pop_back();
				ParseProperty* prop = new ParseProperty(keyword->line(), keyword->keyword());
				prop->setLinePosition(keyword->linePos());
				prop->setFile(_currentFile.back());
				prop->setPosition(previous->startingPos(), keyword->endingPos());
				prop->setObject(const_cast<BaseParse*>(previous));

				delete keyword;
				previous = prop;
				newList.push_back(prop);
				continue;
			}
		}
		// if we have brackets, then we need do a recursive search inside
		else if (parse->type() == ParseType::Brackets)
		{
			const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(parse);

			// parse the brackets list for arrays
			std::vector<const BaseParse*> bracketsList;
			error = !findProperties(brackets->constList(), bracketsList);

			const_cast<ParseBrackets*>(brackets)->clear();
			// if the brackets only have 1 entry in them, then we dont need to brackets, so just add the data and remove the brackets
			if (bracketsList.size() == 1 && bracketsList.front()->type() == ParseType::Array)
			{
				newList.push_back(bracketsList.front());
				delete brackets;
				previous = bracketsList.front();
				continue;
			}

			// add the new list back into the brackets data
			for (auto bItr = bracketsList.begin(); bItr != bracketsList.end(); bItr++)
				const_cast<ParseBrackets*>(brackets)->addParse(const_cast<BaseParse*>(*bItr));
		}

		newList.push_back(*itr);
		previous = *itr;
	}

	return !error;
}

bool CScriptParser::parseProperties(const std::vector<const BaseParse*>& list, std::vector<const BaseParse*>& newList)
{
	bool error = false;
	const BaseParse* previous = NULL;
	ParseExpression* setterProperty = NULL;
	std::vector<const BaseParse*> getterArray;

	for (auto itr = list.rbegin(); itr != list.rend(); itr++)
	{
		if (error)
		{
			newList.push_back(*itr);
			continue;
		}

		const BaseParse* parse = *itr;

		if ((*itr)->type() == ParseType::Symbol &&
			dynamic_cast<const ParseSymbol*>(*itr)->symbol() == SymbolType::Assignment)
		{
			const ParseSymbol* symb = dynamic_cast<const ParseSymbol*>(*itr);

			// Check what's to the left (next in reverse = what comes after itr)
			auto nextItr = itr + 1;
			const BaseParse* leftToken = (nextItr != list.rend()) ? *nextItr : nullptr;

			// Determine if either side involves a property
			bool rightIsProperty = previous && previous->type() == ParseType::Property;
			bool leftIsProperty = leftToken && leftToken->type() == ParseType::Property;

			// Neither side is a property — this is a plain assignment, leave it alone
			if (!rightIsProperty && !leftIsProperty)
			{
				if (setterProperty)
				{
					setterProperty->addParse(const_cast<BaseParse*>(parse));
					setterProperty->setFile(_currentFile.back());
					setterProperty->setLinePosition(parse->linePos());
					setterProperty->setPosition(parse->startingPos(), setterProperty->endingPos());
				}
				else
					newList.push_back(parse);
				previous = parse;
				continue;
			}

			// must have a value before the assignment symbol
			if (!previous)
			{
				_addError(ParseErrors::InvalidAssignment, symb);
				error = true;
				newList.push_back(symb);
				continue;
			}

			if (++itr == list.rend())
			{
				_addError(ParseErrors::MissingAssignment, symb);
				error = true;
				newList.push_back(symb);
				return false;
			}

			// setter — right side is a property
			if ((*itr)->type() == ParseType::Property)
			{
				ParseProperty* prop = const_cast<ParseProperty*>(
					dynamic_cast<const ParseProperty*>(*itr));

				ParseExpression* expr = new ParseExpression(prop->line());
				if (setterProperty)
				{
					expr->setLinePosition(setterProperty->linePos());
					expr->setFile(_currentFile.back());
					expr->setPosition(setterProperty->startingPos(),
						setterProperty->endingPos());
					for (auto eItr = setterProperty->list().rbegin();
						eItr != setterProperty->list().rend(); eItr++)
						expr->addParse(const_cast<BaseParse*>(*eItr));
					setterProperty->clearList();
					delete setterProperty;
					setterProperty = NULL;
				}
				else
				{
					if (previous->type() == ParseType::Variable)
					{
						const ParseVariable* vari =
							dynamic_cast<const ParseVariable*>(previous);
						ParseVariable* newVari = new ParseVariable(
							vari->line(), vari->data(), &vari->currentDataTypes());
						newVari->setFromParse(vari);
						previous = newVari;
					}
					else
						newList.pop_back();

					expr->setLinePosition(parse->linePos());
					expr->setFile(_currentFile.back());
					expr->setPosition(parse->startingPos(), parse->endingPos());
					expr->addParse(const_cast<BaseParse*>(previous));
				}
				prop->setSetter(expr);
				newList.push_back(prop);
				delete symb;
				previous = *itr;
				continue;
			}
			else if ((*itr)->type() == ParseType::Expression &&
				(*itr)->type() != ParseType::Property)
			{
				ParseExpression* prevExpr = const_cast<ParseExpression*>(
					dynamic_cast<const ParseExpression*>(*itr));
				if (prevExpr->size() == 1)
				{
					auto item = prevExpr->list().at(0);
					if (item->type() == ParseType::Property)
					{
						ParseProperty* itemProp = const_cast<ParseProperty*>(
							dynamic_cast<const ParseProperty*>(item));
						ParseExpression* expr = new ParseExpression(itemProp->line());
						expr->setLinePosition(parse->linePos());
						expr->setFile(_currentFile.back());
						expr->setPosition(parse->startingPos(), parse->endingPos());
						itemProp->setSetter(expr);
						expr->addParse(const_cast<BaseParse*>(previous));
						previous = *itr;
						setterProperty = NULL;
						delete symb;
						continue;
					}
					else if (!(item->type() == ParseType::Symbol &&
						dynamic_cast<const ParseSymbol*>(item)->symbol() ==
						SymbolType::CloseArray))
					{
						_addError(ParseErrors::InvalidReturnValue, item);
						error = true;
					}
				}
				else
				{
					_addError(ParseErrors::InvalidReturnValue, parse);
					error = true;
				}
			}
			// getter
			else
			{
				if (previous && previous->type() == ParseType::Property)
				{
					ParseProperty* prop = const_cast<ParseProperty*>(
						dynamic_cast<const ParseProperty*>(previous));

					if ((*itr)->type() == ParseType::Expression)
					{
						ParseExpression* expr = const_cast<ParseExpression*>(
							dynamic_cast<const ParseExpression*>(*itr));
						if (expr->size() == 1)
						{
							auto item = expr->list().at(0);
							if (item->type() == ParseType::Variable)
							{
								ParseVariable* itemVar = const_cast<ParseVariable*>(
									dynamic_cast<const ParseVariable*>(item));
								ParseVariable* newVar = new ParseVariable(
									itemVar->line(), itemVar->name(),
									&itemVar->currentDataTypes());
								newVar->setFromParse(itemVar);
								prop->setGetter(newVar);
								delete symb;
								continue;
							}
							else if (item->type() == ParseType::Property)
							{
								ParseProperty* itemProp = const_cast<ParseProperty*>(
									dynamic_cast<const ParseProperty*>(item));
								ParseExpression* expr = new ParseExpression(
									itemProp->line());
								expr->setLinePosition(parse->linePos());
								expr->setFile(_currentFile.back());
								expr->setPosition(parse->startingPos(),
									parse->endingPos());
								itemProp->setSetter(expr);
								expr->addParse(const_cast<BaseParse*>(*itr));
								setterProperty = expr;
								previous = expr;
								delete symb;
								continue;
							}
							else if (!(item->type() == ParseType::Symbol &&
								dynamic_cast<const ParseSymbol*>(item)->symbol()
								== SymbolType::CloseArray))
							{
								_addError(ParseErrors::InvalidReturnValue, item);
								error = true;
							}
						}
						else
						{
							_addError(ParseErrors::InvalidReturnValue, parse);
							error = true;
						}
					}
					else if ((*itr)->type() == ParseType::Array)
					{
						ParseArray* arr = const_cast<ParseArray*>(
							dynamic_cast<const ParseArray*>(*itr));
						arr->setAssign(prop);
						newList.pop_back();
						newList.push_back(arr);
						delete symb;
					}
					else if ((*itr)->type() == ParseType::Variable ||
						(*itr)->type() == ParseType::Property)
					{
						prop->setGetter(const_cast<BaseParse*>(*itr));
						newList.pop_back();
						newList.push_back(prop);
						delete symb;
					}
					else if ((*itr)->type() == ParseType::Symbol &&
						dynamic_cast<const ParseSymbol*>(*itr)->symbol() ==
						SymbolType::CloseArray)
					{
						newList.pop_back();
						getterArray.clear();
						getterArray.push_back(previous);
						getterArray.push_back(symb);
						getterArray.push_back(*itr);
					}
					else
					{
						delete symb;
						_addError(ParseErrors::InvalidReturnValue, *itr);
						newList.push_back(*itr);
						error = true;
					}
				}
				// Left side is a property but right (previous) isn't — 
				// still a plain assignment, leave it alone
				else
				{
					if (setterProperty)
					{
						setterProperty->addParse(const_cast<BaseParse*>(parse));
						setterProperty->setFile(_currentFile.back());
						setterProperty->setLinePosition(parse->linePos());
						setterProperty->setPosition(parse->startingPos(),
							setterProperty->endingPos());
					}
					else
						newList.push_back(parse);
					// push back the token we advanced past
					newList.push_back(*itr);
					itr--; // undo the advance since we didn't consume it
					previous = parse;
					continue;
				}
			}
		}
		else if (!getterArray.empty())
		{
			getterArray.push_back(*itr);
		}
		else if (setterProperty)
		{
			setterProperty->addParse(const_cast<BaseParse*>(*itr));
			setterProperty->setFile(_currentFile.back());
			setterProperty->setLinePosition((*itr)->linePos());
			setterProperty->setPosition((*itr)->startingPos(),
				setterProperty->endingPos());
		}
		else if ((*itr)->type() == ParseType::Property)
			newList.push_back(*itr);
		else
		{
			setterProperty = new ParseExpression((*itr)->line());
			setterProperty->setLinePosition((*itr)->linePos());
			setterProperty->setFile(_currentFile.back());
			setterProperty->setPosition((*itr)->startingPos(), (*itr)->endingPos());
			setterProperty->addParse(const_cast<BaseParse*>(*itr));
		}
		previous = *itr;
	}

	if (!getterArray.empty())
	{
		for (auto itr = getterArray.begin(); itr != getterArray.end(); itr++)
			newList.insert(newList.begin(), *itr);
		getterArray.clear();
	}

	if (setterProperty)
	{
		for (auto eItr = setterProperty->list().rbegin();
			eItr != setterProperty->list().rend(); eItr++)
			newList.push_back(*eItr);
		setterProperty->clearList();
		delete setterProperty;
	}

	return !error;
}
bool CScriptParser::parseConstants(const std::vector<const BaseParse*>& list, std::vector<const BaseParse*>& newList)
{
	bool error = false;
	const BaseParse* previous = NULL;
	for (auto itr = list.begin(); itr != list.end(); itr++)
	{
		if (error)
		{
			newList.push_back(*itr);
			continue;
		}

		if ((*itr)->type() == ParseType::Keyword)
		{
			const ParseKeyword* keyword = dynamic_cast<const ParseKeyword*>(*itr);

			// special handling for goto command
			if (previous && previous->type() == ParseType::Keyword)
			{
				const ParseKeyword* prevKeyword = dynamic_cast<const ParseKeyword*>(previous);

				auto func = _data->findGlobalFunction(prevKeyword->keyword());
				if (func && (func->id == _data->gotoCommand() || func->id == _data->gosubCommand()))
				{
					newList.push_back(new ParseLabel(keyword));
					previous = newList.back();
					delete* itr;
					continue;
				}
			}
			// ignore properties/object function
			if (previous && previous->type() == ParseType::Symbol && dynamic_cast<const ParseSymbol*>(previous)->symbol() == SymbolType::Object)
			{
				newList.push_back(*itr);
				previous = *itr;
				continue;
			}

			// first check if its a condition
			auto condition = parseCondition(keyword->keyword());
			if (condition)
			{
				condition->setFromParse(keyword);
				newList.push_back(condition);
				delete* itr; // keyword replaced by condition — don't fall through
				previous = condition;
				continue;
			}
			// "function"/"sub" keywords — pass through for _parseFunctionDefinition/
			// _parseSubDefinition to handle
			if (keyword->keyword() == L"function" || keyword->keyword() == L"sub")
			{
				newList.push_back(*itr);
				previous = *itr;
				continue;
			}

			// "void" — treat as DATATYPE_NULL for function return type declarations
			if (keyword->keyword() == L"void")
			{
				const ConstantData* nullConst = _data->findConstant(L"DATATYPE_NULL");
				if (nullConst)
				{
					ParseConstant* c = new ParseConstant(keyword->line(), nullConst);
					c->setFromParse(keyword);
					newList.push_back(c);
					delete* itr;
				}
				else
				{
					// DATATYPE_NULL not found — pass through as-is
					newList.push_back(*itr);
				}
				previous = newList.back();
				continue;
			}

			// is a function
			else if ((itr + 1) != list.end() && (*(itr + 1))->type() == ParseType::Brackets)
			{
				newList.push_back(*itr);
				previous = *itr;
				continue;
			}
			else
			{
				// now check for the constant
				if (_data->findSpecialKeyword(keyword->keyword()))
				{
					newList.push_back(*itr);
					previous = *itr;
					continue;
				}

				// If we're inside a local-scoped user function, every $variable
				// reference is mangled to a uniquely-named global variable so it
				// can never collide with or be visible to other functions/subs.
				std::wstring lookupName = keyword->keyword();
				if (!_currentUserFunction.empty() && !lookupName.empty() && lookupName[0] == L'$')
				{
					std::wstring mangled = _mangleVarName(lookupName, _currentUserFunction);
					_mangledToOriginal[mangled] = lookupName; // remember original for display
					lookupName = mangled;
				}

				auto constant = parseConstant(lookupName);
				constant->setFromParse(keyword);
				if (constant->type() == ParseType::Failed)
				{
					_errors.push_back(dynamic_cast<ParseFail*>(constant));
					error = true;
				}
				else
				{
					newList.push_back(constant);
					if (constant->type() == ParseType::Variable)
					{
						const ParseVariable* vari = dynamic_cast<const ParseVariable*>(constant);
						const wchar_t c = vari->name().at(1);
						if ((c >= '0' && c <= '9') || c == '.')
						{
							error = true;
							ParseFail* fail = new ParseFail(constant, ParseErrors::InvalidVariableName);
							fail->addData(vari->name());
							_errors.push_back(fail);
						}
					}
				}
			}
			delete* itr;
			continue;
		}
		else if ((*itr)->type() == ParseType::Namespace)
		{
			// if next is brackets, pass through — parseFunctions will handle the function call
			if ((itr + 1) != list.end() && (*(itr + 1))->type() == ParseType::Brackets)
			{
				newList.push_back(*itr);
				previous = *itr;
				continue;
			}

			const ParseNamespace* ns = dynamic_cast<const ParseNamespace*>(*itr);
			const ConstantData* c = _data->findConstant(ns->namespaceString(), ns->keyword());
			if (c)
			{
				ParseConstant* constant = new ParseConstant(ns->line(), c);
				constant->setLinePosition(ns->linePos());
				constant->setFile(_currentFile.back());
				constant->setPosition(ns->startingPos(), ns->endingPos());
				newList.push_back(constant);
				delete ns;
				previous = constant;
				continue;
			}

			_addError(ParseErrors::UnknownConstant, ns);
			delete ns;
			error = true;
			continue;
		}
		else if ((*itr)->type() == ParseType::Brackets)
		{
			ParseBrackets* brackets = const_cast<ParseBrackets*>(dynamic_cast<const ParseBrackets*>(*itr));

			// Resolve namespace constants (e.g. RaceFlag::NPC) inside brackets
			// before recursing into parseConstants — _parseNamespaces was only
			// run on the top-level list in _parseDataList, not inside brackets.
			std::vector<const BaseParse*> nsResolved(brackets->constList());
			_parseNamespaces(nsResolved);
			brackets->clear();
			for (auto bItr = nsResolved.begin(); bItr != nsResolved.end(); bItr++)
				brackets->addParse(const_cast<BaseParse*>(*bItr));

			std::vector<const BaseParse*> createdList;
			if (!parseConstants(brackets->constList(), createdList))
				error = true;

			brackets->clear();
			for (auto bItr = createdList.begin(); bItr != createdList.end(); bItr++)
				brackets->addParse(const_cast<BaseParse*>(*bItr));
		}

		newList.push_back(*itr);
		previous = *itr;
	}

	return !error;
}

bool CScriptParser::_checkListOrder(const BaseParse* parse, ParseErrors errorType)
{
	if (parse->type() == ParseType::Brackets)
	{
		if (!_checkListOrder(dynamic_cast<const ParseBrackets*>(parse)->constList(), errorType))
			return false;
	}
	else if (parse->type() == ParseType::Array)
	{
		const ParseArray* arr = dynamic_cast<const ParseArray*>(parse);
		if (arr->value() && arr->value()->type() == ParseType::Brackets)
		{
			if (!_checkListOrder(dynamic_cast<const ParseBrackets*>(arr->value())->constList(), ParseErrors::DataBeforeEndArray))
				return false;
		}
		else if (arr->value() && arr->value()->type() == ParseType::Expression)
		{
			if (!_checkListOrder(dynamic_cast<const ParseExpression*>(arr->value())->list(), ParseErrors::DataBeforeEndArray))
				return false;
		}
		if (arr->value2() && arr->value2()->type() == ParseType::Brackets)
		{
			if (!_checkListOrder(dynamic_cast<const ParseBrackets*>(arr->value2())->constList(), ParseErrors::DataBeforeEndArray))
				return false;
		}
		else if (arr->value2() && arr->value2()->type() == ParseType::Expression)
		{
			if (!_checkListOrder(dynamic_cast<const ParseExpression*>(arr->value2())->list(), ParseErrors::DataBeforeEndArray))
				return false;
		}
		if (arr->assign() && arr->assign()->type() == ParseType::Brackets)
		{
			if (!_checkListOrder(dynamic_cast<const ParseBrackets*>(arr->assign())->constList(), errorType))
				return false;
		}
		if (arr->assign() && arr->assign()->type() == ParseType::Expression)
		{
			if (!_checkListOrder(dynamic_cast<const ParseExpression*>(arr->assign())->list(), errorType))
				return false;
		}
	}
	else if (parse->type() == ParseType::Function)
	{
		const ParseFunction* func = dynamic_cast<const ParseFunction*>(parse);
		if (func->arguments())
		{
			for (unsigned int i = 0; i < func->arguments()->count(); i++)
			{
				auto p = func->arguments()->get(i);
				if (p->type() == ParseType::Expression)
				{
					if (!_checkListOrder(dynamic_cast<const ParseExpression*>(p)->list(), errorType))
						return false;
				}
			}
		}
	}
	else if (parse->type() == ParseType::Property)
	{
		const ParseProperty* prop = dynamic_cast<const ParseProperty*>(parse);
		if (prop->setter())
		{
			if (!_checkListOrder(prop->setter(), errorType))
				return false;
		}
		else if (prop->getter())
		{
			if (!_checkListOrder(prop->getter(), errorType))
				return false;
		}
	}
	else if (parse->type() == ParseType::Expression)
	{
		if (!_checkListOrder(dynamic_cast<const ParseExpression*>(parse)->list(), errorType))
			return false;
	}
	return true;
}
bool CScriptParser::_checkListOrder(const std::vector<const BaseParse*>& list, ParseErrors errorType)
{
	auto isBracket = [](const BaseParse* parse)
		{
			if (parse->type() == ParseType::Symbol)
			{
				const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parse);
				switch (sym->symbol())
				{
				case SymbolType::CloseBracket:
				case SymbolType::OpenBracket:
				case SymbolType::StartBlock:
				case SymbolType::EndBlock:
					return true;
				}
			}

			return false;
		};

	const BaseParse* previous = NULL;
	for (auto itr = list.begin(); itr != list.end(); itr++)
	{
		const BaseParse* parse = *itr;
		if (parse->type() == ParseType::Brackets || parse->type() == ParseType::Expression)
		{
			if (!_checkListOrder(parse, errorType))
				return false;
			previous = NULL;
			continue;
		}
		else if (parse->type() == ParseType::Symbol)
		{
			const ParseSymbol* symbol = dynamic_cast<const ParseSymbol*>(parse);
			if (symbol->symbol() == SymbolType::Unknown)
			{
				ParseFail* fail = new ParseFail(parse, ParseErrors::InvalidSymbol);
				fail->addData(parse->stringData());
				_errors.push_back(fail);
				return false;
			}
		}
		else
		{
			if (!_checkListOrder(parse, errorType))
				return false;
		}

		if (previous)
		{
			bool isPreviousSymbol = previous->type() == ParseType::Symbol || previous->type() == ParseType::Operator;
			bool isCurrentSymbol = parse->type() == ParseType::Symbol || parse->type() == ParseType::Operator;

			// ignore brackets
			if (!isBracket(previous) && !isBracket(parse) && previous->type() != ParseType::Condition && ((!isPreviousSymbol && !isCurrentSymbol) || (isPreviousSymbol && isCurrentSymbol)))
			{
				// make exception for the assignment operator.  Non urary operators will be caught later
				bool exception = false;
				if (previous->type() == ParseType::Symbol && dynamic_cast<const ParseSymbol*>(previous)->symbol() == SymbolType::Assignment)
					exception = true;

				// Allow post-run inc/dec function between two Array nodes
				if (previous->type() == ParseType::Array &&
					parse->type() == ParseType::Function)
				{
					const ParseFunction* func = dynamic_cast<const ParseFunction*>(parse);
					if (func->isPostRun())
						exception = true;
				}

				// Allow setter Array to follow a post-run inc/dec function
				if (previous->type() == ParseType::Function &&
					parse->type() == ParseType::Array)
				{
					const ParseFunction* prevFunc = dynamic_cast<const ParseFunction*>(previous);
					if (prevFunc->isPostRun())
						exception = true;
				}

				// check if there is an "else"
				if (previous->type() == ParseType::Function && parse->type() == ParseType::Function)
				{
					auto prevFunc = dynamic_cast<const ParseFunction*>(previous);
					if (prevFunc->function() == L"else")
						exception = true;
					else if (prevFunc->condition())
						exception = true;
				}
				else if (previous->type() == ParseType::Array)
				{
					auto prevArr = dynamic_cast<const ParseArray*>(previous);
					if (prevArr->assignment() && prevArr->assignment()->type() == ParseType::Condition)
						exception = true;
				}
				// check for a function condition
				else if (previous->type() == ParseType::Function)
				{
					auto prevFunc = dynamic_cast<const ParseFunction*>(previous);
					if (prevFunc->condition())
						exception = true;
				}

				if (parse->type() == ParseType::Operator)
				{
					const ParseOperator* oper = dynamic_cast<const ParseOperator*>(parse);
					if (oper->isOperSingle())
						exception = true;
				}

				// if we have 2 properties next to each other, then allow them
				if (previous->type() == ParseType::Property && parse->type() == ParseType::Property)
				{
					if (dynamic_cast<const ParseProperty*>(previous)->getter() && dynamic_cast<const ParseProperty*>(parse)->setter())
						exception = true;
				}

				if (!exception)
				{
					ParseFail* fail = new ParseFail(parse, errorType);
					fail->addData(parse->data());
					_errors.push_back(fail);
					return false;
				}
			}
		}

		previous = parse;
	}

	return true;
}

bool CScriptParser::parseFunctions(const std::vector<const BaseParse*>& originalList, std::vector<const BaseParse*>& parseList)
{
	const BaseParse* previous = NULL;
	ParseFunction* function = NULL;

	bool error = false;
	for (auto itr = originalList.rbegin(); itr != originalList.rend(); itr++)
	{
		const BaseParse* parse = *itr;

		if (error)
		{
			parseList.push_back(parse);
			continue;
		}

		if (parse->type() == ParseType::Brackets)
		{
			const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(parse);
			std::vector<const BaseParse*> newList;
			if (!parseFunctions(brackets->constList(), newList))
				return false;
			const_cast<ParseBrackets*>(brackets)->clear();
			for (auto bItr = newList.begin(); bItr != newList.end(); bItr++)
				const_cast<ParseBrackets*>(brackets)->addParse(const_cast<BaseParse*>(*bItr));
			parseList.insert(parseList.begin(), brackets);
		}

		if (parse->type() == ParseType::Operator)
		{
			parseList.insert(parseList.begin(), parse);
			function = NULL;
		}
		else if (parse->type() == ParseType::Keyword)
		{
			const ParseKeyword* keyword = dynamic_cast<const ParseKeyword*>(parse);
			if (previous && previous->type() == ParseType::Brackets)
			{
				ParseBrackets* brackets = const_cast<ParseBrackets*>(dynamic_cast<const ParseBrackets*>(previous));

				// ── Macro calls are handled by _parseMacro, not here ─────────
				if (_data->findMacro(keyword->keyword()))
				{
					parseList.insert(parseList.begin(), parse);
					previous = parse;
					continue;
				}

				// create the new function parse
				ParseFunction* func = new ParseFunction(keyword->line(), keyword->keyword());
				func->setPosition(keyword->startingPos(), brackets->endingPos());
				func->setLinePosition(keyword->linePos());
				func->setFile(_currentFile.back());
				func->setData(CombineStrings(keyword->data(), brackets->data()));

				// convert the brackets to an arguments list
				ParseArguments* args = new ParseArguments(brackets->line());
				args->setFromParse(brackets);
				func->setArguments(args);
				parseList.erase(parseList.begin());
				// "func(...)->other(...)": this call is the object of the function that follows the '->'
				bool isObject = parseList.size() >= 2 && parseList[0]->type() == ParseType::Symbol &&
					dynamic_cast<const ParseSymbol*>(parseList[0])->symbol() == SymbolType::Object &&
					parseList[1]->type() == ParseType::Function && !dynamic_cast<const ParseFunction*>(parseList[1])->object();
				if (isObject)
				{
					ParseFunction* outer = const_cast<ParseFunction*>(dynamic_cast<const ParseFunction*>(parseList[1]));
					const BaseParse* arrow = parseList[0];
					outer->setObject(func);
					parseList.erase(parseList.begin());
					delete arrow;
					function = outer;
				}
				else
				{
					parseList.insert(parseList.begin(), func);
					function = func;
				}

				delete keyword;

				// check for valid arguments
				auto fail = args->addArguments(brackets);

				brackets->clear();
				delete brackets;

				if (fail)
				{
					delete args;
					func->setArguments(NULL);
					_errors.push_back(fail);
					error = true;
					continue;
				}
				previous = isObject ? parseList.front() : function;
				continue;
			}
			// check for any special keywords
			else
			{
				unsigned int funcID = (keyword) ? _data->findSpecialKeyword(keyword->keyword()) : 0;
				if (funcID)
				{
					auto* func = _data->findGlobalFunction(keyword->keyword());
					if (func && func->id == funcID)
					{
						function = NULL;
						ParseFunction* newFunc = new ParseFunction(keyword->line(), keyword->keyword());
						if (!parseList.empty())
						{
							// add everything after as an expression
							ParseExpression* expr = new ParseExpression(keyword->line());
							expr->setFromParse(parseList.front());
							for (auto addItr = parseList.begin(); addItr != parseList.end(); addItr++)
							{
								expr->addParse(const_cast<BaseParse*>(*addItr));
								expr->setPosition(expr->startingPos(), (*addItr)->endingPos());
							}
							expr->setData(expr->line().substr(expr->startingPos(), expr->endingPos()));

							ParseArguments* args = new ParseArguments(keyword->line());
							args->setFromParse(expr);
							if (expr->size() == 1)
							{
								args->addParse(const_cast<BaseParse*>(expr->list().front()));
								expr->clearList();
								delete expr;
							}
							else
								args->addParse(expr);
							newFunc->setArguments(args);
							parseList.clear();
						}
						else
						{
							newFunc->setFromParse(keyword);
							ParseArguments* args = new ParseArguments(keyword->line());
							newFunc->setArguments(args);
						}
						parseList.insert(parseList.begin(), newFunc);
						delete keyword;
						previous = newFunc; // parse was just deleted
						continue;
					}
				}
			}
			parseList.insert(parseList.begin(), parse);
		}
		else if (parse->type() == ParseType::Namespace)
		{
			const ParseNamespace* ns = dynamic_cast<const ParseNamespace*>(parse);
			if (previous && previous->type() == ParseType::Brackets)
			{
				ParseBrackets* brackets = const_cast<ParseBrackets*>(dynamic_cast<const ParseBrackets*>(previous));

				// the arguments first: when several functions share the alias (array::sort) the argument count picks one
				ParseArguments* args = new ParseArguments(brackets->line());
				args->setFromParse(brackets);
				auto fail = args->addArguments(brackets);

				// Look up the namespace function to get the real global name
				const Function* fn = _data->findNamespaceFunction(ns->namespaceString(), ns->keyword(), fail ? -1 : static_cast<int>(args->count()));
				std::wstring funcName = fn ? fn->name : ns->keyword();

				ParseFunction* func = new ParseFunction(ns->line(), funcName);
				func->setPosition(ns->startingPos(), brackets->endingPos());
				func->setLinePosition(ns->linePos());
				func->setFile(_currentFile.back());
				func->setData(CombineStrings(ns->data(), brackets->data()));

				func->setArguments(args);
				parseList.erase(parseList.begin());
				// "ns::func(...)->other(...)": this call is the object of the function that follows the '->'
				bool nsIsObject = parseList.size() >= 2 && parseList[0]->type() == ParseType::Symbol &&
					dynamic_cast<const ParseSymbol*>(parseList[0])->symbol() == SymbolType::Object &&
					parseList[1]->type() == ParseType::Function && !dynamic_cast<const ParseFunction*>(parseList[1])->object();
				if (nsIsObject)
				{
					ParseFunction* outer = const_cast<ParseFunction*>(dynamic_cast<const ParseFunction*>(parseList[1]));
					const BaseParse* arrow = parseList[0];
					outer->setObject(func);
					parseList.erase(parseList.begin());
					delete arrow;
					function = outer;
				}
				else
				{
					parseList.insert(parseList.begin(), func);
					function = func;
				}

				delete ns;

				brackets->clear();
				delete brackets;

				if (fail)
				{
					delete args;
					func->setArguments(NULL);
					_errors.push_back(fail);
					error = true;
				}

				previous = nsIsObject ? parseList.front() : func; // parse (the namespace node) was just deleted
				continue;
			}
			parseList.insert(parseList.begin(), parse);
		}
		else if (parse->type() == ParseType::Condition)
		{
			const ParseCondition* cond = dynamic_cast<const ParseCondition*>(parse);
			if (cond->condition() == Conditions::Else)
			{
				ParseFunction* elseFunction = new ParseFunction(cond->line(), L"else");
				ParseArguments* arguments = new ParseArguments(L"");
				arguments->setLinePosition(cond->linePos());
				arguments->setFile(_currentFile.back());
				arguments->setPosition(cond->endingPos(), cond->endingPos());
				elseFunction->setArguments(arguments);
				elseFunction->setLinePosition(cond->linePos());
				elseFunction->setFile(_currentFile.back());
				elseFunction->setPosition(cond->startingPos(), cond->endingPos());
				elseFunction->setCondition(const_cast<ParseCondition*>(cond));
				parseList.insert(parseList.begin(), elseFunction);
			}
			else if (previous && previous->type() == ParseType::Brackets)
			{
				const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(previous);
				const BaseParse* baseItem = brackets->singleItem();
				if (baseItem)
				{
					if (baseItem->type() == ParseType::Function)
					{
						const ParseFunction* func = dynamic_cast<const ParseFunction*>(baseItem);
						const_cast<ParseFunction*>(func)->setCondition(const_cast<ParseCondition*>(cond));
						parseList.erase(parseList.begin());
						parseList.insert(parseList.begin(), func);
						const_cast<ParseBrackets*>(brackets)->clear();
						delete brackets;
					}
					else
						parseList.insert(parseList.begin(), parse);
				}
				else
					parseList.insert(parseList.begin(), parse);
			}
			else if (previous && previous->type() == ParseType::Function)
			{
				const ParseFunction* func = dynamic_cast<const ParseFunction*>(previous);
				const_cast<ParseFunction*>(func)->setCondition(const_cast<ParseCondition*>(cond));
			}
			else if (!parseList.empty() && parseList.front()->type() == ParseType::Function)
			{
				// Handles: START $object->func(...)
				// After the -> handler consumes the object variable, 'previous' points to the
				// variable, not the function. The function is at the front of parseList with
				// its _object already set — attach the condition there instead.
				const ParseFunction* func = dynamic_cast<const ParseFunction*>(parseList.front());
				if (func && func->object())
				{
					const_cast<ParseFunction*>(func)->setCondition(const_cast<ParseCondition*>(cond));
				}
				else
				{
					_addError(ParseErrors::InvalidCondition, cond);
					error = true;
				}
			}
			else
			{
				_addError(ParseErrors::InvalidCondition, cond);
				error = true;
			}
		}
		else if (parse->type() != ParseType::Brackets)
		{
			bool dontAdd = false;
			if (previous)
			{
				if (previous->type() == ParseType::Symbol)
				{
					const ParseSymbol* symbol = dynamic_cast<const ParseSymbol*>(previous);
					if (symbol->symbol() == SymbolType::Object)
					{
						if (function && !function->object())
						{
							function->setObject(const_cast<BaseParse*>(parse));
							parseList.erase(parseList.begin());
							delete previous;
							dontAdd = true;
						}
					}
					else if (symbol->symbol() == SymbolType::Assignment)
					{
						if (function && !function->returnVariable())
						{
							if (parse->type() == ParseType::Variable)
							{
								function->setReturnVariable(const_cast<ParseVariable*>(dynamic_cast<const ParseVariable*>(parse)));
								parseList.erase(parseList.begin());
								delete previous;
								dontAdd = true;
							}
							else if (parse->type() != ParseType::Property && !(parse->type() == ParseType::Symbol && dynamic_cast<const ParseSymbol*>(parse)->symbol() == SymbolType::CloseArray))
							{
								_addError(ParseErrors::InvalidReturnValue, parse);
								error = true;
							}
						}
					}
				}
			}

			if (parse && parse->type() == ParseType::Symbol)
			{
				// check if the function is inside an array
				const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parse);
				if (sym->symbol() == SymbolType::OpenArray)
					function = NULL;
			}

			if (!dontAdd)
				parseList.insert(parseList.begin(), parse);
		}

		previous = parse;
	}

	return !error;
}


bool CScriptParser::_parseExpressions(const std::vector<const BaseParse*>& originalList, std::vector<const BaseParse*>& parseList)
{
	auto finalise = [](ParseExpression* expression)
		{
			if (expression->condition() && expression->list().front()->type() == ParseType::Brackets && expression->list().size() == 1)
			{
				const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(expression->list().front());
				expression->clearList();

				if (brackets->singleItem() && brackets->singleItem()->type() == ParseType::Expression)
				{
					const ParseExpression* exp = dynamic_cast<const ParseExpression*>(brackets->singleItem());
					for (auto itr = exp->list().begin(); itr != exp->list().end(); itr++)
						expression->addParse(const_cast<BaseParse*>(*itr));
					const_cast<ParseExpression*>(exp)->clearList();
					delete exp;
				}
				else
				{
					for (auto itr = brackets->list().begin(); itr != brackets->list().end(); itr++)
						expression->addParse(const_cast<BaseParse*>(*itr));
				}
				const_cast<ParseBrackets*>(brackets)->clear();
				delete brackets;
			}
		};

	auto compact = [](ParseExpression* expression)
		{
			if (expression->list().size() == 2)
			{
				if (expression->list()[0]->type() == ParseType::Operator && dynamic_cast<const ParseOperator*>(expression->list()[0])->operType() == Operators::Subtract && expression->list()[1]->type() == ParseType::Integer)
				{
					ParseInteger* integer = const_cast<ParseInteger*>(dynamic_cast<const ParseInteger*>(expression->list()[1]));
					integer->negate();
					expression->clearList();
					expression->addParse(integer);
				}
			}
		};

	auto internalExpression = [](ParseExpression* expr, std::vector<const BaseParse*>& newList)
		{
			expr->clearList();
			if (newList.size() == 1)
			{
				if (newList.front()->type() == ParseType::Expression)
				{
					ParseExpression* iExpr = const_cast<ParseExpression*>(dynamic_cast<const ParseExpression*>(newList.front()));
					for (auto eItr = iExpr->list().begin(); eItr != iExpr->list().end(); eItr++)
						expr->addParse(const_cast<BaseParse*>(*eItr));
					iExpr->clearList();
					delete iExpr;
				}
				else
					expr->addParse(const_cast<BaseParse*>(newList.front()));
			}
			else
			{
				for (auto eItr = newList.begin(); eItr != newList.end(); eItr++)
					expr->addParse(const_cast<BaseParse*>(*eItr));
			}
		};

	bool error = false;

	ParseExpression* expression = NULL;
	const BaseParse* previous = NULL;
	for (auto itr = originalList.begin(); itr != originalList.end(); itr++)
	{
		if (error)
		{
			parseList.push_back(*itr);
			continue;
		}

		const BaseParse* parse = *itr;

		if (!expression)
		{
			expression = new ParseExpression(parse->line());
			parseList.push_back(expression);
		}

		if (parse->type() == ParseType::Condition)
		{
			const ParseCondition* cond = dynamic_cast<const ParseCondition*>(parse);
			if (expression->condition())
			{
				error = true;
				ParseFail* fail = new ParseFail(parse, ParseErrors::InvalidDoubleCondition);
				_errors.push_back(fail);
			}
			else if (expression->size() > 0)
			{
				// Condition seen after expression content — start a new expression
				finalise(expression);
				expression = new ParseExpression(parse->line());
				parseList.push_back(expression);
				expression->setCondition(const_cast<ParseCondition*>(cond));
				previous = cond;
				continue;
			}
			else
			{
				expression->setCondition(const_cast<ParseCondition*>(cond));
				previous = cond;
				continue;
			}
		}

		else if (parse->type() == ParseType::Symbol)
		{
			const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parse);
			if (sym->symbol() == SymbolType::Assignment)
			{
				if (expression->assignment())
				{
					// Second assignment in chain: $x = $y = value
					// The last item in the current expression list is the new assignment variable ($y).
					// Finalise the current expression ($x = $y), start a new one ($y = value).
					if (!previous || previous->type() != ParseType::Variable)
					{
						error = true;
						_addError(ParseErrors::InvalidVariable, previous ? previous : parse);
					}
					else
					{
						// Remove $y from the current expression list — it becomes the
						// assignment target of the new inner expression, but also
						// remains as the value in the outer expression ($x = $y).
						ParseVariable* chainVar = const_cast<ParseVariable*>(
							dynamic_cast<const ParseVariable*>(previous));

						// Create a copy of $y for chainExpr's assignment — the original
						// stays in expression->list() as the value for $x = $y.
						// Owned exclusively by chainExpr via setAssignment — do NOT add to _createdData.
						ParseVariable* chainVarCopy = new ParseVariable(*chainVar);

						// Insert the new inner expression ($y = value) BEFORE the current
						// outer expression ($x = $y) so it executes first.
						ParseExpression* chainExpr = new ParseExpression(parse->line());
						auto curPos = std::find(parseList.begin(), parseList.end(),
							static_cast<const BaseParse*>(expression));
						parseList.insert(curPos, chainExpr);

						delete sym;
						chainExpr->setAssignment(chainVarCopy);
						previous = parse;
						expression = chainExpr;
						continue;
					}
				}
				else
				{
					if (!previous)
					{
						error = true;
						ParseFail* fail = new ParseFail(parse, ParseErrors::MissingAssignment);
						_errors.push_back(fail);
					}
					else if (previous->type() != ParseType::Variable)
					{
						error = true;
						_addError(ParseErrors::InvalidVariable, previous);
					}
					else
					{
						delete sym;
						expression->removeLastParse();
						expression->setAssignment(const_cast<ParseVariable*>(dynamic_cast<const ParseVariable*>(previous)));
						previous = parse;
						continue;
					}
				}
			}
			else if (sym->symbol() == SymbolType::StartBlock)
			{
				if (previous && (previous->type() == ParseType::Function || previous->type() == ParseType::Array))
				{
					// If previous is a post-run function (e.g. inc from $i++), the condition
					// belongs to the last finalised expression in parseList, not the current one.
					const ParseFunction* prevFn = (previous->type() == ParseType::Function)
						? dynamic_cast<const ParseFunction*>(previous) : nullptr;
					if (prevFn && prevFn->isPostRun() && parseList.size() >= 2)
					{
						// After finalise(), a new empty expression is at parseList.back().
						// The if($i++) expression is at parseList[size-2].
						const ParseExpression* expr = nullptr;
						for (int pi = static_cast<int>(parseList.size()) - 1; pi >= 0; pi--)
						{
							if (parseList[pi]->type() == ParseType::Expression)
							{
								const ParseExpression* candidate = dynamic_cast<const ParseExpression*>(parseList[pi]);
								if (candidate->condition())
								{
									expr = candidate;
									break;
								}
							}
						}
						if (expr)
						{
							const_cast<ParseCondition*>(expr->condition())->setBlock(true);
							finalise(const_cast<ParseExpression*>(expr));
							delete parse;
							parse = NULL;
						}
					}
					else if (prevFn && prevFn->condition())
					{
						// else/elseif function: { opens the block — set isBlock on its condition.
						// The current empty expression is a placeholder; discard it.
						if (expression->size() == 0 && !parseList.empty() && parseList.back() == expression)
						{
							parseList.pop_back();
							delete expression;
							expression = NULL;
						}
						const_cast<ParseCondition*>(prevFn->condition())->setBlock(true);
						// Find the expression that holds this function and finalise it.
						for (int pi = static_cast<int>(parseList.size()) - 1; pi >= 0; pi--)
						{
							if (parseList[pi]->type() == ParseType::Expression)
							{
								ParseExpression* prevExpr = const_cast<ParseExpression*>(dynamic_cast<const ParseExpression*>(parseList[pi]));
								if (prevExpr)
								{
									finalise(prevExpr);
									break;
								}
							}
						}
						delete parse;
						parse = NULL;
					}
					else
					{
						// 'previous' is a Function/Array token but NOT a post-run function and
						// NOT an else/elseif. This happens when the if-expression was finalized
						// before { is encountered (e.g. `if (this->isInActiveSector())` on one
						// line, then `{` on the next). The condition lives in the most recently
						// finalized expression in parseList.  Search for it and call setBlock.
						bool foundCondInList = false;
						for (int pi = static_cast<int>(parseList.size()) - 1; pi >= 0; pi--)
						{
							if (parseList[pi]->type() == ParseType::Expression)
							{
								const ParseExpression* candidate = dynamic_cast<const ParseExpression*>(parseList[pi]);
								// skip conditions that already own a block: with nested ifs the enclosing
								// "if (...) {" is still in the list, and re-using it would leave this
								// condition without a block (and the closing brace unmatched)
								if (candidate->condition() && !candidate->condition()->isBlock())
								{
									const_cast<ParseCondition*>(candidate->condition())->setBlock(true);
									finalise(const_cast<ParseExpression*>(candidate));
									foundCondInList = true;
									break;
								}
							}
						}
						if (!foundCondInList)
						{
							// No Expression-with-condition in parseList yet, but the if-condition
							// may be attached directly to a Function (e.g. `if (this->method())` →
							// parseFunctions produces a Function whose condition() is the if-cond).
							// Search parseList for such a Function and call setBlock(true) on it.
							bool foundCondInFunc = false;
							for (int pi = static_cast<int>(parseList.size()) - 1; pi >= 0; pi--)
							{
								if (parseList[pi]->type() == ParseType::Expression)
								{
									const ParseExpression* candExpr = dynamic_cast<const ParseExpression*>(parseList[pi]);
									for (const auto* item : candExpr->list())
									{
										if (item->type() == ParseType::Function)
										{
											const ParseFunction* fn = dynamic_cast<const ParseFunction*>(item);
											// skip conditions that already own a block (an earlier
											// if/else-if branch of the same chain), otherwise the
											// real owner of this '{' is left without a block
											if (fn && fn->condition() && !fn->condition()->isBlock())
											{
												const_cast<ParseCondition*>(fn->condition())->setBlock(true);
												foundCondInFunc = true;
												break;
											}
										}
									}
									if (foundCondInFunc)
										break;
								}
							}
							if (!foundCondInFunc)
							{
								// Last resort: preserve { as a raw symbol in parseList so
								// _runDataList → _runParse can handle it via forceLastConditionBlock.
								if (expression && expression->size() == 0 &&
									!parseList.empty() && parseList.back() == expression)
								{
									parseList.pop_back();
									delete expression;
									expression = nullptr;
								}
								parseList.push_back(const_cast<BaseParse*>(parse));
								parse = NULL;
								expression = nullptr;
								previous = sym;
								continue;
							}
						}
						delete parse;
						parse = NULL;
					}
				}
				else if (previous && previous->type() == ParseType::Expression)
				{
					const ParseExpression* expr = dynamic_cast<const ParseExpression*>(previous);
					if (expr->condition())
					{
						// Guard against stale 'previous' pointers. After an inner while (or
						// any block) closes and control returns to the outer _parseExpressions
						// call, 'previous' may still point to an expression from the inner
						// block's parseList — which is no longer the current parseList.
						// Calling setBlock(true) on a stale expr corrupts block tracking.
						// A valid 'previous' must be a member of the current parseList.
						bool exprInList = false;
						for (const auto* item : parseList)
						{
							if (item == expr)
							{
								exprInList = true;
								break;
							}
						}
						if (exprInList)
						{
							const_cast<ParseCondition*>(expr->condition())->setBlock(true);
							finalise(const_cast<ParseExpression*>(expr));
						}
						else
						{
						}
					}
					delete parse;
					parse = NULL;
				}
				else if (expression && expression->condition())
				{
					const_cast<ParseCondition*>(expression->condition())->setBlock(true);
					finalise(expression);
					expression = new ParseExpression(parse->line());
					parseList.push_back(expression);
					delete parse;
					parse = NULL;
				}
				else
				{
					// A lone { with no preceding condition in this parseLine batch means the
					// if/while-condition and its { arrived in separate parseLine calls
					// (e.g. the condition on line N and { on line N+1).
					// Preserve { as a raw ParseSymbol in parseList so it flows through to
					// _currentDataList and reaches _runDataList → _runParse StartBlock,
					// which will find the preceding condition expression and call setBlock(true).
					// Without this, the { is discarded and addEndBlock(false) fails (Error #5).
					// Mirror the } EndBlock handling: discard any empty in-progress expression,
					// keep { as a raw symbol, clear expression/previous.
					if (expression && expression->size() == 0 &&
						!parseList.empty() && parseList.back() == expression)
					{
						parseList.pop_back();
						delete expression;
						expression = nullptr;
					}
					parseList.push_back(const_cast<BaseParse*>(parse));
					parse = NULL;
					expression = nullptr;
					previous = sym;
					continue;
				}

				previous = parse;
			}
			else if (sym->symbol() == SymbolType::EndBlock || sym->symbol() == SymbolType::End)
			{
				if (!expression->size())
				{
					parseList.pop_back();
					delete expression;
				}
				else
				{
					// Expression already has content — finalise it before the }.
					finalise(expression);
				}
				if (!_macroParseStack.empty() && _macroParseStack.back()->isBlock())
				{
					// Inside a macro body: keep } as a raw ParseSymbol in parseList
					// so _runDataList → _runParse handles it as EndBlock
					// (calls addEndBlock / _emitWhileReEval). Do NOT wrap in an expression.
					parseList.push_back(parse);
					parse = NULL;
					expression = NULL;
					previous = sym;
					continue;
				}
				// Outside macro: create a fresh empty expression as before.
				expression = new ParseExpression(parse->line());
				parseList.push_back(expression);
			}
		}
		else if (parse->type() == ParseType::Brackets)
		{
			const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(parse);
			std::vector<const BaseParse*> newList;
			if (!_parseExpressions(brackets->constList(), newList))
				error = true;
			const_cast<ParseBrackets*>(brackets)->clear();
			for (auto bItr = newList.begin(); bItr != newList.end(); bItr++)
				const_cast<ParseBrackets*>(brackets)->addParse(const_cast<BaseParse*>(*bItr));
			newList.clear();

			if (expression->list().empty() && expression->condition())
			{
				expression->addParse(const_cast<BaseParse*>(parse));
				finalise(expression);
				previous = expression;
				expression = NULL;
				continue;
			}
		}
		else if (parse->type() == ParseType::Property)
		{
			ParseProperty* prop = const_cast<ParseProperty*>(dynamic_cast<const ParseProperty*>(parse));
			if (prop->setter())
			{
				if (prop->setter()->type() == ParseType::Expression)
				{
					ParseExpression* expr = const_cast<ParseExpression*>(dynamic_cast<const ParseExpression*>(prop->setter()));
					std::vector<const BaseParse*> newList;
					if (!_parseExpressions(expr->list(), newList))
						error = true;
					expr->clearList();
					if (newList.size() == 1)
					{
						delete expr;
						prop->setSetter(const_cast<BaseParse*>(newList.at(0)));
					}
					else
					{
						for (auto bItr = newList.begin(); bItr != newList.end(); bItr++)
							expr->addParse(const_cast<BaseParse*>(*bItr));
					}
					newList.clear();
				}
			}
		}
		else if (parse->type() == ParseType::Array)
		{
			const ParseArray* arr = dynamic_cast<const ParseArray*>(parse);
			if (arr->assign() && arr->assign()->type() == ParseType::Brackets)
			{
				const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(arr->assign());
				std::vector<const BaseParse*> newList;
				if (!_parseExpressions(brackets->constList(), newList))
					error = true;

				const_cast<ParseBrackets*>(brackets)->clear();
				if (newList.size() == 1)
				{
					const_cast<ParseArray*>(arr)->setAssign(const_cast<BaseParse*>(newList.front()));
					delete brackets;
				}
				else
				{
					for (auto bItr = newList.begin(); bItr != newList.end(); bItr++)
						const_cast<ParseBrackets*>(brackets)->addParse(const_cast<BaseParse*>(*bItr));
				}
				newList.clear();
			}
			else if (arr->assign() && arr->assign()->type() == ParseType::Expression)
			{
				ParseExpression* expr = const_cast<ParseExpression*>(dynamic_cast<const ParseExpression*>(arr->assign()));
				std::vector<const BaseParse*> newList;
				if (!_parseExpressions(expr->list(), newList))
					error = true;

				internalExpression(expr, newList);
			}

			if (arr->value() && arr->value()->type() == ParseType::Expression)
			{
				ParseExpression* expr = const_cast<ParseExpression*>(dynamic_cast<const ParseExpression*>(arr->value()));
				std::vector<const BaseParse*> newList;
				if (!_parseExpressions(expr->list(), newList))
					error = true;

				internalExpression(expr, newList);
			}
			if (arr->value2() && arr->value2()->type() == ParseType::Expression)
			{
				ParseExpression* expr = const_cast<ParseExpression*>(dynamic_cast<const ParseExpression*>(arr->value2()));
				std::vector<const BaseParse*> newList;
				if (!_parseExpressions(expr->list(), newList))
					error = true;

				internalExpression(expr, newList);
			}

			if (arr->assignment() && arr->assignment()->type() == ParseType::Condition)
			{
				expression->addParse(const_cast<BaseParse*>(parse));
				finalise(expression);
				expression = NULL;
				previous = parse;
				continue;
			}
		}
		else if (parse->type() == ParseType::Function)
		{
			const ParseFunction* func = dynamic_cast<const ParseFunction*>(parse);
			if (func->arguments())
			{
				std::vector<const BaseParse*> argList(func->arguments()->constList());
				auto args = const_cast<ParseArguments*>(func->arguments());
				args->clear();
				for (auto aItr = argList.begin(); aItr != argList.end(); aItr++)
				{
					auto p = *aItr;
					if (p->type() == ParseType::Brackets)
					{
						const ParseBrackets* b = dynamic_cast<const ParseBrackets*>(p);
						if (b->size() == 1)
						{
							args->addParse(const_cast<BaseParse*>(b->list().front()));
							delete b;
						}
						else if (b->size() > 1)
						{
							std::vector<const BaseParse*> newList;
							if (!_parseExpressions(b->constList(), newList))
								error = true;
							const_cast<ParseBrackets*>(b)->clear();
							if (newList.size() == 1)
							{
								args->addParse(const_cast<BaseParse*>(newList.front()));
								delete b;
							}
							else
							{
								for (auto bItr = newList.begin(); bItr != newList.end(); bItr++)
									const_cast<ParseBrackets*>(b)->addParse(const_cast<BaseParse*>(*bItr));
								args->addParse(const_cast<ParseBrackets*>(b));
							}
							newList.clear();
						}
					}
					else if (p->type() == ParseType::Expression)
					{
						ParseExpression* expr = const_cast<ParseExpression*>(dynamic_cast<const ParseExpression*>(p));
						std::vector<const BaseParse*> newList;
						error = !_parseExpressions(expr->list(), newList);

						expr->clearList();

						if (newList.size() == 1)
						{
							auto newExpr = newList.front();
							if (newExpr->type() == ParseType::Expression && dynamic_cast<const ParseExpression*>(newExpr)->size() == 1)
							{
								ParseExpression* iExpr = const_cast<ParseExpression*>(dynamic_cast<const ParseExpression*>(newExpr));
								args->addParse(const_cast<BaseParse*>(iExpr->list().front()));
								iExpr->clearList();
								delete iExpr;
							}
							else
							{
								const_cast<BaseParse*>(newExpr)->setFromParse(expr);
								args->addParse(const_cast<BaseParse*>(newExpr));
							}
							delete expr;
						}
						else
						{
							for (auto eItr = newList.begin(); eItr != newList.end(); eItr++)
								expr->addParse(const_cast<BaseParse*>(*eItr));
							args->addParse(expr);
						}
					}
					else
						args->addParse(const_cast<BaseParse*>(p));
				}
			}

			if (func->condition())
			{
				expression->addParse(const_cast<BaseParse*>(parse));
				finalise(expression);
				expression = NULL;
				previous = parse;
				continue;
			}
		}
		if (parse && expression) {
			expression->addParse(const_cast<BaseParse*>(parse));
			previous = parse;
		}
	}

	if (expression)
		compact(expression);
	if (expression)
		finalise(expression);

	// check for multiple line expression for if
	if (parseList.size() > 1)
	{
		std::vector<const BaseParse*> list(parseList);
		parseList.clear();

		const BaseParse* previous = NULL;
		for (auto itr = list.begin(); itr != list.end(); itr++)
		{
			parseList.push_back(*itr);

			const BaseParse* parse = *itr;
			if (parse->type() == ParseType::Expression && previous && previous->type() == ParseType::Expression)
			{
				const ParseExpression* prevExpr = dynamic_cast<const ParseExpression*>(previous);
				const ParseExpression* expr = dynamic_cast<const ParseExpression*>(parse);
				Conditions _hcobCondType = prevExpr->condition() ? prevExpr->condition()->condition() : Conditions::None;
				bool _hcobIsWhile = (_hcobCondType == Conditions::While || _hcobCondType == Conditions::WhileNot);
				if (!_hcobIsWhile && prevExpr->condition() && !prevExpr->condition()->isBlock() && expr->lineCount() > 1)
				{
					const_cast<ParseCondition*>(prevExpr->condition())->setBlock(true);
					const_cast<ParseCondition*>(prevExpr->condition())->setBlockCount(expr->lineCount(), "hcob-branch1");
					ParseSymbol* endBrace = new ParseSymbol(L"}", L"}");
					ParseExpression* newExpr = new ParseExpression(L"}");
					newExpr->addParse(endBrace);
					parseList.push_back(newExpr);
				}
				else if (prevExpr->condition() && !prevExpr->condition()->isBlock())
				{
					// If the single-line body contains continue or break, force a block.
					// This ensures the re-evaluation code can be inserted inside the
					// block before the continue, instead of becoming do if which has
					// no block to insert into.
					bool hasContinueOrBreak = false;
					for (auto item : expr->list())
					{
						if (item->type() == ParseType::Function)
						{
							const ParseFunction* fn = dynamic_cast<const ParseFunction*>(item);
							if (fn->function() == L"continue" || fn->function() == L"break")
							{
								hasContinueOrBreak = true;
								break;
							}
						}
					}
					if (hasContinueOrBreak)
					{
						const_cast<ParseCondition*>(prevExpr->condition())->setBlock(true);
						const_cast<ParseCondition*>(prevExpr->condition())->setBlockCount(1, "hcob-branch2");
						ParseSymbol* endBrace = new ParseSymbol(L"}", L"}");
						ParseExpression* newExpr = new ParseExpression(L"}");
						newExpr->addParse(endBrace);
						parseList.push_back(newExpr);
					}
					else
					{
					}
				}
			}

			previous = parse;
		}
	}


	// combine multiple arrays together to simplify the function
	if (!error)
	{
		for (auto itr = parseList.begin(); itr != parseList.end(); itr++)
			const_cast<BaseParse*>(*itr)->simplify();
	}


	return !error;
}

/**
 * checkStatus
 * Checks the previous and current parse status.  IF we match, we simply combine them, if they different, we then created a new Parse Data type
 *
 * \arg oldStatus		-	The status of the previous character
 * \arg	newStatus		-	The status of the current character
 * \arg str				-	The current string for our status
 * \arg c				-	The current character we are checking
 * \arg line			-	The full line, used when creating a new parse data type
 *
 * Returns the new parse type if its created, otherwise just NULL
 */
BaseParse* CScriptParser::checkStatus(ParseStatus oldStatus, ParseStatus newStatus, std::wstring& str, wchar_t c, const std::wstring& line)
{
	// if its the start, then we ignore anything from befor (although should be nothing)
	if (oldStatus == ParseStatus::Start)
		str = c;
	// the same status, so we just add it to the current string
	else if (oldStatus == newStatus)
		str += c;
	// check of a status, we can create the parse data and reset the current string
	else
	{
		BaseParse* parse = NULL;
		switch (oldStatus)
		{
		case ParseStatus::KeyWord:
			parse = new ParseKeyword(line, str);
			parse->setData(str); // data() must return the keyword, not the source line
			break;
		case ParseStatus::End: // end should be a single symbol, ie ;
		case ParseStatus::Symbol:
			if (str != L"(" && str != L")" && ParseOperator::ConvertOperator(str) != Operators::Unknown)
				parse = new ParseOperator(line, str);
			else
				parse = new ParseSymbol(line, str);
			parse->setData(str); // data() must return the symbol, not the source line
			break;
		case ParseStatus::Integer:
			{
				int intValue = 0;
				bool intOk = true;
				try { intValue = std::stoi(str); }
				catch (const std::exception&) { intOk = false; }
				parse = new ParseInteger(line, intValue);
				if (!intOk)
				{
					// literal does not fit in a 32 bit integer: report it against the line
					parse->setData(str);
					_addError(ParseErrors::InvalidInteger, parse);
				}
			}
			break;
		case ParseStatus::String:
			parse = new ParseString(line, str);
			break;
		}
		// set the string we used, so we can use it like (ie for Errors)
		if (parse)
		{
			parse->setData(str);
			if (newStatus == ParseStatus::Whitespace)
				parse->setWhitespaceAfter(true);
		}

		// clear the old string and start it again with the new status
		str.clear();
		str = c;

		return parse;
	}

	return NULL;
}

std::wstring Trim(const std::wstring& s)
{
	size_t start = s.find_first_not_of(L" \t\r\n");
	if (start == std::wstring::npos)
		return L"";

	size_t end = s.find_last_not_of(L" \t\r\n");
	return s.substr(start, end - start + 1);
}

std::wstring CScriptParser::_parseDefine(const std::wstring& line)
{
	if (_defines.empty())
		return line;

	// check if its another define
	bool checkPre = false;
	bool checkDefine = false;
	bool inBracket = false;
	bool doRest = false;
	std::wstring preprocessor;
	std::wstring newLine;
	std::wstring define;
	std::wstring rest;
	preprocessor.reserve(line.length());
	newLine.reserve(line.length());
	define.reserve(line.length());
	rest.reserve(line.length());
	for (size_t pos = 0; pos < line.length(); ++pos)
	{
		wchar_t c = line[pos];
		if (!doRest)
			newLine += c;

		if (doRest)
			rest += c;
		else if (inBracket)
		{
			if (c == ')')
			{
				c = line[++pos];
				while (pos < line.length() && (c == ' ' || c == '\t' || c == '\n' || c == '\r'))
				{
					newLine += c;
					c = line[++pos];
				}
				rest += c;
				doRest = true;
			}
		}
		else if (checkDefine)
		{
			if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.')
				;
			else if (c == '(')
				inBracket = true;
			else if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
			{
				c = line[++pos];
				while (pos < line.length() && (c == ' ' || c == '\t' || c == '\n' || c == '\r'))
				{
					newLine += c;
					c = line[++pos];
				}
				rest += c;
				doRest = true;
			}
		}
		else if (checkPre)
		{
			if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.')
				preprocessor += c;
			else if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
			{
				if (preprocessor == L"undef" || preprocessor == L"define" || preprocessor == L"ifdef")
					checkDefine = true;
				else
					break;
			}
		}
		else
		{
			// first check for preprocessor symbol
			if (c == '#')
				checkPre = true;
			// ignore the whitespace
			else if (c != ' ' && c != '\t' && c != '\n' && c != '\r')
				break;
			// break if its anything but whitespace or preprocessor '#'
		}
	}

	if (rest.empty())
	{
		rest = line;
		newLine.clear();
	}

	bool error = false;

	// first, find any define matching define
	std::wstring sLine = newLine;
	for (auto itr = _defines.begin(); itr != _defines.end(); itr++)
	{
		// Skip defines with no replacement value — they exist only for #ifdef checks
		// (a function-like define with an empty body, e.g. #define LOG(msg), expands to nothing)
		if (itr->second->list().empty() && itr->second->variables().empty())
			continue;

		std::wstring replaceLine;
		if (!itr->second->list().empty())
			replaceLine = itr->second->line().substr(itr->second->list().front()->startingPos(), itr->second->list().back()->endingPos() - itr->second->list().front()->startingPos());
		std::wstring processLine = rest;
		rest.clear();
		size_t startPos = 0;
		// find the define name only as a whole word, so LOG does not match inside LOGV or MY_LOG
		auto findWord = [&](const std::wstring& text, size_t from) -> size_t
		{
			auto isId = [](wchar_t c) { return iswalnum(c) || c == L'_' || c == L'$' || c == L'.'; };
			size_t f = text.find(itr->first, from);
			while (f != std::wstring::npos)
			{
				size_t e = f + itr->first.length();
				bool okBefore = (f == 0 || !isId(text[f - 1]));
				bool okAfter = (e >= text.length() || !(iswalnum(text[e]) || text[e] == L'_'));
				if (okBefore && okAfter)
					break;
				f = text.find(itr->first, f + 1);
			}
			return f;
		};
		size_t pos = findWord(processLine, startPos);
		while (pos != std::wstring::npos)
		{
			rest += processLine.substr(startPos, pos - startPos);

			// find any variables in brackets
			startPos = pos + itr->first.length();
			size_t checkPos = startPos;
			// move past whitespace
			while (processLine[checkPos] == ' ' || processLine[checkPos] == '\n' || processLine[checkPos] == '\r' || processLine[checkPos] == '\t')
				checkPos++;
			// check for open brackets
			if (processLine[checkPos] == '(')
			{
				// split anything into variables, seperated by comma ','
				std::vector<std::wstring> variables;
				startPos = ++checkPos;
				bool inString = false;
				while (processLine[checkPos] != ')' && checkPos < processLine.length())
				{
					if (processLine[checkPos] == '"')
					{
						if (processLine[checkPos - 1] != '\\')
							inString = !inString;
					}
					else if (!inString && processLine[checkPos] == ',')
					{
						variables.push_back(Trim(processLine.substr(startPos, checkPos - startPos)));
						startPos = checkPos + 1;
					}
					checkPos++;
				}

				//missing end bracket
				if (processLine[checkPos] != ')')
				{
					error = true;
					break;
				}

				variables.push_back(Trim(processLine.substr(startPos, checkPos - startPos)));
				startPos = checkPos + 1;

				if (!variables.empty())
				{
					auto& list = itr->second->variables();

					std::wstring oldReplace = replaceLine;
					replaceLine.clear();
					auto vItr = list.begin();
					for (auto vItr2 = variables.begin(); vItr != list.end() && vItr2 != variables.end(); vItr++, vItr2++)
					{
						size_t startPos = 0;
						// match the parameter name only as a whole word (so "a" does not match inside "count")
						auto findParam = [&](size_t from) -> size_t
						{
							auto isId = [](wchar_t c) { return iswalnum(c) || c == L'_' || c == L'$' || c == L'.'; };
							size_t f = oldReplace.find(*vItr, from);
							while (f != std::wstring::npos)
							{
								size_t e = f + vItr->length();
								if ((f == 0 || !isId(oldReplace[f - 1])) && (e >= oldReplace.length() || !(iswalnum(oldReplace[e]) || oldReplace[e] == L'_')))
									break;
								f = oldReplace.find(*vItr, f + 1);
							}
							return f;
						};
						size_t pos = findParam(startPos);
						while (pos != std::wstring::npos)
						{
							replaceLine += oldReplace.substr(startPos, pos - startPos);
							replaceLine += *vItr2;

							startPos = pos + vItr->length();
							pos = findParam(startPos);
						}

						// Carry any unmatched tail forward so the next parameter
						// substitution can still find and replace its placeholder.
						replaceLine += oldReplace.substr(startPos);
						oldReplace = replaceLine;
						replaceLine.clear();
					}
					// After all substitutions, oldReplace holds the final result
					replaceLine = oldReplace;
				}
			}

			if (!itr->second->list().empty())
				rest += replaceLine;

			pos = findWord(processLine, startPos);
		}
		if (error)
			break;

		rest += processLine.substr(startPos);
	}

	if (error)
		return line;

	return newLine + rest;
}

/**
 * parseLine
 * \arg	linePos		-	The current line position in the file, used for displaying errors/warnings
 * \arg sLine		-	The actual string for the line, should include everything from a line in the file
 *
 * This will take the line string and split into various data types, Symbols, Words and String
 * This data is then added to a list which can included data created from a previous line
 *
 * The data is then processed once it gets to an end ';' or '}'
 *
 * Any errors will add a ParseFail type to the errors list, and will return false to indicate an error was found
 * These errors contains the complete line, and the position within the line the error was found
 */
bool CScriptParser::parseLine(size_t linePos, const std::wstring& line)
{
	// adds data to the new parse type
	// this computes the start and end positions of the current string
	auto addParse = [](BaseParse* parse, std::vector<const BaseParse*>& parseList, size_t pos, size_t len, size_t linePos, size_t movePosition, const std::wstring& file)
		{
			if (parse)
			{
				parse->setLinePosition(linePos);
				parse->setFile(file);
				parse->setPosition(pos - len + movePosition, pos + movePosition);
				if (!parseList.empty())
					parse->setWhitespaceBefore(parseList.back()->hasWhitespaceAfter());
				parseList.push_back(parse);
			}
		};

	std::wstring str;							// the current string for the status
	ParseStatus status = ParseStatus::Start;	// the current status
	std::vector<const BaseParse*> parseList;	// The created parse datas
	size_t stringStart = 0;						// the position the string starts at, this is only used for the error if theres no end quote found

	if (_isInComment)
		status = ParseStatus::Comment;

	// with '#' so we can correctly track nested #ifdef / #endif depth.
	bool inSkippedBlock = !_ifDefStack.empty() && !_ifDefStack.back().active;

	// "#pragma warning disable/enable ..." — handled here, before tokenising.
	// Inside a skipped #ifdef block the line is ignored.
	if (!_isInComment && _handlePragma(linePos, line, !inSkippedBlock))
		return true;
	if (inSkippedBlock)
	{
		// Check if this line is a preprocessor directive
		std::wstring trimmed = line;
		size_t firstNonSpace = trimmed.find_first_not_of(L" \t");
		bool isPreprocessor = (firstNonSpace != std::wstring::npos && trimmed[firstNonSpace] == L'#');
		if (!isPreprocessor)
			return true; // skip the line entirely
		// Fall through to process the preprocessor directive (for nesting)
	}

	// check for any defines — skip expansion for preprocessor lines (#ifdef, #define etc.)
	// so that the symbol name being tested/defined doesn't get incorrectly substituted.
	bool isPreprocessorLine = false;
	{
		size_t first = line.find_first_not_of(L" \t");
		isPreprocessorLine = (first != std::wstring::npos && line[first] == L'#');
	}

	// Handle multi-line #define continuation using trailing backslash.
	// When a #define line ends with \, accumulate it and wait for the next line.
	if (_inLineContinuation)
	{
		// Append this line to the accumulated continuation text
		std::wstring trimmed = line;
		// Check if this line also ends with backslash
		size_t last = trimmed.find_last_not_of(L" \t");
		if (last != std::wstring::npos && trimmed[last] == L'\\')
		{
			// Another continuation line — strip the backslash and accumulate
			_continuationText += trimmed.substr(0, last);
			return true;
		}
		else
		{
			// Final line — complete the accumulated define and process it
			_continuationText += trimmed;
			std::wstring fullLine = _continuationText;
			_continuationText.clear();
			_inLineContinuation = false;
			return parseLine(linePos, fullLine);
		}
	}

	if (isPreprocessorLine)
	{
		// Check if this #define line ends with backslash — start continuation
		std::wstring trimmed = line;
		size_t last = trimmed.find_last_not_of(L" \t");
		size_t first = trimmed.find_first_not_of(L" \t");
		// Only handle continuation for #define lines
		if (last != std::wstring::npos && trimmed[last] == L'\\')
		{
			std::wstring keyword;
			size_t keyStart = first + 1; // skip '#'
			size_t keyEnd = trimmed.find_first_of(L" \t", keyStart);
			if (keyEnd != std::wstring::npos)
				keyword = trimmed.substr(keyStart, keyEnd - keyStart);
			else
				keyword = trimmed.substr(keyStart);

			if (keyword == L"define")
			{
				_continuationText = trimmed.substr(0, last); // strip backslash
				_inLineContinuation = true;
				return true;
			}
		}
	}

	std::wstring sLine = isPreprocessorLine ? line : _parseDefine(line);

	// pre-reserve the max space needed so we dont to keep allocing more memory
	str.reserve(sLine.length());

	bool error = false;

	size_t movePosition = 0;
	// split the string into parse types, seperates out Symbols and Words
	for (size_t pos = 0; pos < sLine.length(); ++pos)
	{
		wchar_t c = sLine[pos];
		size_t len = str.length();

		// We are currently in a string, so we only care about the end of a string '"'.  Everything else just gets added the string
		// we also check for the escape character '\"' in the string to allow including quotes.  Any others will be added as is and upto the game to use them correctly
		if (status == ParseStatus::String)
		{
			if (c == '\\' && pos + 1 < sLine.length() && (sLine[pos + 1] == '"' || sLine[pos + 1] == '\\'))
			{
				// \" is a quote and \\ a backslash in the string (the decompiler writes them this way); any other
				// backslash is added as it is
				str += sLine[pos + 1];
				++pos;
			}
			else if (c == '"')
			{
				auto parse = checkStatus(status, ParseStatus::Start, str, c, sLine);
				addParse(parse, parseList, pos + 1, len + 2, linePos, movePosition, _currentFile.back());
				status = ParseStatus::Start;
			}
			else
				str += c;
		}
		// check if we are currently in a comment '/*'
		else if (status == ParseStatus::Comment)
		{
			if (str.empty())
			{
				if (c == '*')
					str += c;
			}
			else
			{
				str += c;
				if (str == L"*/")
				{
					status = ParseStatus::Start;
					_isInComment = false;
				}
				str.clear();
			}
		}
		//if we are not currently in a keyword, then check for an integer
		//NOTE: numbers are allowed in keywords so if we are currently reading a keyword, the number becomes part of that instead of an integer
		else if (status != ParseStatus::KeyWord && status != ParseStatus::WhitespaceKeyWord && c >= '0' && c <= '9')
		{
			auto parse = checkStatus(status, ParseStatus::Integer, str, c, sLine);
			addParse(parse, parseList, pos, len, linePos, movePosition, _currentFile.back());
			status = ParseStatus::Integer;
		}
		// start of the string (end of the string is caught above)
		else if (c == '"')
		{
			stringStart = pos;
			auto parse = checkStatus(status, ParseStatus::String, str, c, sLine);
			addParse(parse, parseList, pos, len, linePos, movePosition, _currentFile.back());
			status = ParseStatus::String;
			str.clear();
		}
		// check for a variable, the $ character must always be at the start of a keyword to indicate a variable
		// using it anywhere is invalid (except in a string or comment)
		else if (c == '$')
		{
			if (status == ParseStatus::KeyWord)
			{
				ParseFail* fail = new ParseFail(sLine, ParseErrors::InvalidKeywordDollar);
				fail->setLinePosition(linePos);
				fail->setFile(_currentFile.back());
				fail->setPosition(pos - str.length(), pos);
				fail->addData(str + c);
				_errors.push_back(fail);
				error = true;
				break;
			}
			auto parse = checkStatus(status, ParseStatus::KeyWord, str, c, sLine);
			addParse(parse, parseList, pos, len, linePos, movePosition, _currentFile.back());
			status = ParseStatus::KeyWord;
		}
		// check for keyword
		//NOTE: we allow '.' in a keyword instead of symbol, as its commonly used in variables and constants in X3 Scripts
		else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.')
		{
			if (status == ParseStatus::Integer)
			{
				ParseFail* fail = new ParseFail(sLine, ParseErrors::InvalidKeywordIntStart);
				fail->setLinePosition(linePos);
				fail->setFile(_currentFile.back());
				fail->setPosition(pos - str.length(), pos);
				fail->addData(str + c);
				_errors.push_back(fail);
				error = true;
				break;
			}
			auto parse = checkStatus(status, ParseStatus::KeyWord, str, c, sLine);
			addParse(parse, parseList, pos, len, linePos, movePosition, _currentFile.back());
			status = ParseStatus::KeyWord;
		}
		// check for any whitespace characters which we will ignore
		//Whitespace will seperate keywords and symbols, so a whitespace between 2 symbols will be seen as 2 seperate symbols
		else if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
		{
			auto parse = checkStatus(status, ParseStatus::Whitespace, str, c, sLine);
			addParse(parse, parseList, pos, len, linePos, movePosition, _currentFile.back());
			status = ParseStatus::Whitespace;
		}
		// Check of any single symbols.  These are special cases where we cant them to be seperated
		else if (c == ';' || c == ')' || c == '(' || c == '}' || c == '{' || c == ']' || c == '[' || c == ',')
		{
			auto parse = checkStatus(status, ParseStatus::End, str, c, sLine);
			addParse(parse, parseList, pos, len, linePos, movePosition, _currentFile.back());

			ParseSymbol* symbol = new ParseSymbol(sLine, str);
			symbol->setData(str); // data() must return the symbol, not the source line
			addParse(symbol, parseList, pos + 1, str.length(), linePos, movePosition, _currentFile.back());
			str.clear();

			status = ParseStatus::Start;
		}
		// everything else must be a symbol
		else
		{
			auto parse = checkStatus(status, ParseStatus::Symbol, str, c, sLine);
			addParse(parse, parseList, pos, len, linePos, movePosition, _currentFile.back());
			status = ParseStatus::Symbol;

			// check for the start of comments
			if (str.length() == 2)
			{
				if (str == L"++" || str == L"--" ||
					str == L"+=" || str == L"-=" ||
					str == L"*=" || str == L"/=")
				{
					// Leave str as-is — it will be emitted as one token
					// when the next status change occurs
				}
			}
			if (str == L"//")
			{
				// everything else in the line should be ignored as its part of the comment
				str.clear();
				break;
			}
			// switch the status to comment as the end of a comment can come in the same line
			else if (str == L"/*")
			{
				str.clear();
				status = ParseStatus::Comment;
			}
		}
	}

	// remember the comment state for the next line
	_isInComment = (status == ParseStatus::Comment);

	// if the status is still a string then we are missing a end quote
	//TODO: check for string line seperate '\' to allow string on multiple lines
	if (!error && status == ParseStatus::String)
	{
		ParseFail* fail = new ParseFail(sLine, ParseErrors::MissingQuote);
		fail->setPosition(stringStart, sLine.length());
		fail->setLinePosition(linePos);
		fail->setFile(_currentFile.back());
		_errors.push_back(fail);
		error = true;
	}

	// we still have some data we need to classify so we add that now
	if (!error && !str.empty())
	{
		size_t len = str.length();
		auto parse = checkStatus(status, ParseStatus::Start, str, ' ', sLine);
		addParse(parse, parseList, sLine.length(), len, linePos, movePosition, _currentFile.back());
	}

	// any errors, we can cancel the rest of the processing and display the error messages
	//Additional errors/warnings found beyond this point will not be displayed until the previous ones are fixed
	if (error)
	{
		for (auto itr = parseList.begin(); itr != parseList.end(); itr++)
			delete* itr;
		return false;
	}

	// first check if we have a label define (we handled these differently)
	if (parseList.size() == 2)
	{
		if (parseList.front()->type() == ParseType::Keyword && parseList.back()->type() == ParseType::Symbol)
		{
			const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parseList.back());
			if (sym->symbol() == SymbolType::DefineLabel)
			{
				error = !_addLabel(dynamic_cast<const ParseKeyword*>(parseList.front()));
				delete sym;
				if (error)
				{
					_addError(ParseErrors::DuplicateLabel, parseList.front());
					delete parseList.front();
				}
				parseList.clear();
			}
		}
	}

	if (error)
		return false;

	// if we have a preprocessor commands '#' then always add an end symbol after
	if (!parseList.empty())
	{
		if (parseList.front()->type() == ParseType::Symbol)
		{
			auto parse = dynamic_cast<const ParseSymbol*>(parseList.front());
			if (parse->symbol() == SymbolType::Preprocessor)
			{
				if (!_parsePreprocessor(parseList))
				{
					for (auto itr = parseList.begin(); itr != parseList.end(); itr++)
						delete* itr;
					parseList.clear();
					return false;
				}

				return true;
			}
		}
	}



	// prepare the processing list
	// We process everything upto an end line ';' or an end block '}'
	// This can include multiple lines
	for (auto itr = parseList.begin(); itr != parseList.end(); itr++)
	{
		const BaseParse* parse = *itr;
		if (!error && parse->type() == ParseType::Symbol)
		{
			const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(parse);
			// change the symbol type, the define label should have already been used
			if (sym->symbol() == SymbolType::DefineLabel)
				const_cast<ParseSymbol*>(sym)->switchSymbol();

			if (sym->symbol() == SymbolType::End || sym->symbol() == SymbolType::EndBlock)
			{
				// if the symbol is an end line ';' then we delete it, as we dont need it anymore
				if (sym->symbol() == SymbolType::End)
					delete sym;
				else
					_currentDataList.push_back(parse);

				bool success = _parseDataList(_currentDataList);
				if (success)
				{
					// Sub blocks that appear in the source before "function main"
					// has closed have their statements buffered rather than run
					// immediately — main's commands must always come first in
					// the compiled output. _parseDataList already fully validated
					// and transformed this statement, so it's safe to defer.
					// EXCEPTION: lone { and } symbols must run immediately even
					// in deferred bodies so _conditionStack stays correctly
					// synchronised — without this, nested if/while braces would
					// leave _conditionStack permanently empty, causing the sub's
					// own closing } to be misidentified.
					bool isLoneBlock = (_currentDataList.size() == 1 &&
						_currentDataList.front()->type() == ParseType::Symbol &&
						(dynamic_cast<const ParseSymbol*>(_currentDataList.front())->symbol() == SymbolType::StartBlock ||
						 dynamic_cast<const ParseSymbol*>(_currentDataList.front())->symbol() == SymbolType::EndBlock));

					bool statementDeferred = false;
					if (!_prePassMode && _inSubDef && !_mainCompleted && !_currentDataList.empty() && !isLoneBlock)
					{
						PendingSubAction action;
						action.statement = _currentDataList;
						action.userFunction = _currentUserFunction;
						_pendingSubActions.push_back(action);
						statementDeferred = true;
					}
					else
					{
						// if the processing was successful, we can now actually run it to convert it into actual script commands
						success = _runDataList(_currentDataList, true);

						if (success && !_deferredLists.empty())
						{
							for (auto& deferredList : _deferredLists)
							{
								std::vector<const BaseParse*> dl(deferredList);
								if (!_runDataList(dl, true))
								{
									success = false;
									break;
								}
								// Add to created data for cleanup
								for (auto* p : dl)
									_createdData.push_back(p);
							}
							_deferredLists.clear();
						}

						_currentScript->flushPostRun();
					}

					// reset the generated variables so we dont have too many created
					if (_generatedVariables >= 10)
						_generatedVariables = 0;

					// do any remaining warnings now we have a fully processed list
					//NOTE: some processing is done while running the command, so we cant check everything until after the commands have been added
					// A deferred statement has not been run yet (variable types are
					// recorded when it runs), so it is checked when it is replayed.
					if (!statementDeferred)
						_checkWarnings(_currentDataList);
				}

				// add the processed data so we can remove it later
				//NOTE: we cant remove it now as some of it is still needed when saving the actual script (IE some expressions)
				for (auto itr = _currentDataList.begin(); itr != _currentDataList.end(); itr++)
					_createdData.push_back(*itr);

				// clear the list ready for the next line
				_currentDataList.clear();

				if (!success)
					error = true;
				continue;
			}
		}

		// add each data to the list so it can be processed later
		_currentDataList.push_back(parse);
	}

	return !error;
}

bool CScriptParser::prePassLine(size_t linePos, const std::wstring& line)
{
	// Thin wrapper — just run parseLine in pre-pass mode.
	// The two-pass logic (reading the file twice) is handled in compileScriptFile.
	_prePassMode = true;
	bool result = parseLine(linePos, line);
	_prePassMode = false;
	return result;
}

void CScriptParser::resetForRealPass()
{
	// Called between pass 1 and pass 2.
	// _subVariables is preserved — that's the output of pass 1.
	// Everything else is reset so the real compile starts clean.
	_currentSubLabel.clear();
	_subEndedOnLine = false;
	_inLineContinuation = false;
	_continuationText.clear();
	_macroStack.clear();
	_macroParseStack.clear();
	_prePassDepth = 0;
	_prePassMode = false;
	_globalIncluded.clear();
	_isInComment = false;
	_generatedVariables = 0;
	_whileGeneratedVariables = 0;
	_variables.clear();
	_pVariables = &_variables;

	for (auto itr = _errors.begin(); itr != _errors.end(); itr++)
		delete* itr;
	_errors.clear();
	_warnings.clear();
	_warningRanges.clear();
	flushSwitchDiagnostics();
	for (auto itr = _currentDataList.begin(); itr != _currentDataList.end(); itr++)
		delete* itr;
	for (auto itr = _createdData.begin(); itr != _createdData.end(); itr++)
		delete* itr;
	_currentDataList.clear();
	_createdData.clear();
	_deferredLists.clear();
	for (void* p : _syntheticConstants)
		delete static_cast<ConstantData*>(p);
	_syntheticConstants.clear();
	_ifDefStack.clear();
	_conditionStack.clear();
	_pendingArrayCond = nullptr;
	_pendingArrayExpr = nullptr;
	_createdExpressions.clear();
	_inFunctionDef = false;
	_functionDefDepth = 0;
	_functionDefName.clear();
	_functionReturnTypes.clear();
	_anyLabelSeen = false;
	_inSubDef = false;
	_subDefDepth = 0;
	_mainCompleted = false;
	_pendingSubActions.clear();
	_deferredLabelNames.clear();
	// Note: _userFunctions is NOT cleared here — it was collected during
	// prepass and is needed for resolving calls during the real pass.
	_currentUserFunction.clear();
	_mangledToOriginal.clear();
}

bool CScriptParser::_checkExpressionValidity(const BaseParse* parse)
{
	// allow null parse
	if (!parse)
		return true;

	if (parse->type() == ParseType::Expression)
	{
		const ParseExpression* expr = dynamic_cast<const ParseExpression*>(parse);
		if (!_checkExpressionValidity(expr->list(), false))
			return false;
	}
	else if (parse->type() == ParseType::Brackets)
	{
		const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(parse);
		if (!_checkExpressionValidity(brackets->constList(), false))
			return false;
	}
	else if (parse->type() == ParseType::Array)
	{
		const ParseArray* arr = dynamic_cast<const ParseArray*>(parse);
		if (!_checkExpressionValidity(arr->assign()))
			return false;
		if (!_checkExpressionValidity(arr->assignment()))
			return false;
		if (!_checkExpressionValidity(arr->value()))
			return false;
		if (!_checkExpressionValidity(arr->value2()))
			return false;
		if (!_checkExpressionValidity(arr->variable()))
			return false;
	}
	else if (parse->type() == ParseType::Function)
	{
		const ParseFunction* func = dynamic_cast<const ParseFunction*>(parse);
		if (!_checkExpressionValidity(func->arguments()))
			return false;
		if (!_checkExpressionValidity(func->condition()))
			return false;
		if (!_checkExpressionValidity(func->returnVariable()))
			return false;
	}
	else if (parse->type() == ParseType::Arguments)
	{
		const ParseArguments* args = dynamic_cast<const ParseArguments*>(parse);
		if (!_checkExpressionValidity(args->constList(), false))
			return false;
	}

	return true;
}

bool CScriptParser::_checkExpressionValidity(const std::vector<const BaseParse*>& list, bool topLevel)
{
	const BaseParse* previous = NULL;
	for (auto itr = list.begin(); itr != list.end(); itr++)
	{
		const BaseParse* parse = *itr;
		if (!_checkExpressionValidity(parse))
			return false;

		if (previous && previous->type() == ParseType::Brackets && parse->type() == ParseType::Brackets)
		{
			_addError(ParseErrors::InvalidExpressionBrackets, parse);
			return false;
		}
		if (!previous && parse->type() == ParseType::Operator)
		{
			const ParseOperator* oper = dynamic_cast<const ParseOperator*>(parse);
			if (!oper->isOperSingle())
			{
				_addError(ParseErrors::InvalidExpressionUnaryOperator, parse);
				return false;
			}
		}
		if (parse->type() == ParseType::Expression)
		{
			const ParseExpression* expr = dynamic_cast<const ParseExpression*>(parse);
			if (expr->size() == 0)
			{
				_addError(ParseErrors::InvalidExpressionEmpty, expr);
				return false;
			}
		}

		previous = *itr;
	}

	return true;
}

bool CScriptParser::finalise()
{
	bool error = false;

	if (!_currentDataList.empty())
	{
		_addError(ParseErrors::MissingSemiColonEnd, _currentDataList.back());
		return false;
	}

	// Check for unclosed #ifdef / #ifndef blocks
	if (!_ifDefStack.empty())
	{
		ParseKeyword stub(L"end of file", L"#endif");
		_addError(ParseErrors::MissingIf, &stub);
		return false;
	}

	// final error checks, now we have the complete script
	auto& list = _currentScript->functions();
	for (auto itr = list.begin(); itr != list.end(); itr++)
	{
		// check for labels
		if (itr->id == _data->gotoCommand() || itr->id == _data->gosubCommand())
		{
			if (!itr->argumentCount())
			{

			}
			else if (itr->firstArg()->type() != ParseType::Label)
			{

			}
			else
			{
				const ParseLabel* label = dynamic_cast<const ParseLabel*>(itr->firstArg());
				if (!_currentScript->isLabelValid(label->label()))
				{
					_addError(ParseErrors::MissingLabel, label);
					error = true;
				}

			}
		}
	}

	if (error)
		return false;

	_checkUnusedVariables();

	return _currentScript->finalise();
}

// Warns about variables that are assigned somewhere but never read anywhere else.
// Runs over the final command list, so macros, inlined code and generated
// statements are already expanded. Compiler-generated temporaries and the
// variables used to implement user functions are ignored.
//
// Only the flat per-command argument lists are inspected (the same data
// CScript::save() writes): a variable in the return-variable slot is a write,
// a variable in any other slot is a read. ScriptFunction::function is NOT
// touched — those parse nodes can already be gone after macro / user function
// expansion.
void CScriptParser::_checkUnusedVariables()
{
	struct VarUse
	{
		const BaseParse* firstWrite = nullptr;
		bool read = false;
	};
	std::map<std::wstring, VarUse> uses;

	// Variables nested inside bracketed / grouped expression arguments, e.g.
	// "$a + ($b * 60)", are reads of those variables.
	std::function<void(const BaseParse*)> markReads = [&](const BaseParse* node)
	{
		if (!node)
			return;
		switch (node->type())
		{
		case ParseType::Variable:
			uses[static_cast<const ParseVariable*>(node)->name()].read = true;
			break;
		case ParseType::Brackets:
			for (const BaseParse* item : static_cast<const ParseBrackets*>(node)->constList())
				markReads(item);
			break;
		case ParseType::Expression:
			for (const BaseParse* item : static_cast<const ParseExpression*>(node)->list())
				markReads(item);
			break;
		default:
			break;
		}
	};

	for (const auto& f : _currentScript->functions())
	{
		const auto& args = f.arguments();
		for (size_t i = 0; i < args.size(); i++)
		{
			const BaseParse* arg = args[i];
			if (!arg)
				continue;
			if (arg->type() != ParseType::Variable)
			{
				markReads(arg);
				continue;
			}

			const ParseVariable* var = static_cast<const ParseVariable*>(arg);
			VarUse& use = uses[var->name()];
			if (f.retvarID >= 0 && i == static_cast<size_t>(f.retvarID))
			{
				if (!use.firstWrite)
					use.firstWrite = arg;
			}
			else
				use.read = true;
		}
	}

	std::vector<std::pair<std::wstring, const BaseParse*>> unused;
	for (const auto& kv : uses)
	{
		if (!kv.second.firstWrite || kv.second.read)
			continue;

		// skip compiler-generated names ($VarGen.N, $VarGenWhile.N, $fn.x.return, $param_fn.x)
		std::wstring name = kv.first;
		if (!name.empty() && name[0] == L'$')
			name = name.substr(1);
		if (name.compare(0, 6, L"VarGen") == 0 || name.compare(0, 3, L"fn.") == 0 || name.find(L"_fn.") != std::wstring::npos)
			continue;

		unused.push_back({ kv.first, kv.second.firstWrite });
	}

	std::sort(unused.begin(), unused.end(), [](const auto& a, const auto& b)
	{
		if (a.second->linePos() != b.second->linePos())
			return a.second->linePos() < b.second->linePos();
		return a.second->startingPos() < b.second->startingPos();
	});

	for (const auto& u : unused)
	{
		Warnings& warn = _addWarning(ParseWarnings::UnusedVariable, u.second);
		if (warn.data.empty())
			warn.data.push_back(_displayVarName(u.second->data()));
	}
}

bool CScriptParser::_runProperty(ParseProperty* prop, InlineState inlineState, bool doAssignment)
{
	bool error = false;

	if (!error && prop->setter())
	{
		auto funcData = _data->findObjectPropertySetter(prop->property());
		if (funcData)
		{
			ParseFunction* func = new ParseFunction(prop->line(), funcData->name);
			func->setLinePosition(prop->linePos());
			func->setFile(_currentFile.back());
			func->setPosition(prop->startingPos(), prop->endingPos());

			ParseArguments* args = new ParseArguments(prop->line());
			args->setLinePosition(prop->linePos());
			args->setFile(_currentFile.back());
			args->setPosition(prop->startingPos(), prop->endingPos());
			func->setArguments(args);
			func->setObject(prop->object());
			args->addParse(prop->setter());

			if (!_doGlobalFunction(funcData, func, inlineState))
				error = true;
			prop->setSetterFunction(func);
		}
		else
		{
			_addError(ParseErrors::UnknownProperty, prop);
			error = true;
		}
	}

	if (!error && prop->getter())
	{
		auto funcData = _data->findObjectPropertyGetter(prop->property());
		if (funcData)
		{
			ParseFunction* func = new ParseFunction(prop->line(), funcData->name);
			func->setLinePosition(prop->linePos());
			func->setFile(_currentFile.back());
			func->setPosition(prop->startingPos(), prop->endingPos());

			ParseArguments* args = new ParseArguments(prop->line());
			args->setLinePosition(prop->linePos());
			args->setFile(_currentFile.back());
			args->setPosition(prop->startingPos(), prop->endingPos());
			func->setArguments(args);
			func->setObject(prop->object());

			if (prop->getter()->type() == ParseType::Variable)
			{
				ParseVariable* retVar = dynamic_cast<ParseVariable*>(prop->getter());
				func->setReturnVariable(retVar);

				// Inject the return datatype from the function prototype directly
				// into the ParseVariable so argument validation sees it as initialised,
				// matching what happens when the assignment is split across separate lines
				if (!funcData->returnValue.empty())
				{
					retVar->clearDataTypes();
					for (auto dt : funcData->returnValue)
						retVar->addDataType(dt);
					_setVarTypes(retVar->name(), funcData->returnValue);
				}
				else
				{
					retVar->clearDataTypes();
					retVar->addDataType(DataTypes::Unknown);
					std::unordered_set<DataTypes> dt;
					dt.insert(DataTypes::Unknown);
					_setVarTypes(retVar->name(), dt);
				}

				if (!_doGlobalFunction(funcData, func, inlineState))
					error = true;
				prop->setGetterFunction(func);
			}
		}
		else
		{
			_addError(ParseErrors::UnknownProperty, prop);
			error = true;
		}
	}

	// no getter or setter, must be part of an expression,  so generate a variable
	if (!prop->setter() && !prop->getter())
	{
		auto funcData = _data->findObjectPropertyGetter(prop->property());
		if (funcData)
		{
			ParseFunction* func = new ParseFunction(prop->line(), funcData->name);
			func->setLinePosition(prop->linePos());
			func->setFile(_currentFile.back());
			func->setPosition(prop->startingPos(), prop->endingPos());

			ParseArguments* args = new ParseArguments(prop->line());
			args->setLinePosition(prop->linePos());
			args->setFile(_currentFile.back());
			args->setPosition(prop->startingPos(), prop->endingPos());
			func->setArguments(args);
			func->setObject(prop->object());

			if (!_doGlobalFunction(funcData, func, inlineState))
				error = true;
			prop->setGetterFunction(func);
		}
		else
		{
			_addError(ParseErrors::UnknownProperty, prop);
			error = true;
		}
	}

	return !error;
}
bool CScriptParser::_runArrayFunction(ParseArray* arr, InlineState inlineState, bool doAssignment)
{
	ParseFunction* func = new ParseFunction(arr->line(), L"ARRAY");
	func->setLinePosition(arr->linePos());
	func->setFile(_currentFile.back());
	func->setPosition(arr->startingPos(), arr->endingPos());

	ParseArguments* args = new ParseArguments(arr->line());
	args->setLinePosition(arr->linePos());
	args->setFile(_currentFile.back());
	args->setPosition(arr->startingPos(), arr->endingPos());
	func->setArguments(args);

	args->addParse(arr->variable());
	args->addParse(arr->value());

	bool isDouble = false;
	if (arr->value2())
	{
		args->addParse(arr->value2());
		isDouble = true;
	}

	SpecialFunction specialFunc = (isDouble) ? SpecialFunction::GetArrayDouble : SpecialFunction::GetArray;
	if (arr->assign() && !doAssignment)
	{
		specialFunc = (isDouble) ? SpecialFunction::SetArrayDouble : SpecialFunction::SetArray;
		args->addParse(arr->assign());
	}
	else if (arr->assignment())
	{
		if (arr->assignment()->type() == ParseType::Condition)
			func->setCondition(dynamic_cast<ParseCondition*>(arr->assignment()));
		else if (arr->assignment()->type() == ParseType::Variable)
			func->setReturnVariable(dynamic_cast<ParseVariable*>(arr->assignment()));
		else if (arr->assignment()->type() == ParseType::Array)
		{
			ParseArray* toArray = dynamic_cast<ParseArray*>(arr->assignment());
			if (!isDouble && !toArray->value2())
			{
				specialFunc = SpecialFunction::SetArrayFromArray;
				args->insertParse(toArray->value());
				args->insertParse(toArray->variable());
			}
		}
	}
	else if (arr->variable()->type() == ParseType::Function)
	{
		auto varFunc = dynamic_cast<ParseFunction*>(arr->variable());
		if (varFunc->returnVariable())
			func->setReturnVariable(varFunc->returnVariable());
		else
			inlineState = InlineState::Inline;
	}

	auto funcData = _data->getSpecialGlobalFunction(specialFunc);
	bool ret = _doGlobalFunction(funcData, func, inlineState);

	if (arr->preRun()) {
		if (!_runParse(arr->preRun(), nullptr, nullptr, true, InlineState::Normal)) return false;
	}

	if (ret)
	{
		if (!arr->assignment() && func->returnVariable())
			arr->setAssignment(const_cast<ParseVariable*>(func->returnVariable()));

		// check data type of value
		if (arr->variable() && arr->value())
		{
			std::unordered_set<DataTypes> dataTypes = _getActualDataTypes(arr->variable());
			if (!dataTypes.empty())
			{
				if (dataTypes.find(DataTypes::Array) != dataTypes.end() && dataTypes.find(DataTypes::Table) == dataTypes.end())
				{
					const auto& actualDt = _getActualDataTypes(arr->value());
					if (!_isValidDataType(DataTypes::Number, actualDt))
					{
						Warnings& warn = _addWarning(ParseWarnings::InvalidArrayValue, arr->value());
						warn.data.push_back(arr->value()->data());
						warn.data.push_back(_getDataTypesString(actualDt));
					}
				}
			}
		}
	}

	arr->setFunction(func);

	if (ret && arr->assign() && arr->assignment() && !doAssignment)
		ret = _runArrayFunction(arr, inlineState, true);
	if (ret && arr->assignment() && arr->assignment()->type() == ParseType::Array)
	{
		const ParseArray* toArray = dynamic_cast<const ParseArray*>(arr->assignment());
		if (toArray->assignment())
			ret = _runArrayFunction(const_cast<ParseArray*>(toArray), inlineState, false);
	}

	return ret;
}
bool CScriptParser::_runFunction(ParseFunction* function, InlineState inlineState)
{
	// Remember variables the script type-checks itself with isDataType($var, ...)
	if (!function->object() && function->arguments() && function->arguments()->count() > 0)
	{
		std::wstring fname = function->function();
		for (auto& ch : fname) ch = static_cast<wchar_t>(towlower(ch));
		if (fname == L"isdatatype")
		{
			const BaseParse* first = function->arguments()->get(0);
			if (first && first->type() == ParseType::Variable)
				_typeTestedVars.insert(dynamic_cast<const ParseVariable*>(first)->name());
		}
	}

	if (function->object())
	{
		std::unordered_set<DataTypes> dt = _getActualDataTypes(function->object());
		if (!dt.empty())
		{
			if (dt.size() == 1)
			{
				if (*dt.begin() != DataTypes::Unknown)
				{
					const Function* func = _data->findObjectTypeFunction(*dt.begin(), function->function());
					if (func)
						return _doGlobalFunction(func, function, inlineState);
				}
			}
			else
			{
				const Function* func = NULL;
				int funcCount = 0;
				for (auto itr = dt.begin(); itr != dt.end(); itr++)
				{
					func = _data->findObjectTypeFunction(*itr, function->function());
					if (func)
						++funcCount;
				}

				if (func && funcCount == 1)
					return _doGlobalFunction(func, function, inlineState);

				else if (funcCount > 1)
				{
					ParseFail* fail = new ParseFail(function, ParseErrors::AmbiguousObjectFunction);
					fail->addData(function->function());
					fail->addData(_getDataTypesString(dt));
					_errors.push_back(fail);
					return false;
				}
			}
		}

		int argCount = function->arguments() ? static_cast<int>(function->arguments()->count()) : 0;
		const Function* func = _data->findBestObjectFunction(function->function(), argCount, function->arguments());
		if (func)
			return _doGlobalFunction(func, function, inlineState);

		ParseFail* fail = new ParseFail(function, ParseErrors::UnknownObjectFunction);
		fail->addData(function->function());
		_errors.push_back(fail);
		return false;
	}
	else
	{
		// User-defined local-scoped function call — desugars to argument
		// assignments + gosub + (optional) return-value retrieval. Checked
		// before internal/global function resolution since these names only
		// exist as compiler sugar, not real script commands.
		auto userFuncItr = _userFunctions.find(function->function());
		if (userFuncItr != _userFunctions.end())
		{
			if (!_inFunctionDef && !_inSubDef)
			{
				_addError(ParseErrors::CodeOutsideFunction, function);
				return false;
			}

			// Recursion warning — calling the function we're currently inside
			if (!_prePassMode && _currentUserFunction == function->function())
			{
				Warnings& warn = _addWarning(ParseWarnings::RecursiveFunctionCall, function);
				warn.data.push_back(function->function());
			}

			// A call used as an argument or return value, e.g. "return f();" or
			// "wait(f());", has no target variable yet — generate one to receive
			// the function's return value, as is done for built-in functions.
			if (!_prePassMode && !function->returnVariable() && !function->condition() && _isInline(inlineState))
			{
				ParseVariable* var = new ParseVariable(function->line(), _makeTempVarName(), nullptr);
				var->setLinePosition(function->linePos());
				var->setFile(_currentFile.back());
				var->setPosition(function->startingPos(), function->endingPos());
				function->setReturnVariable(var); // owned by the function
			}

			return _expandUserFunctionCall(function, userFuncItr->second);
		}

		// "return($x)" inside a local-scoped user function sets that
		// function's own mangled return variable and exits via endsub —
		// it must NOT fall through to the normal script-wide return handling.
		if (!_currentUserFunction.empty() && function->function() == L"return")
			return _expandUserFunctionReturn(function);

		//first check for any internal functions
		InternalFunctions ifunc = _data->findInternalFunction(function->function());
		if (ifunc != InternalFunctions::Unknown)
			return _doInternalFunction(ifunc, function->arguments());

		// now check any global functions — use findBestGlobalFunction to resolve overloads
		int argCount = function->arguments() ? static_cast<int>(function->arguments()->count()) : 0;
		const Function* func = _data->findBestGlobalFunction(function->function(), argCount, function->arguments());
		if (func)
			return _doGlobalFunction(func, function, inlineState);

		ParseFail* fail = nullptr;
		if (_prePassMode)
		{
			// During prepass, a name we don't yet recognise might still turn
			// out to be a forward-declared user function (its "function
			// name(...)" definition appears later in the file). Since prepass
			// reads the whole file before the real pass begins, _userFunctions
			// will be fully populated by the time the real pass reaches this
			// same call — so silently skip rather than error here.
			return true;
		}

		fail = new ParseFail(function, ParseErrors::UnknownFunction);
		fail->addData(function->function());
		_errors.push_back(fail);
		return false;
	}
}
bool CScriptParser::_doInternalFunction(InternalFunctions func, const ParseArguments* arguments)
{
	switch (func)
	{
	case InternalFunctions::SetArguments:
	{
		// setArgument() is no longer supported — arguments are declared in
		// the function definition header: function DATATYPE_X main(DATATYPE_Y $arg)
		ParseFail* fail = new ParseFail(arguments, ParseErrors::InvalidPreprocessor);
		fail->addData(L"setArgument is not supported — declare arguments in the function definition header");
		_errors.push_back(fail);
		return false;
	}
	case InternalFunctions::SetDescription:
		return _setDescription(arguments);
	case InternalFunctions::SetVersion:
		return _setVersion(arguments);
	case InternalFunctions::SetCommand:
		return _setCommand(arguments);
	}

	ParseFail* fail = new ParseFail(arguments, ParseErrors::InternalFunctionError);
	_errors.push_back(fail);
	return false;
}

void CScriptParser::_setVarTypes(const std::wstring& name, const std::unordered_set<DataTypes>& nt)
{
	auto prev = _pVariables->find(name);
	if ((!_conditionStack.empty() || (_prePassMode && _pVariables != &_variables)) && prev != _pVariables->end() &&
		!prev->second.empty() && !nt.empty() && nt.find(DataTypes::Unknown) == nt.end())
	{
		std::unordered_set<DataTypes> merged = prev->second;
		merged.insert(nt.begin(), nt.end());
		(*_pVariables)[name] = merged;
	}
	else
		(*_pVariables)[name] = nt;
}

void CScriptParser::_popCondition()
{
	if (_conditionStack.empty()) return;
	ConditionEntry& e = _conditionStack.back();
	if (!e.narrowName.empty())
	{
		auto it = _pVariables->find(e.narrowName);
		if (it != _pVariables->end())
		{
			// assignments inside the block add their types; keep those next to what the variable was before
			if (it->second == e.narrowSet)
			{
				if (e.narrowHad) it->second = e.narrowSaved; else _pVariables->erase(it);
			}
			else
			{
				it->second.insert(e.narrowSaved.begin(), e.narrowSaved.end());
			}
		}
	}
	_conditionStack.pop_back();
}

bool CScriptParser::_doGlobalFunction(const Function* func, ParseFunction* functionData, InlineState inlineState)
{
	// $obj is itself a function call, e.g. mainUniverse()->findAllSectors(): run it first and use its return variable as the object
	if (functionData->object() && functionData->object()->type() == ParseType::Function)
	{
		ParseFunction* objFunc = const_cast<ParseFunction*>(dynamic_cast<const ParseFunction*>(functionData->object()));
		if (!_runFunction(objFunc, InlineState::Inline))
			return false;
		if (objFunc->returnVariable())
		{
			ParseVariable* objVar = new ParseVariable(objFunc->line(), objFunc->returnVariable()->name(), &func->refObjType);
			objVar->setFromParse(objFunc);
			auto rt = _getActualDataTypes(objFunc->returnVariable());
			if (!rt.empty())
				_setVarTypes(objVar->name(), rt);
			_createdData.push_back(objFunc);
			functionData->setObject(objVar);
		}
	}
	const BaseParse* origCondition = functionData->condition();   // the if / else if this function is the condition of (null if none)
	// first check if continue or break are inside a while loop
	if (func->id == _data->breakCommand() || func->id == _data->continueCommand())
	{
		if (!_prePassMode)
		{
			// Use the condition stack directly — more reliable than CScript::isInWhile()
			// which scans _functions and can miscount when if blocks precede the while.
			bool inWhile = false;
			for (const auto& entry : _conditionStack)
				if (entry.type == ConditionType::While) { inWhile = true; break; }

			if (!inWhile)
			{
				_addError(ParseErrors::MissingWhile, functionData);
				return false;
			}
		}

		// Before continue, re-emit the nearest while's temp var assignments
		// so the while condition re-evaluates with fresh values.
		if (func->id == _data->continueCommand())
			_emitWhileReEval();
	}

	// When we encounter a gosub during the real pass, merge that sub's
	// pre-collected variable types into _variables so that the code
	// following the gosub can use them without false "unknown type" warnings.
	if (!_prePassMode && func->id == _data->gosubCommand())
	{
		if (functionData->arguments() && functionData->arguments()->count() > 0)
		{
			const BaseParse* arg = functionData->arguments()->get(0);
			if (arg->type() == ParseType::Label)
			{
				const ParseLabel* label = dynamic_cast<const ParseLabel*>(arg);
				// remember what the variables hold at this call, the sub body is checked against it
				{
					auto& entry = _subEntryTypes[label->label()];
					for (const auto& v : *_pVariables)
						if (!v.second.empty())
							entry[v.first].insert(v.second.begin(), v.second.end());
				}
				// the called sub and every sub it (indirectly) gosubs: a variable assigned in a nested sub is
				// set by the time the gosub returns
				std::vector<std::wstring> toMerge;
				toMerge.push_back(label->label());
				for (size_t mi = 0; mi < toMerge.size(); mi++)
				{
					auto callItr = _subCalls.find(toMerge[mi]);
					if (callItr == _subCalls.end())
						continue;
					for (const auto& callee : callItr->second)
						if (std::find(toMerge.begin(), toMerge.end(), callee) == toMerge.end())
							toMerge.push_back(callee);
				}
				for (const auto& mergeLabel : toMerge)
				{
				auto subItr = _subVariables.find(mergeLabel);
				if (subItr != _subVariables.end())
				{
					// Sub variables always take precedence over the current global map —
					// they represent the actual runtime state after the sub executes.
					for (const auto& subVar : subItr->second)
					{
						if (!subVar.second.empty())
						{
							// a variable that may hold anything (an untyped VALUE argument, say) stays that way: the sub may only
							// assign it on some paths, so its type must not become the type of that one assignment
							auto cur = _pVariables->find(subVar.first);
							if (cur != _pVariables->end() && cur->second.count(DataTypes::Unknown))
								cur->second.insert(subVar.second.begin(), subVar.second.end());
							else
								(*_pVariables)[subVar.first] = subVar.second;
						}
						// A sub that assigns a value of unknown type (e.g. from data::get) still
						// initialises the variable, so it must not be reported as uninitialised.
						else if (_pVariables->find(subVar.first) == _pVariables->end())
							(*_pVariables)[subVar.first] = { DataTypes::Unknown };
					}
				}
				}
			}
		}
	}

	// remember which subs a sub calls (pre-pass), see the merge above
	if (_prePassMode && !_currentSubLabel.empty() && func->id == _data->gosubCommand() &&
		functionData->arguments() && functionData->arguments()->count() > 0 &&
		functionData->arguments()->get(0)->type() == ParseType::Label)
	{
		auto& calls = _subCalls[_currentSubLabel];
		const std::wstring target = dynamic_cast<const ParseLabel*>(functionData->arguments()->get(0))->label();
		if (std::find(calls.begin(), calls.end(), target) == calls.end())
			calls.push_back(target);
	}

	// During pre-pass, endsub/return at the top level (depth 0) ends the sub.
	// If we're inside a condition block (depth > 0) it's a conditional return —
	// the sub continues, so don't terminate the pre-scan yet.
	if (_prePassMode && _prePassDepth == 0 &&
		(func->id == _data->returnCommand() || func->id == _data->endCommand() || func->name == L"endsub"))
	{
		_subEndedOnLine = true;
		_currentSubLabel.clear();
		_pVariables = &_variables; // redirect writes back to global map
	}

	ParseExpression* runExpr = NULL;

	// if we have a retvar and the function does
	if (func->returnValueType == RetVarType::None && functionData->returnVariable())
	{
		_addError(ParseErrors::FunctionWithoutRetVar, functionData);
		return false;
	}
	//check if the function requires a retvar, but we dont have one
	else if ((func->returnValueType == RetVarType::Return || func->returnValueType == RetVarType::If) && !functionData->returnVariable() && func->returnArgument <= 0 && !functionData->condition())
	{
		// generate a return value
		if (_isInline(inlineState))
		{
			ParseVariable* var = new ParseVariable(functionData->line(), _makeTempVarName(), &func->returnValue);
			_setVarTypes(var->name(), func->returnValue);
			functionData->setReturnVariable(var);
		}
		else
		{
			_addError(ParseErrors::FunctionRequiresRetVar, functionData);
			return false;
		}
	}
	// NoIf functions return a value but cannot be used in a condition. When one is used as an
	// argument or as the value of an array/table element assignment it still needs a temp variable
	// to receive the result, e.g. $arr["key"] = input::addContext(...)
	else if (func->returnValueType == RetVarType::NoIf && !functionData->returnVariable() && func->returnArgument <= 0 && !functionData->condition() && !func->returnValue.empty() && _isInline(inlineState))
	{
		ParseVariable* var = new ParseVariable(functionData->line(), _makeTempVarName(), &func->returnValue);
		_setVarTypes(var->name(), func->returnValue);
		functionData->setReturnVariable(var);
	}
	// invalid start condition
	else if (func->returnValueType != RetVarType::NoIfStart && functionData->condition() && dynamic_cast<const ParseCondition*>(functionData->condition())->condition() == Conditions::Start)
	{
		_addError(ParseErrors::InvalidStartCondition, functionData);
		return false;
	}
	// return type not compatable with condition
	else if (func->returnValueType == RetVarType::Return && functionData->condition())
	{
		const ParseCondition* cond = dynamic_cast<const ParseCondition*>(functionData->condition());
		bool isWhileCondition = (cond->condition() == Conditions::While || cond->condition() == Conditions::WhileNot);

		if (!isWhileCondition)
		{
			// For functions like inc/dec where returnArgument > 0, the argument at
			// that index doubles as the return value — use it directly instead of
			// generating a temp variable.
			ParseVariable* var = nullptr;
			if (func->returnArgument > 0 && functionData->arguments() &&
				(int)functionData->arguments()->count() > func->returnArgument - 1)
			{
				const BaseParse* arg = functionData->arguments()->get(func->returnArgument - 1);
				if (arg && arg->type() == ParseType::Variable)
				{
					const ParseVariable* argVar = dynamic_cast<const ParseVariable*>(arg);
					// Create a fresh ParseVariable with the same name — owned by
					// functionData via setReturnVariable, not added to _createdData.
					// Do NOT pre-register in _pVariables here — the normal argument
					// processing path will handle it, preserving uninitialised warnings.
					var = new ParseVariable(functionData->line(), argVar->name(), &func->returnValue);
					var->setFromParse(functionData);
				}
				else if (arg && arg->type() == ParseType::Expression)
				{
					// Expression argument like inc($i + 10) — find the first variable
					// in the expression and use it as the assignment target.
					// The argument processing loop will set the assignment on the expression;
					// we just need to find the variable name for the retvar here.
					const ParseExpression* argExpr = dynamic_cast<const ParseExpression*>(arg);
					for (auto item : argExpr->list())
					{
						if (item->type() == ParseType::Variable)
						{
							const ParseVariable* argVar = dynamic_cast<const ParseVariable*>(item);
							var = new ParseVariable(functionData->line(), argVar->name(), &func->returnValue);
							var->setFromParse(functionData);
							functionData->setReturnVariable(var);
							break;
						}
					}
				}
			}
			if (!var)
			{
				var = new ParseVariable(functionData->line(), _makeTempVarName(), &func->returnValue);
				_setVarTypes(var->name(), func->returnValue);
			}
			functionData->setReturnVariable(var);

			ParseExpression* expr = new ParseExpression(functionData->line());
			expr->setFromParse(functionData);
			expr->setCondition(functionData->condition());

			ParseVariable* newVar = new ParseVariable(functionData->line(), var->name(), &func->returnValue);
			newVar->setFromParse(functionData);
			expr->addParse(newVar);

			_createdData.push_back(expr);
			functionData->setCondition(NULL);
			runExpr = expr;
			// Store the mapping so the StartBlock handler can find this expression
			// when '{' follows the function in the parse list.
			_createdExpressions[functionData] = expr;
		}
	}

	// Function requires an object ($obj->func) but was called without one — error
	if (!functionData->object() && !func->refObjType.empty())
	{
		if (func->allowNullObject)
		{
			// Auto-fill a NULL ref object — call(...) is valid and translates
			// to NULL->call(...) in the compiled output.
			// Note: ParseFunction owns and deletes its _object, so we must NOT
			// push nullObj to _createdData — that would cause a double-free.
			ParseNull* nullObj = new ParseNull(functionData->line());
			nullObj->setFromParse(functionData);
			functionData->setObject(nullObj);
		}
		else
		{
			_addError(ParseErrors::UnknownFunction, functionData);
			return false;
		}
	}

	if (functionData->object())
	{
		// has a refobj, but the function doesn't require one
		if (func->refObjType.empty())
		{
			const_cast<ParseArguments*>(functionData->arguments())->insertParse(const_cast<BaseParse*>(functionData->object()));
			functionData->setObject(NULL);
		}
		//validate the refobj type
		else
		{
			// get the actual data type from the function (depending on what parse type it is)
			std::unordered_set<DataTypes> dt = _getActualDataTypes(functionData->object());
			// a variable that is an object or null (set to null in an if): check the object types it can be
			if (dt.size() > 1 && dt.find(DataTypes::Null) != dt.end())
				dt.erase(DataTypes::Null);
			if (dt.empty())
			{
				Warnings& warn = _addWarning(ParseWarnings::NullVariable, functionData->object());
				warn.data.push_back(_displayVarName(functionData->object()->data()));
			}
			if (!dt.empty() && dt.find(DataTypes::Unknown) == dt.end() && !func->refObjType.empty())
			{
				// match the different object types, ie "Object" should match with all object types
				if (!_isValidDataType(func->refObjType, dt))
				{
					Warnings& warn = _addWarning(ParseWarnings::InvalidObjectDataType, functionData->object());
					warn.data.push_back(functionData->object()->data());
					warn.data.push_back(_getDataTypesString(func->refObjType));
					warn.data.push_back(_getDataTypesString(dt));
				}
			}
		}
	}
	// validate function
	size_t argCount = func->arguments.size();
	if ((functionData->arguments()->count()) != argCount)
	{
		if (func->allowNull && functionData->arguments()->count() < argCount)
		{
			for (size_t i = functionData->arguments()->count(); i < argCount; i++)
				const_cast<ParseArguments*>(functionData->arguments())->addParse(new ParseNull(L""));
		}
		else if (func->undefinedCount && functionData->arguments()->count() > argCount)
		{
		}
		else
		{
			ParseFail* fail = new ParseFail(functionData, ParseErrors::InvalidArgumentCount);
			fail->addData(std::to_wstring(functionData->arguments()->count()));
			fail->addData(std::to_wstring(argCount));
			_errors.push_back(fail);
			return false;
		}
	}

	// validation argument datatypes
	std::map<int, const ParseInteger*> foldedNegatives; // index → folded negative integer
	const CScriptData::ScriptDef* scriptDef = nullptr; // set when a scriptCheck arg is found
	for (int i = 0; i < func->arguments.size(); ++i)
	{
		const FunctionArgument& a = func->arguments[i];
		const BaseParse* arg = functionData->arguments()->get(i);
		const ParDefData* d = _data->getParDefData(a.pardef);
		// several pardefs (pardef="VARSTRING|ARRAY"): accept the datatypes and the kinds of all of them
		ParDefData mergedPardef;
		if (d && !a.altPardefs.empty())
		{
			mergedPardef = *d;
			bool untyped = d->datatypes.empty();
			for (ParDef alt : a.altPardefs)
			{
				const ParDefData* ad = _data->getParDefData(alt);
				if (!ad) continue;
				if (ad->datatypes.empty()) untyped = true;
				mergedPardef.datatypes.insert(ad->datatypes.begin(), ad->datatypes.end());
				mergedPardef.flags = static_cast<ParDefFlags>(static_cast<int>(mergedPardef.flags) | static_cast<int>(ad->flags));
			}
			if (untyped) mergedPardef.datatypes.clear();
			d = &mergedPardef;
		}

		// a ware that is not in the data file, used by its id (_WARE_<id>)
		if (arg && arg->type() == ParseType::Constant)
		{
			const std::wstring wareName = arg->data();
			if (wareName.size() > 6 && wareName.compare(0, 6, L"_WARE_") == 0 && !_data->findConstant(wareName))
			{
				Warnings& warn = _addWarning(ParseWarnings::UnknownWare, arg);
				warn.data.push_back(wareName);
			}
		}

		// Script name argument — look up the script definition so we can
		// type-check the subsequent arguments and set the return type.
		if (a.scriptCheck)
		{
			if (arg->type() == ParseType::String)
			{
				// Strip leading/trailing quotes from the raw string data
				std::wstring scriptName = arg->data();
				if (scriptName.size() >= 2 && scriptName.front() == L'"' && scriptName.back() == L'"')
					scriptName = scriptName.substr(1, scriptName.size() - 2);

				scriptDef = _findScriptDef(scriptName);
				if (!scriptDef)
				{
					// Unknown script — warn but don't error (real pass only)
					if (!_prePassMode)
					{
						Warnings& warn = _addWarning(ParseWarnings::UnknownScript, arg);
						std::wstring scriptName = arg->data();
						if (scriptName.size() >= 2 && scriptName.front() == L'"' && scriptName.back() == L'"')
							scriptName = scriptName.substr(1, scriptName.size() - 2);
						warn.data.push_back(scriptName);
					}
				}
				else if (!scriptDef->returnTypes.empty() &&
					scriptDef->returnTypes.find(DataTypes::Unknown) == scriptDef->returnTypes.end())
				{
					// Override the return variable's type from the script definition.
					// Update _pVariables AND _variables directly — _getActualDataTypes
					// reads _variables directly, so both must be set for downstream
					// type-checking to see the correct type.
					if (functionData->returnVariable())
					{
						const_cast<ParseVariable*>(functionData->returnVariable())
							->setDataTypes(scriptDef->returnTypes);
						_setVarTypes(functionData->returnVariable()->name(), scriptDef->returnTypes);
						_variables[functionData->returnVariable()->name()] = scriptDef->returnTypes;
					}
				}
			}
			continue; // the script name arg itself doesn't need further type-checking
		}

		// If we have a script definition, validate this positional argument
		// against the script's declared parameter types.
		// The script name arg itself is skipped (continue above), so subsequent
		// args map sequentially to scriptDef->args starting at index 0.
		if (scriptDef && !_prePassMode)
		{
			// Find the index of the scriptCheck arg to compute offset
			int scriptCheckArgIdx = -1;
			for (int j = 0; j < (int)func->arguments.size(); ++j)
				if (func->arguments[j].scriptCheck) { scriptCheckArgIdx = j; break; }

			int sIdx = i - scriptCheckArgIdx - 1; // 0-based index into script's args
			if (sIdx >= 0 && sIdx < static_cast<int>(scriptDef->args.size()))
			{
				const CScriptData::ScriptArgDef& sArg = scriptDef->args[sIdx];
				ParDefData scriptArgTypes;
				scriptArgTypes.datatypes = !sArg.overrideTypes.empty() ? sArg.overrideTypes : _scriptArgTypes(sArg.pardef, sArg.altPardefs);
				const ParDefData* sPd = &scriptArgTypes;
				if (!sPd->datatypes.empty() &&
					sPd->datatypes.find(DataTypes::Unknown) == sPd->datatypes.end())
				{
					if (arg->type() == ParseType::Variable)
					{
						std::unordered_set<DataTypes> dt = _getActualDataTypes(arg);
						if (!dt.empty() && dt.find(DataTypes::Unknown) == dt.end() &&
							!_isValidDataType(dt, sPd->datatypes))
						{
							Warnings& warn = _addWarning(ParseWarnings::InvalidDataType, arg);
							warn.data.push_back(_displayVarName(arg->data()));
							warn.data.push_back(std::to_wstring(i));
							warn.data.push_back(_getDataTypesString(dt));
							warn.data.push_back(_getDataTypesString(sPd->datatypes));
						}
					}
				}
			}
		}

		//if the type is unknown, we will allow it
		if (arg->type() == ParseType::Function)
		{
			// check the return value of the function
			const ParseFunction* function = dynamic_cast<const ParseFunction*>(arg);
			if (!_runFunction(const_cast<ParseFunction*>(function), InlineState::Inline))
				return false;

			if (function->returnVariable() && static_cast<int>(d->flags & ParDefFlags::Variable))
			{
				std::unordered_set<DataTypes> dt = _getActualDataTypes(function->returnVariable());
				if (!_isValidDataType(dt, d->datatypes))
				{
					Warnings& warn = _addWarning(ParseWarnings::InvalidDataType, arg);
					warn.data.push_back(arg->data());
					warn.data.push_back(std::to_wstring(i));
					warn.data.push_back(_getDataTypesString(dt));
					warn.data.push_back(_getDataTypesString(d->datatypes));
				}
			}
		}
		else if (arg->type() == ParseType::Array)
		{
			const ParseArray* arr = dynamic_cast<const ParseArray*>(arg);
			if (!_runArrayFunction(const_cast<ParseArray*>(arr), InlineState::Inline, false))
				return false;
		}
		else if (arg->type() == ParseType::Property)
		{
			const ParseProperty* arr = dynamic_cast<const ParseProperty*>(arg);
			if (!_runProperty(const_cast<ParseProperty*>(arr), InlineState::Inline, false))
				return false;
		}
		else if (arg->type() == ParseType::Expression)
		{
			const ParseExpression* expr = dynamic_cast<const ParseExpression*>(arg);

			// If the expression is a simple unary negation of an integer literal
			// (e.g. -1 → [Operator(-), Integer(1)]), fold it into a single negative
			// ParseInteger and use it directly — no temp var needed.
			if (!expr->assignment() && expr->list().size() == 2)
			{
				const BaseParse* first = expr->list()[0];
				const BaseParse* second = expr->list()[1];
				if (first->type() == ParseType::Operator && second->type() == ParseType::Integer)
				{
					const ParseOperator* op = dynamic_cast<const ParseOperator*>(first);
					if (op->operType() == Operators::Subtract)
					{
						int negVal = -dynamic_cast<const ParseInteger*>(second)->value();
						ParseInteger* negInt = new ParseInteger(expr->line(), negVal);
						negInt->setFromParse(expr);
						_createdData.push_back(negInt);
						foldedNegatives[i] = negInt;
						continue;
					}
				}
			}

			// add the generated variable assignment
			if (!expr->assignment())
			{
				ParseVariable* var = nullptr;

				// For functions where this argument doubles as the return value
				// (returnArgument > 0), use the first variable in the expression
				// as the assignment target instead of generating a temp var.
				// e.g. inc($i + 10) → $i = $i + 10, not $VarGen.1 = $i + 10
				if (func->returnArgument > 0 && (i == func->returnArgument - 1))
				{
					for (auto item : expr->list())
					{
						if (item->type() == ParseType::Variable)
						{
							const ParseVariable* exprVar = dynamic_cast<const ParseVariable*>(item);
							var = new ParseVariable(functionData->line(), exprVar->name(), &func->returnValue);
							var->setFromParse(functionData);
							// Do NOT register in _pVariables here — register after the
							// expression runs so the uninitialised variable warning fires.
							break;
						}
					}
				}

				if (!var)
				{
					var = new ParseVariable(functionData->line(), _makeTempVarName(), &func->returnValue);
					_setVarTypes(var->name(), func->returnValue);
				}
				const_cast<ParseExpression*>(expr)->setAssignment(var);
			}

			// an array read has no known type (its own type would be the type of the index)
			bool isArrayRead = false;
			for (const BaseParse* item : expr->list())
			{
				if (item->type() == ParseType::Array)
					isArrayRead = true;
				else if (item->type() == ParseType::Symbol && dynamic_cast<const ParseSymbol*>(item)->symbol() == SymbolType::OpenArray)
					isArrayRead = true;
			}
			if (!_runExpressionList(expr, false, nullptr, _isCondition(inlineState)))
				return false;

			// Register the return variable AFTER the expression runs so any
			// uninitialised warnings for variables inside the expression fire correctly.
			if (func->returnArgument > 0 && (i == func->returnArgument - 1) &&
				expr->assignment() && expr->assignment()->type() == ParseType::Variable)
			{
				const ParseVariable* assignVar = dynamic_cast<const ParseVariable*>(expr->assignment());
				const std::wstring& name = assignVar->name();
				// Only register named variables (not temp vars like $VarGen.N)
				if (name.size() < 8 || name.substr(0, 8) != L"$VarGen.")
					(*_pVariables)[name] = func->returnValue;
			}

			if (expr->dataType() != DataTypes::Unknown && !isArrayRead)
			{
				if (!_isValidDataType(expr->dataType(), d->datatypes))
				{
					Warnings& warn = _addWarning(ParseWarnings::InvalidDataType, arg);
					warn.data.push_back(expr->data());
					warn.data.push_back(std::to_wstring(i));
					warn.data.push_back(_data->getDataTypeName(expr->dataType()));
					warn.data.push_back(_getDataTypesString(d->datatypes));
				}
			}
		}
		else if (arg->type() == ParseType::Variable && static_cast<int>(d->flags & ParDefFlags::Variable))
		{
			const ParseVariable* vari = dynamic_cast<const ParseVariable*>(arg);
			auto dts = vari->currentDataTypes();
			if (dts.empty()) dts = (*_pVariables)[vari->name()];
			// not data types
			if (dts.empty())
			{
				Warnings& warn = _addWarning(ParseWarnings::NullVariable, arg);
				warn.data.push_back(_displayVarName(arg->data()));
			}
			else if (!d->datatypes.empty() && d->datatypes.count(DataTypes::Constant) == 0 && !_isValidDataType(dts, d->datatypes) && !_typeTestedVars.count(vari->name()))
			{
				Warnings& warn = _addWarning(ParseWarnings::InvalidDataType, arg);
				warn.data.push_back(_displayVarName(arg->data()));
				warn.data.push_back(std::to_wstring(i));
				warn.data.push_back(_getDataTypesString(dts));
				warn.data.push_back(_getDataTypesString(d->datatypes));
			}
		}
		else if (arg->type() == ParseType::Constant && static_cast<int>(d->flags & ParDefFlags::Constant))
		{
			const ParseConstant* constant = dynamic_cast<const ParseConstant*>(arg);
			if (constant->dataType() == DataTypes::Unknown)
				continue;

			// A constant whose own type is accepted (e.g. DATATYPE_ARRAY is itself a
			// "Data Type" value) must not be judged by the type it refers to
			// (Array); only compare the referenced subtype otherwise.
			const DataTypes ownType = constant->dataType();
			// a parameter of type 'Constant' (DATATYPE_CONST, pardef CONSTANT) wants the constant itself, whatever type it holds
			const bool wantsConstant = d->datatypes.count(DataTypes::Constant) != 0;
			const bool ownTypeAccepted = wantsConstant || (ownType != DataTypes::Constant && ownType != DataTypes::Unknown &&
				ownType != DataTypes::Custom && _isValidDataType(ownType, d->datatypes));

			// add warnings about datatype mismatch
			if (!ownTypeAccepted && constant->subType() != DataTypes::Unknown && !_isValidDataType(constant->subType(), d->datatypes))
			{
				Warnings& warn = _addWarning(ParseWarnings::InvalidDataType, arg);
				warn.data.push_back(arg->data());
				warn.data.push_back(std::to_wstring(i));
				warn.data.push_back(_data->getDataTypeName(constant->subType()));
				warn.data.push_back(_getDataTypesString(d->datatypes));
			}

			// check for constant group
			if (a.constGroup && a.constGroup != constant->constGroup())
			{
				Warnings& warn = _addWarning(ParseWarnings::InvalidConstantGroup, constant);
				warn.data.push_back(constant->data());
				warn.data.push_back(std::to_wstring(i));
				warn.data.push_back(a.constGroup->name);
			}

		}
		else if (arg->type() == ParseType::String && static_cast<int>(d->flags & ParDefFlags::String))
			continue;
		else if (arg->type() == ParseType::Integer && static_cast<int>(d->flags & ParDefFlags::Integer))
			continue;
		else if (!d->datatypes.empty() && arg->type() != ParseType::Null)
		{
			ParseFail* fail = new ParseFail(arg, ParseErrors::InvalidArgumentType);
			fail->addData(_formatString(arg->dataType(), arg->data()));
			fail->addData(std::to_wstring(i));
			fail->addData(_getPardefFlagString(d->flags));
			_errors.push_back(fail);
			return false;
		}
	}

	// The extra arguments of a call() style function are not covered by the loop above, so
	// evaluate any function call, array read or property in them now, into a generated
	// variable, otherwise they are saved as raw source text: this->call("x", $t["a"], random(5))
	if (func->undefinedCount)
	{
		for (size_t i = func->arguments.size(); i < functionData->arguments()->count(); i++)
		{
			const BaseParse* extra = functionData->arguments()->get(i);
			if (extra->type() == ParseType::Function)
			{
				if (!_runFunction(const_cast<ParseFunction*>(dynamic_cast<const ParseFunction*>(extra)), InlineState::Inline))
					return false;
			}
			else if (extra->type() == ParseType::Array)
			{
				if (!_runArrayFunction(const_cast<ParseArray*>(dynamic_cast<const ParseArray*>(extra)), InlineState::Inline, false))
					return false;
			}
			else if (extra->type() == ParseType::Property)
			{
				if (!_runProperty(const_cast<ParseProperty*>(dynamic_cast<const ParseProperty*>(extra)), InlineState::Inline, false))
					return false;
			}
			else if (extra->type() == ParseType::Expression)
			{
				// a call, array read or longer expression: evaluate it into a generated variable
				ParseExpression* expr = const_cast<ParseExpression*>(dynamic_cast<const ParseExpression*>(extra));

				// a single call / array read / property: run it as normal and use its result variable
				if (!expr->assignment() && expr->list().size() == 1)
				{
					const BaseParse* inner = expr->list()[0];
					const ParseVariable* result = nullptr;
					bool ran = false;
					if (inner->type() == ParseType::Function)
					{
						ParseFunction* innerFunc = const_cast<ParseFunction*>(dynamic_cast<const ParseFunction*>(inner));
						if (!_runFunction(innerFunc, InlineState::Inline))
							return false;
						result = innerFunc->returnVariable();
						ran = true;
					}
					else if (inner->type() == ParseType::Array)
					{
						ParseArray* innerArr = const_cast<ParseArray*>(dynamic_cast<const ParseArray*>(inner));
						if (!_runArrayFunction(innerArr, InlineState::Inline, false))
							return false;
						if (innerArr->assignment() && innerArr->assignment()->type() == ParseType::Variable)
							result = dynamic_cast<const ParseVariable*>(innerArr->assignment());
						ran = true;
					}
					else if (inner->type() == ParseType::Property)
					{
						ParseProperty* innerProp = const_cast<ParseProperty*>(dynamic_cast<const ParseProperty*>(inner));
						if (!_runProperty(innerProp, InlineState::Inline, false))
							return false;
						if (innerProp->getterFunction())
						{
							const ParseFunction* getter = dynamic_cast<const ParseFunction*>(innerProp->getterFunction());
							if (getter)
								result = getter->returnVariable();
						}
						ran = true;
					}
					if (ran && result)
					{
						ParseVariable* copy = new ParseVariable(*result);
						copy->setFromParse(result);
						expr->setAssignment(copy);
						continue;
					}
				}

				if (!expr->assignment())
				{
					ParseVariable* var = new ParseVariable(functionData->line(), _makeTempVarName(), nullptr);
					var->setLinePosition(expr->linePos());
					var->setFile(_currentFile.back());
					var->setPosition(expr->startingPos(), expr->endingPos());
					(*_pVariables)[var->name()] = { DataTypes::Unknown };
					expr->setAssignment(var);
				}
				if (!_runExpressionList(expr, false, nullptr, _isCondition(inlineState)))
					return false;
			}
		}
	}

	// If this function uses undefinedCount (e.g. call()) and we found a
	// script definition, validate the extra arguments beyond func->arguments
	// against the script's declared parameter types.
	if (scriptDef && !_prePassMode && func->undefinedCount)
	{
		int scriptCheckArgIdx = -1;
		for (int j = 0; j < (int)func->arguments.size(); ++j)
			if (func->arguments[j].scriptCheck) { scriptCheckArgIdx = j; break; }

		int totalArgs = static_cast<int>(functionData->arguments()->count());
		for (int i = static_cast<int>(func->arguments.size()); i < totalArgs; ++i)
		{
			const BaseParse* arg = functionData->arguments()->get(i);
			int sIdx = i - scriptCheckArgIdx - 1;
			if (sIdx < 0 || sIdx >= static_cast<int>(scriptDef->args.size()))
				continue;

			const CScriptData::ScriptArgDef& sArg = scriptDef->args[sIdx];
			ParDefData scriptArgTypes;
			scriptArgTypes.datatypes = !sArg.overrideTypes.empty() ? sArg.overrideTypes : _scriptArgTypes(sArg.pardef, sArg.altPardefs);
			const ParDefData* sPd = &scriptArgTypes;
			if (sPd->datatypes.empty() ||
				sPd->datatypes.find(DataTypes::Unknown) != sPd->datatypes.end())
				continue;

			if (arg->type() == ParseType::Variable)
			{
				std::unordered_set<DataTypes> dt = _getActualDataTypes(arg);
				if (!dt.empty() && dt.find(DataTypes::Unknown) == dt.end() &&
					!_isValidDataType(dt, sPd->datatypes))
				{
					Warnings& warn = _addWarning(ParseWarnings::InvalidDataType, arg);
					warn.data.push_back(_displayVarName(arg->data()));
					warn.data.push_back(std::to_wstring(i));
					warn.data.push_back(_getDataTypesString(dt));
					warn.data.push_back(_getDataTypesString(sPd->datatypes));
				}
			}
		}
	}

	// store datatype of return value
	// if the command has an argument that counts as a return (ie Inc/Dec)
	if (func->returnValueType != RetVarType::None)
	{
		if (functionData->returnVariable())
		{
			// Don't overwrite with the function's own (Unknown) return type if a
			// scriptCheck argument already resolved the correct type from the script def.
			bool scriptDefHasReturnType = scriptDef &&
				!scriptDef->returnTypes.empty() &&
				scriptDef->returnTypes.find(DataTypes::Unknown) == scriptDef->returnTypes.end();

			if (!scriptDefHasReturnType)
			{
				// data::get("key") has the type given by a #datahint for that key
				const std::unordered_set<DataTypes>* returnTypes = &func->returnValue;
				if (functionData->arguments() && functionData->arguments()->count() > 0)
				{
					std::wstring fname = func->name;
					for (auto& ch : fname) ch = static_cast<wchar_t>(towlower(ch));
					if (fname == L"getglobaldata")
					{
						const DataHint* hint = _findDataHint(functionData->arguments()->get(0));
						if (hint && !hint->types.empty())
							returnTypes = &hint->types;
					}
				}
				functionData->returnVariable()->setDataTypes(*returnTypes);
				_setVarTypes(functionData->returnVariable()->name(), *returnTypes);
			}
		}

		if (func->returnArgument > 0)
		{
			if (func->returnArgument <= (int)functionData->arguments()->count())
			{
				const BaseParse* arg = functionData->arguments()->get(func->returnArgument - 1);
				if (arg->type() == ParseType::Variable)
				{
					const ParseVariable* varArg = dynamic_cast<const ParseVariable*>(arg);
					_setVarTypes(varArg->name(), func->returnValue);

					if (!_prePassMode)
						_currentScript->addVariable(varArg->name());

					// once we have parsed the function, we can move it to the retvar
					if (!functionData->returnVariable())
						functionData->setReturnVariable(const_cast<ParseVariable*>(varArg));
				}
				else if (arg->type() == ParseType::Expression && functionData->returnVariable())
				{
					const ParseVariable* retVar = dynamic_cast<const ParseVariable*>(functionData->returnVariable());
					if (retVar)
					{
						_setVarTypes(retVar->name(), func->returnValue);
						if (!_prePassMode)
							_currentScript->addVariable(retVar->name());
						// Assignment on the expression is already set by the argument
						// processing loop above — no setAssignment needed here.
					}
				}
			}
		}
	}

	// In pre-pass mode we only want variable type tracking — skip all script output
	if (_prePassMode)
		return true;

	// ── endsub validity check ────────────────────────────────────────────────
	// "endsub" only makes sense once at least one label (sub) has been defined
	// earlier in the script. Using it before any label exists is an error.
	if (func->name == L"endsub" && !_anyLabelSeen)
	{
		_addError(ParseErrors::EndsubWithoutLabel, functionData);
		return false;
	}

	// ── Return type check ────────────────────────────────────────────────────
	// If this is a return() call inside a function definition, check the argument
	// type against the declared function return type(s) — including DATATYPE_NULL
	// (void), where returning any non-null value should be flagged. Multiple
	// allowed types (DATATYPE_NULL|DATATYPE_SHIP) are supported — the return
	// value's type must match at least one of them.
	if (_inFunctionDef && func->name == L"return" &&
		!_functionReturnTypes.empty() &&
		functionData->arguments() && functionData->arguments()->count() > 0)
	{
		const BaseParse* retArg = functionData->arguments()->get(0);
		std::unordered_set<DataTypes> retDts;

		if (retArg->type() == ParseType::Variable)
			retDts = _getActualDataTypes(retArg);
		else if (retArg->type() == ParseType::Function)
		{
			const ParseFunction* retFunc = dynamic_cast<const ParseFunction*>(retArg);
			if (retFunc->returnVariable())
				retDts = _getActualDataTypes(retFunc->returnVariable());
		}
		else if (retArg->type() == ParseType::Constant)
		{
			const ParseConstant* c = dynamic_cast<const ParseConstant*>(retArg);
			DataTypes st = c->subType();
			retDts.insert(st != DataTypes::Unknown ? st : c->dataType());
		}
		else if (retArg->type() == ParseType::Null)
		{
			retDts.insert(DataTypes::Null);
		}

		if (!retDts.empty() && retDts.find(DataTypes::Unknown) == retDts.end())
		{
			bool matches = false;
			for (DataTypes dt : retDts)
			{
				if (_functionReturnTypes.find(dt) != _functionReturnTypes.end())
				{
					matches = true;
					break;
				}
			}
			if (!matches)
			{
				Warnings& warn = _addWarning(ParseWarnings::InvalidDataType, retArg);
				warn.data.push_back(retArg->data());
				warn.data.push_back(L"-1"); // -1 = return value, not an argument index
				warn.data.push_back(_getDataTypesString(retDts));
				warn.data.push_back(_getDataTypesString(_functionReturnTypes));
			}
		}
	}

	// When running as an inline function inside an else-if condition expression,
	// insert BEFORE the opening if block rather than appending after the end block.
	bool isInsideElseIf = false;
	if (_isCondition(inlineState) && !_conditionStack.empty() && !functionData->condition())
	{
		ConditionType top = _conditionStack.back().type;
		isInsideElseIf = (top == ConditionType::ElseIf);
	}

	if (isInsideElseIf)
		_currentScript->insertFunction(func->id, functionData);
	else
		_currentScript->addFunction(func->id, functionData, functionData->isPostRun(), _isInline(inlineState));

	// if the function has a refobj of null, add a null item — but only
	// when no object has already been provided by the caller.
	if (!functionData->object() && func->refObjType.size() > 1 && func->refObjType.find(DataTypes::Null) != func->refObjType.end())
	{
		auto constData = _data->findConstant(L"NULL");
		if (constData)
			functionData->setObject(new ParseConstant(functionData->line(), constData));
		else
			functionData->setObject(new ParseNull(functionData->line()));
	}

	for (auto itr = func->order.begin(); itr != func->order.end(); itr++)
	{
		int addArg = -1;
		std::wstring a = *itr;
		if (a == L"RetVar")
		{
			if (functionData->condition())
				_currentScript->addFunctionCondition(functionData->condition());
			else if (func->returnArgument > 0 && func->returnArgument <= (int)functionData->arguments()->count())
			{
				const BaseParse* arg = functionData->arguments()->get(func->returnArgument - 1);
				if (arg->type() == ParseType::Expression && functionData->returnVariable())
					_currentScript->addRetVar(functionData->returnVariable());
				else
					_currentScript->addRetVar(arg);
			}
			else if (functionData->returnVariable())
			{
				const ParseVariable* vari = dynamic_cast<const ParseVariable*>(functionData->returnVariable());
				// data::get("key") with a #datahint keeps the hinted type
				const DataHint* retHint = nullptr;
				if (functionData->arguments() && functionData->arguments()->count() > 0)
				{
					std::wstring fname = func->name;
					for (auto& ch : fname) ch = static_cast<wchar_t>(towlower(ch));
					if (fname == L"getglobaldata")
						retHint = _findDataHint(functionData->arguments()->get(0));
				}
				if (retHint && !retHint->types.empty())
				{
					(*_pVariables)[vari->name()] = retHint->types;
				}
				else if (func->returnValue.empty())
				{
					(*_pVariables)[vari->name()].clear();
					(*_pVariables)[vari->name()].insert(DataTypes::Unknown);
				}
				else
				{
					// Only overwrite if _pVariables hasn't already been set to a more
					// specific type by a scriptCheck in _doGlobalFunction.
					auto existItr = _pVariables->find(vari->name());
					bool alreadySpecific = existItr != _pVariables->end() &&
						!existItr->second.empty() &&
						existItr->second != func->returnValue &&
						existItr->second.find(DataTypes::Unknown) == existItr->second.end();
					if (!alreadySpecific)
						(*_pVariables)[vari->name()] = func->returnValue;
				}

				_currentScript->addRetVar(functionData->returnVariable());
			}
			else
			{
				functionData->setCondition(new ParseCondition(L"", Conditions::None));
				_currentScript->addFunctionCondition(functionData->condition());
			}
		}
		else if (a == L"RefObj" && functionData->object())
			_currentScript->addFunctionArgument(functionData->object(), ParDef::Unknown);
		else if (a == L"Arg0")
			addArg = 0;
		else if (a == L"Arg1")
			addArg = 1;
		else if (a == L"Arg2")
			addArg = 2;
		else if (a == L"Arg3")
			addArg = 3;
		else if (a == L"Arg4")
			addArg = 4;
		else if (a == L"Arg5")
			addArg = 5;
		else if (a == L"Arg6")
			addArg = 6;
		else if (a == L"Arg7")
			addArg = 7;
		else if (a == L"Arg8")
			addArg = 8;
		else if (a == L"Arg9")
			addArg = 9;

		if (addArg >= 0)
		{
			ParDef pardef = ParDef::Unknown;
			if (func->arguments.size() >= addArg)
				pardef = func->arguments[addArg].pardef;

			if (functionData->arguments()->count() >= addArg)
			{
				// Use folded negative integer if this argument was simplified
				auto foldedItr = foldedNegatives.find(addArg);
				const BaseParse* argToAdd = (foldedItr != foldedNegatives.end())
					? static_cast<const BaseParse*>(foldedItr->second)
					: functionData->arguments()->get(addArg);
				_currentScript->addFunctionArgument(argToAdd, pardef);
			}
		}
	}


	// if undefined count, then also add them after the rest
	if (func->undefinedCount)
	{
		_currentScript->setFunctionUndefinedCount(static_cast<unsigned int>(functionData->arguments()->count() - func->arguments.size()));
		for (size_t i = func->arguments.size(); i < functionData->arguments()->count(); i++)
		{
			auto foldedItr = foldedNegatives.find(static_cast<int>(i));
			const BaseParse* argToAdd = (foldedItr != foldedNegatives.end())
				? static_cast<const BaseParse*>(foldedItr->second)
				: functionData->arguments()->get(i);
			_currentScript->addFunctionArgument(argToAdd, ParDef::Unknown);
		}
	}

	if (runExpr)
	{
		if (!_runExpressionList(runExpr, true, nullptr, _isCondition(inlineState)))
			return false;
	}

	// truetypes: "if ($obj->exists())" - inside the block $obj is one of the types the function lists (e.g. an object)
	if (!_prePassMode && origCondition && !func->refTrueTypes.empty() && functionData->object() &&
		functionData->object()->type() == ParseType::Variable && !_conditionStack.empty())
	{
		ConditionEntry& top = _conditionStack.back();
		if (top.condPtr == origCondition && top.narrowName.empty() &&
			(top.condPtr->condition() == Conditions::If || top.condPtr->condition() == Conditions::ElseIf))
		{
			const std::wstring name = dynamic_cast<const ParseVariable*>(functionData->object())->name();
			auto it = _pVariables->find(name);
			top.narrowHad = it != _pVariables->end();
			if (top.narrowHad) top.narrowSaved = it->second;
			// a variable that is already a specific object type (or null) stays that type, minus null
			std::unordered_set<DataTypes> narrowed = func->refTrueTypes;
			if (top.narrowHad)
			{
				std::unordered_set<DataTypes> prevObj = top.narrowSaved;
				prevObj.erase(DataTypes::Null);
				bool allObj = !prevObj.empty();
				for (DataTypes pt : prevObj)
					if (!(static_cast<int>(pt) & _SCRIPT_DATATYPE_FLAG_OBJ)) { allObj = false; break; }
				if (allObj)
					narrowed = prevObj;
			}
			top.narrowSet = narrowed;
			top.narrowName = name;
			(*_pVariables)[name] = narrowed;
		}
	}

	return true;
}

// ─────────────────────────────────────────────────────────────────────────────
// _parseMacro — runs after parseFunctions in _parseDataList.
//
// Two responsibilities, in order:
//
//  1) DETECTION (stack empty, or top macro body already open):
//     Scan `list` for a keyword immediately followed by a Brackets node that
//     matches a known macro.  If found: extract args, create ParseMacro, push
//     to stack, then fall through into phase 2 to consume the opening {.
//     Non-block macros are expanded immediately (no stack push).
//
//  2) OPEN BRACE CONSUMPTION (top macro on stack has isBlock()==false):
//     Scan `list` for the opening {, consume it, set depth=1, move any
//     trailing items into the macro node, and return true.
//     If { is not on this list yet, return true (wait for next call).
//
// Body accumulation (isBlock()==true) is handled at the TOP of _parseDataList,
// not here.
//
// Returns true  → all items consumed; _parseDataList should return true.
// Returns false → nothing matched / nothing to do; caller continues normally.
// ─────────────────────────────────────────────────────────────────────────────
bool CScriptParser::_parseMacro(std::vector<const BaseParse*>& list)
{
	// ── Phase 1: detect macro keyword + brackets in the list ─────────────────
	// Only run detection when the stack is empty, or the top macro's body is
	// already open (i.e. we are not just waiting for { from a previous push).
	if (_macroParseStack.empty() || _macroParseStack.back()->isBlock())
	{
		// Walk forward looking for keyword immediately followed by brackets
		for (size_t i = 0; i + 1 < list.size(); ++i)
		{
			if (list[i]->type() != ParseType::Keyword)  continue;
			if (list[i + 1]->type() != ParseType::Brackets) continue;

			const ParseKeyword* keyword = dynamic_cast<const ParseKeyword*>(list[i]);
			const MacroData* macro = _data->findMacro(keyword->keyword());
			if (!macro) continue;

			const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(list[i + 1]);

			// ── Extract arguments from brackets ───────────────────────────────
			std::vector<std::wstring> macroArgs;
			std::vector<const BaseParse*> macroArgNodes;
			std::wstring currentArg;
			std::vector<const BaseParse*> currentArgTokens;
			int depth = 0;
			// Rebuild an argument from the original source text when it has several
			// tokens: token data() drops pieces such as the "$obj->" of a method call.
			auto argText = [&](const std::wstring& joined, const std::vector<const BaseParse*>& toks) -> std::wstring
			{
				// A method call may already be a single ParseFunction/ParseProperty whose
				// data() omits its object ("$obj->"); put the object text back.
				if (toks.size() == 1)
				{
					std::function<std::wstring(const BaseParse*)> full = [&](const BaseParse* n) -> std::wstring
					{
						const BaseParse* obj = nullptr;
						if (n->type() == ParseType::Function)
							obj = dynamic_cast<const ParseFunction*>(n)->object();
						else if (n->type() == ParseType::Property)
							obj = dynamic_cast<const ParseProperty*>(n)->object();
						if (!obj)
							return n->data();
						return full(obj) + L"->" + n->data();
					};
					return full(toks[0]);
				}
				if (toks.size() > 1 && joined.find(L'(') != std::wstring::npos)
				{
					size_t st = toks.front()->startingPos();
					size_t en = toks.back()->endingPos();
					const std::wstring& src = keyword->line();
					if (en > st && en <= src.size())
						return src.substr(st, en - st);
				}
				return joined;
			};
			for (const BaseParse* item : brackets->constList())
			{
				if (item->type() == ParseType::Symbol)
				{
					const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(item);
					if (sym->symbol() == SymbolType::Comma && depth == 0)
					{
						std::wstring argStr = argText(currentArg, currentArgTokens);
						size_t s = argStr.find_first_not_of(L" \t");
						size_t e = argStr.find_last_not_of(L" \t");
						macroArgs.push_back(s != std::wstring::npos ? argStr.substr(s, e - s + 1) : L"");
						macroArgNodes.push_back(currentArgTokens.size() == 1 ? CopyParse(currentArgTokens[0]) : nullptr);
						currentArg.clear();
						currentArgTokens.clear();
						continue;
					}
					else if (sym->symbol() == SymbolType::OpenBracket)  depth++;
					else if (sym->symbol() == SymbolType::CloseBracket) depth--;
				}
				currentArg += item->data();
				currentArgTokens.push_back(item);
			}
			// Last arg
			{
				std::wstring argStr = argText(currentArg, currentArgTokens);
				size_t s = argStr.find_first_not_of(L" \t");
				size_t e = argStr.find_last_not_of(L" \t");
				if (s != std::wstring::npos)
					macroArgs.push_back(argStr.substr(s, e - s + 1));
				macroArgNodes.push_back(currentArgTokens.size() == 1 ? CopyParse(currentArgTokens[0]) : nullptr);
			}

			// A macro that declares its arguments must be called with exactly that many
			// (otherwise the template is left with a raw %ARGn% placeholder and the error is confusing).
			if (!macro->argNames.empty() && macroArgs.size() != macro->argNames.size())
			{
				ParseFail* fail = new ParseFail(keyword, ParseErrors::InvalidArgumentCount);
				fail->addData(std::to_wstring(macroArgs.size()));
				fail->addData(std::to_wstring(macro->argNames.size()));
				_errors.push_back(fail);
				return false;
			}

			size_t macroLinePos          = keyword->linePos();
			std::wstring macroSourceLine = keyword->line();

			// Remove keyword + brackets from list; collect everything after them
			std::vector<const BaseParse*> remainder(list.begin() + i + 2, list.end());
			// Everything in front of the macro (for example "sub Foo() { if ($x) {") is a
			// statement that has not been run yet. It must not be lost, keep it so it can be
			// processed in front of the expansion.
			std::vector<const BaseParse*> prefix(list.begin(), list.begin() + i);
			// A macro nested inside an open macro body: the statements in front of it
			// (for example "if ($x) {") are not part of the inner macro. Finish parsing them
			// and keep them as items of the outer macro, ahead of the inner macro node.
			if (!_macroParseStack.empty() && _macroParseStack.back()->isBlock() && !prefix.empty())
			{
				ParseMacro* outer = _macroParseStack.back();
				std::vector<const BaseParse*> pf(prefix);
				prefix.clear();
				if (!_macroDrainRan)
				{
					for (const BaseParse* p : pf)
					{
						if (p->type() != ParseType::Symbol) continue;
						SymbolType sym = dynamic_cast<const ParseSymbol*>(p)->symbol();
						if (sym == SymbolType::StartBlock) outer->setDepth(outer->depth() + 1);
						else if (sym == SymbolType::EndBlock) outer->setDepth(outer->depth() - 1);
					}
				}
				std::vector<const BaseParse*> tmp;
				if (!_findArrays(pf, true)) return false;
				tmp.swap(pf);
				if (!parseProperties(tmp, pf)) return false;
				if (!_parseArrays(pf, true)) return false;
				if (!_checkListOrder(pf, ParseErrors::MissingSemiColon)) return false;
				tmp.clear();
				if (!_parseExpressions(pf, tmp)) return false;
				for (const BaseParse* p : tmp)
					outer->addItem(p);
			}
			list.erase(list.begin() + i, list.end());
			delete keyword;
			delete brackets;

			if (!macro->hasBlock)
			{
				// Inline (non-block) macro — expand immediately
				if (!_expandMacro(macro, macroArgs, macroArgNodes, {}, macroLinePos, macroSourceLine, nullptr, false))
					return false;
				// Put remainder back and let _parseDataList continue
				list.insert(list.end(), remainder.begin(), remainder.end());
				return false;
			}

			// Block macro — create node and push to stack
			ParseMacro* macroNode = new ParseMacro(
				macroSourceLine, macro,
				std::move(macroArgs), std::move(macroArgNodes),
				macroLinePos);

			// A top level macro keeps the statements in front of it. They are put back in
			// front of the first expanded line (see _expandMacro). Before this they were
			// silently dropped, so "if ($a) {" directly followed by foreach lost its if.
			if (_macroParseStack.empty() && !prefix.empty())
				macroNode->setPrefix(prefix);

			_macroParseStack.push_back(macroNode);

			// remainder is the list we now search for {
			list = std::move(remainder);
			break; // fall through to phase 2
		}
	}

	// ── Phase 2: consume the opening { for the top macro (isBlock()==false) ──
	if (_macroParseStack.empty() || _macroParseStack.back()->isBlock())
		return false; // nothing pushed, or body already open

	ParseMacro* macroNode = _macroParseStack.back();

	for (auto it = list.begin(); it != list.end(); )
	{
		const BaseParse* p = *it;
		if (p->type() == ParseType::Symbol &&
			dynamic_cast<const ParseSymbol*>(p)->symbol() == SymbolType::StartBlock)
		{
			// Consume the { — body opener, not a body item.
			// The depth scan in _parseDataList already incremented _functionDefDepth
			// and _subDefDepth for this {; undo that since _expandMacro's StartBlock
			// case will emit its own { which _runParse will count.
			//
			// If there is an outer macro body already open (size >= 2), the drain
			// in _parseDataList already incremented the outer macro's depth for
			// this same {.  Undo that increment here so the outer macro's depth
			// stays balanced — it will never see the matching } for this { because
			// the inner macro consumes it.
			delete p;
			it = list.erase(it);
			macroNode->setBlock(true);
			macroNode->setDepth(1);
			if (_functionDefDepth > 1) _functionDefDepth--;
			if (_subDefDepth > 1)      _subDefDepth--;
			if (_macroParseStack.size() >= 2 && _macroDrainRan)
			{
				ParseMacro* outerMacro = _macroParseStack[_macroParseStack.size() - 2];
				if (outerMacro->isBlock() && outerMacro->depth() > 1)
					outerMacro->setDepth(outerMacro->depth() - 1);
			}
			// Leave remaining items in list so the caller (_parseDataList) can
			// process them through the normal pipeline then append to the macro node.
			list = std::vector<const BaseParse*>(it, list.end());
			return false; // signal caller: { consumed, remainder still in list
		}
		// Items before { go into the node
		macroNode->addItem(p);
		it = list.erase(it);
	}

	// { not on this list — will arrive on the next _parseDataList call
	return true;
}

bool CScriptParser::_parseDataList(std::vector<const BaseParse*>& list)
{
	// Track whether the depth-drain ran for this call (it runs when isBlock() is true
	// at the drain site — line ~6039).  Used below to avoid double-counting {/}.
	bool macroDepthDrainRan = false;
	_macroDrainRan = false;

	// If a macro is waiting for its opening {, try to consume it now.
	// This handles the case where { arrives on its own line after the macro keyword.
	if (!_macroParseStack.empty() && !_macroParseStack.back()->isBlock())
	{
		if (_parseMacro(list))
			return true; // still waiting for { (e.g. empty line)
		// _parseMacro found { and set isBlock()==true; list now contains any
		// same-line remainder — fall through to the body drain below.
	}

	// If we are already inside an open macro body, strip depth-tracking symbols
	// from the list so the normal pipeline below sees only real statement items.
	// We track depth here; when depth hits 0 the body is complete.
	bool _macroDone = false;
	if (!_macroParseStack.empty() && _macroParseStack.back()->isBlock())
	{
		macroDepthDrainRan = true;
		_macroDrainRan = true;
		ParseMacro* macroNode = _macroParseStack.back();
		for (auto it = list.begin(); it != list.end(); )
		{
			const BaseParse* p = *it;
			if (p->type() == ParseType::Symbol)
			{
				const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(p);
				if (sym->symbol() == SymbolType::StartBlock)
				{
					macroNode->setDepth(macroNode->depth() + 1);
					// Keep { in list so inner blocks parse correctly
					++it;
					continue;
				}
				else if (sym->symbol() == SymbolType::EndBlock)
				{
					macroNode->setDepth(macroNode->depth() - 1);
					if (macroNode->depth() <= 0)
					{
						it = list.erase(it); // consume the closing }
						_macroDone = true;
						break;
					}
					// Inner } — keep it in list
					++it;
					continue;
				}
			}
			++it;
		}
		// If body not yet complete and nothing left, return — more lines to come.
		if (!_macroDone && list.empty())
			return true;
	}

	// replace the entries with brackets
	if (!parseListBrackets(list))
		return false;

	// replace the conditions
	if (!_parseAllConditions(list))
		return false;

	// replace the conditions
	if (!_parseNamespaces(list))
		return false;

	if (!_parseFunctionDef(list))
		return false;


	// Desugar ++, --, +=, -=, *=, /= before any other processing
	if (!_parseCompoundAssignment(list))
		return false;

	// find all properties
	{
		std::vector<const BaseParse*> originalList(list);
		list.clear();
		if (!findProperties(originalList, list))
			return false;
	}

	// find all function calls (also detects macro keywords and pushes ParseMacro)
	{
		std::vector<const BaseParse*> originalList(list);
		list.clear();
		if (!parseFunctions(originalList, list))
			return false;
	}

	// After parseFunctions: detect and open macro bodies.  We loop because when
	// the outer macro keyword, its {, and an inner macro keyword + { all arrive
	// in the same parseLine batch (e.g. "foreach(...) { foreach(...) { stmt; }}")
	// a single _parseMacro call only handles the outermost layer.  After Phase 2
	// opens the outer body the remainder still contains the inner macro keyword;
	// we must run Phase 1 again on that remainder so the inner macro is pushed
	// before the expression pipeline (which runs below) mangles its keyword tokens.
	//
	// Loop invariant:
	//   - Each iteration calls _parseMacro on the current list.
	//   - If it returns true  → it is waiting for a { on a future line; stop.
	//   - If it returns false → it either (a) opened a new body (back isBlock=true)
	//     and left a remainder in list, or (b) did nothing.  In case (a) run again
	//     so the remainder's inner macro keyword is detected.  In case (b) the
	//     back is still isBlock=false (or stack is now empty after a macro was
	//     expanded inline), so the loop terminates.
	//
	// Safety: each iteration either pushes a new macro (stack grows) or does
	// nothing (terminates).  The stack cannot grow unboundedly because a macro
	// keyword is consumed on each push, so the list shrinks.
	{
		size_t stackSizeBefore = _macroParseStack.size();
		while (true)
		{
			if (_parseMacro(list))
				return true; // waiting for { on a future line

			// Did _parseMacro just open a new body whose remainder may contain
			// another macro keyword?
			if (!_macroParseStack.empty() &&
				_macroParseStack.back()->isBlock() &&
				_macroParseStack.size() > stackSizeBefore)
			{
				// A new macro was opened this iteration; update baseline and loop
				// to detect any further nested macro keyword in the remainder.
				stackSizeBefore = _macroParseStack.size();
				continue;
			}
			break;
		}
	}

	// If _parseMacro just opened a macro body (isBlock()==true) during THIS call,
	// scan the remainder of list for raw { and } symbols and update macroNode->depth().
	// This is necessary when the macro keyword, its opening {, and inner body content
	// (including nested { and }) all arrive in the same parseLine batch — the drain
	// at the top of this function was skipped (isBlock was false at entry), so any
	// inner { from e.g. "while(...) {" inside the body would not have been counted,
	// causing the next } to prematurely set depth to 0 and trigger _macroDone early.
	// Guard: only run when the depth-drain did NOT run for this call.
	// If the drain ran, it already counted {/} so we must not count them again.
	if (!macroDepthDrainRan && !_macroParseStack.empty() && _macroParseStack.back()->isBlock())
	{
		ParseMacro* macroNode = _macroParseStack.back();
		for (const BaseParse* p : list)
		{
			if (p->type() == ParseType::Symbol)
			{
				const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(p);
				if (sym->symbol() == SymbolType::StartBlock)
					macroNode->setDepth(macroNode->depth() + 1);
				else if (sym->symbol() == SymbolType::EndBlock)
					macroNode->setDepth(macroNode->depth() - 1);
			}
		}
	}

	// find all arrays
	if (!_findArrays(list, true))
		return false;

	// parse all properties	
	{
		std::vector<const BaseParse*> originalList(list);
		list.clear();
		if (!parseProperties(originalList, list))
			return false;
	}


	// replace the array brackets
	if (!_parseArrays(list, true))
		return false;

	// check for errors
	if (!_checkListOrder(list, ParseErrors::MissingSemiColon))
		return false;

	// special case for empty if statment
	if (list.size() == 2 && list.front()->type() == ParseType::Condition && list.back()->type() == ParseType::Brackets)
	{
		ParseSymbol* start = new ParseSymbol(list.back()->line(), L"{");
		start->setFromParse(list.back());
		start->setData(L"{");
		ParseSymbol* end = new ParseSymbol(list.back()->line(), L"}");
		end->setFromParse(list.back());
		end->setData(L"}");
		list.push_back(start);
		list.push_back(end);
	}

	// create expression list
	{
		std::vector<const BaseParse*> originalList(list);
		list.clear();
		if (!_parseExpressions(originalList, list))
			return false;

	}

	// an empty statement (a stray ";" after a complete statement, e.g. left behind when a
	// #define macro such as a disabled debug call expands to nothing) is ignored
	for (size_t i = list.size(); i-- > 1;)
	{
		if (list[i]->type() == ParseType::Expression && dynamic_cast<const ParseExpression*>(list[i])->size() == 0 && list[i - 1]->type() == ParseType::Expression)
		{
			delete list[i];
			list.erase(list.begin() + i);
		}
	}

	// check for expression errors
	if (!_checkExpressionValidity(list, true))
		return false;

	// If we are (or were) inside a macro body, append this line's parsed items
	// to the macro node, then expand if the body just completed.
	if (_macroDone || (!_macroParseStack.empty() && _macroParseStack.back()->isBlock()))
	{
		ParseMacro* macroNode = _macroParseStack.back();
		for (auto* item : list)
		{
			macroNode->addItem(item);
		}
		list.clear();

		if (_macroDone)
		{
			_macroParseStack.pop_back();
			macroNode->setBodyComplete(true);

			// If another macro's body-drain is still active (outer foreach collecting
			// its body), do NOT expand this inner macro right now.  Expanding it here
			// would cause its parseLine output to be captured into the outer body drain
			// (double-emission later).  Instead, just add this ParseMacro node to the
			// outer macro's items list; the deferred _runDataList call will invoke
			// _expandMacro for it at the correct time (while the while conditionStack
			// entry is live).
			if (!_macroParseStack.empty() && _macroParseStack.back()->isBlock())
			{
				_macroParseStack.back()->addItem(macroNode);
			}
			else
			{
				if (!_expandMacro(macroNode->macro(), macroNode->args(),
					macroNode->argNodes(), {}, macroNode->macroLinePos(), macroNode->line(), macroNode, false))
					return false;
			}
		}
		return true;
	}

	return true;
}

void CScriptParser::_emitWhileReEval()
{
	// Find the nearest While entry on the condition stack and:
	// 1. Re-run inline functions that generated $VarGenWhile temp vars
	// 2. Run any captured post-run (inc/dec) nodes that were suppressed at the while level
	// 3. Duplicate any post-run entries that were flushed into _functions
	for (auto itr = _conditionStack.rbegin(); itr != _conditionStack.rend(); ++itr)
	{
		if (itr->type != ConditionType::While || !itr->whileExpression)
			continue;

		// Re-run inline functions that generated $VarGenWhile temp vars
		_emitWhileReEvalList(itr->whileExpression->list());

		// Run captured inc/dec nodes at continue/end.
		// For post-increment (isPostRun==true originally): clear flag so addFunction
		// writes immediately, then restore.
		// For pre-increment (isPostRun==false): just run directly, no flag change.
		for (const BaseParse* node : itr->whilePostRunNodes)
		{
			ParseFunction* fn = const_cast<ParseFunction*>(dynamic_cast<const ParseFunction*>(node));
			bool wasPostRun = fn->isPostRun();
			if (wasPostRun)
				fn->setPostRun(false);
			_runParse(node, nullptr, nullptr, false, InlineState::Normal);
			if (wasPostRun)
				fn->setPostRun(true);
		}

		// Duplicate any post-run entries flushed into _functions (other cases)
		for (size_t i = 0; i < itr->whilePostRunCount; i++)
			_currentScript->duplicateFunction(itr->whilePostRunStart + i);

		return; // innermost while only
	}
}

void CScriptParser::_emitWhileReEvalList(const std::vector<const BaseParse*>& list)
{
	// Recursively walk the parse list, re-running only nodes that produced
	// $VarGenWhile temp variables or are inline properties/arrays that may have.
	for (auto item : list)
	{
		if (item->type() == ParseType::Expression)
		{
			// Recurse into nested expressions
			const ParseExpression* expr = dynamic_cast<const ParseExpression*>(item);
			_emitWhileReEvalList(expr->list());
		}
		else if (item->type() == ParseType::Function)
		{
			// Only re-run if this function produced a $VarGenWhile temp var
			const ParseFunction* fn = dynamic_cast<const ParseFunction*>(item);
			if (fn->returnVariable() &&
				fn->returnVariable()->name().substr(0, 13) == L"$VarGenWhile.")
			{
				_runParse(item, nullptr, nullptr, false, InlineState::Inline);
			}
		}
		else if (item->type() == ParseType::Property ||
			item->type() == ParseType::Array)
		{
			// ParseProperty and ParseArray generate temp vars on internal ParseFunction
			// objects — we can't check returnVariable() directly.
			// Re-run them unconditionally if they appear in the while expression.
			_runParse(item, nullptr, nullptr, false, InlineState::Inline);
		}
	}
}

void CScriptParser::_addExpressionItem(const BaseParse* parse)
{
	if (parse->type() == ParseType::Brackets)
	{
		const ParseBrackets* bracket = dynamic_cast<const ParseBrackets*>(parse);
		auto item = bracket->singleItem();
		if (item)
		{
			if (item->type() == ParseType::Expression)
				_currentScript->addFunctionArgument(item, ParDef::Unknown);
			else
				_addExpressionItem(item);
		}
		else
		{
			for (auto itr = bracket->list().begin(); itr != bracket->list().end(); itr++)
				_addExpressionItem(*itr);
		}
	}
	else if (parse->type() == ParseType::Expression)
	{
		auto expression = dynamic_cast<const ParseExpression*>(parse);
		if (expression->assignment())
			_addExpressionItem(expression->assignment());
		else if (expression->list().size() == 1)
			_addExpressionItem(expression->list()[0]);
		else
			_currentScript->addFunctionArgument(expression, ParDef::Unknown);
	}
	else if (parse->type() == ParseType::Array)
	{
		auto arr = dynamic_cast<const ParseArray*>(parse);
		if (!arr->assignment())
		{
			_generatedVariables++;
			std::unordered_set<DataTypes> types;
			types.insert(DataTypes::Unknown);
			ParseVariable* var = new ParseVariable(arr->line(), _makeTempVarName(), &types);
			(*_pVariables)[var->name()] = types;
			const_cast<ParseArray*>(arr)->setAssignment(var);
		}
		_currentScript->addFunctionArgument(parse, ParDef::Unknown);
	}
	else
		_currentScript->addFunctionArgument(parse, ParDef::Unknown);
}

bool CScriptParser::_addLabel(const ParseKeyword* keyword)
{
	if (_prePassMode)
	{
		// During pre-pass, record which sub we're entering so variable
		// assignments can be stored in that sub's map.
		_currentSubLabel = keyword->keyword();
		_subVariables[_currentSubLabel]; // ensure entry exists
		_pVariables = &_subVariables[_currentSubLabel]; // redirect writes to sub map
		_prePassDepth = 0;
		return true;
	}

	_anyLabelSeen = true; // a label exists — endsub is now valid from here on

	if (!_mainCompleted && _inSubDef)
	{
		// This label is part of a sub/function that appears before main closes —
		// defer so it ends up after main's commands in the compiled output.
		// Labels inside main's own body (_inFunctionDef, not _inSubDef) write immediately.
		const std::wstring& name = keyword->keyword();
		if (_deferredLabelNames.find(name) != _deferredLabelNames.end() ||
			!_currentScript->isLabelAvailable(name))
			return false; // duplicate — caller will report the error

		_deferredLabelNames.insert(name);
		PendingSubAction action;
		action.label = keyword;
		_pendingSubActions.push_back(action);
		_createdData.push_back(keyword);
		return true;
	}

	if (_currentScript->addLabel(keyword))
	{
		_createdData.push_back(keyword);
		_applySubEntryTypes(keyword->keyword());
		return true;
	}

	return false;
}

const CScriptData::ScriptDef* CScriptParser::_findScriptDef(const std::wstring& name)
{
	const CScriptData::ScriptDef* base = _data->findScript(name);
	auto retItr = _scriptReturnOverrides.find(name);
	auto argItr = _scriptArgOverrides.find(name);
	if (retItr == _scriptReturnOverrides.end() && argItr == _scriptArgOverrides.end())
		return base;

	auto cached = _scriptDefCache.find(name);
	if (cached != _scriptDefCache.end())
		return &cached->second;

	CScriptData::ScriptDef def;
	if (base)
		def = *base;
	else
		def.name = name;
	if (retItr != _scriptReturnOverrides.end())
		def.returnTypes = retItr->second;
	if (argItr != _scriptArgOverrides.end())
	{
		const auto& groups = argItr->second;
		if (def.args.size() < groups.size())
			def.args.resize(groups.size());
		for (size_t i = 0; i < groups.size(); i++)
			def.args[i].overrideTypes = groups[i];
	}
	return &(_scriptDefCache[name] = def);
}

void CScriptParser::_applySubEntryTypes(const std::wstring& label)
{
	if (_prePassMode)
		return;
	auto itr = _subEntryTypes.find(label);
	if (itr == _subEntryTypes.end())
		return;
	for (const auto& v : itr->second)
		(*_pVariables)[v.first] = v.second;
}

bool CScriptParser::_runExpressionList(const ParseExpression* expression, bool topLevel, const ParseExpression* previousExpr, bool isInCondition)
{
	auto& list = expression->list();

	bool addEndBlock = false;
	bool crossLineBracelessIf = false; // true when we already popped the If entry — don't pop again
	if (previousExpr && previousExpr->condition() && !previousExpr->condition()->isBlock())
		addEndBlock = true;
	if (previousExpr && !previousExpr->condition() && !previousExpr->list().empty() && previousExpr->list().front()->type() == ParseType::Function) {
		const ParseFunction* fn = dynamic_cast<const ParseFunction*>(previousExpr->list().front());
		if (fn->condition() && !fn->condition()->isBlock())
			addEndBlock = true;
	}
	if (_pendingArrayCond && topLevel && expression != _pendingArrayExpr)
		_pendingArrayCond = nullptr;   // the statement after the array condition was not a brace: it had no block
	// Cross-line braceless if: when previousExpr is null (new parseLine call) but
	// the top conditionStack entry is a braceless If, the CURRENT expression is the
	// single-statement body of that if.  Pop the stale If entry NOW (before any
	// function call like 'continue' checks _conditionStack for a While), and set
	// addEndBlock so the EndBlock is emitted AFTER the body statement below.
	// crossLineBracelessIf=true tells the addEndBlock paths below NOT to pop again.
	// ... unless this expression is only a part of the statement's condition (a nested expression, not top level),
	// e.g. the temp variable calculation of a complex "if (a && b)" runs after the entry was pushed: it is not the body.
	if (!addEndBlock && !previousExpr && !_conditionStack.empty() &&
		_conditionStack.back().type == ConditionType::If &&
		_conditionStack.back().braceless &&
		topLevel)
	{
		_popCondition(); // pop stale If NOW so continue/break can find the While
		addEndBlock = true;
		crossLineBracelessIf = true;
	}

	// Push the condition stack entry immediately so that any inline functions
	// processed in the first loop below know what condition context they're in.
	size_t functionCount = _currentScript->functionCount();
	bool isCurrentCondition = false;
	if (!_prePassMode && expression->condition())
	{
		const ParseCondition* cond = dynamic_cast<const ParseCondition*>(expression->condition());
		Conditions condType = cond->condition();
		bool isWhile = (condType == Conditions::While || condType == Conditions::WhileNot);
		isCurrentCondition = condType != Conditions::None;
		if (isWhile)
		{
			ConditionEntry ceWhile(ConditionType::While, expression);
			ceWhile.condPtr = cond;
			_conditionStack.push_back(ceWhile);
		}
		else if (condType == Conditions::If || condType == Conditions::IfNot ||
			condType == Conditions::SkipIf || condType == Conditions::SkipIfNot)
		{
			ConditionEntry ce(ConditionType::If);
			ce.braceless = !cond->isBlock();
			ce.condPtr = cond;
			_conditionStack.push_back(ce);
		}
		else if (condType == Conditions::ElseIf || condType == Conditions::ElseIfNot)
			{
				ConditionEntry ce2(ConditionType::ElseIf);
				ce2.condPtr = cond;
				_conditionStack.push_back(ce2);
			}
		else if (condType == Conditions::Else)
			{
				ConditionEntry ce2(ConditionType::Else);
				ce2.condPtr = cond;
				_conditionStack.push_back(ce2);
			}
	}
	else if (!_prePassMode && !expression->condition() && !list.empty())
	{
		// The condition may be on the first function in the list rather than directly on
		// the expression (set by parseFunctions when if/else/while precedes a method call
		// like "if (this->method())" or a plain function call like "if (checkVersion())").
		// Push the condition stack entry so EndBlock knows what to pop.
		// The actual command is emitted by _runFunction in the loop below.
		if (list.front()->type() == ParseType::Function)
		{
			const ParseFunction* fn = dynamic_cast<const ParseFunction*>(list.front());
			if (fn->condition())
			{
				const ParseCondition* cond = dynamic_cast<const ParseCondition*>(fn->condition());
				isCurrentCondition = cond->condition() != Conditions::None;
				if (cond->condition() == Conditions::If || cond->condition() == Conditions::IfNot ||
					cond->condition() == Conditions::SkipIf || cond->condition() == Conditions::SkipIfNot)
				{
					ConditionEntry ce(ConditionType::If);
					ce.braceless = !cond->isBlock();
					ce.condPtr = cond;
					_conditionStack.push_back(ce);
				}
				else if (cond->condition() == Conditions::ElseIf || cond->condition() == Conditions::ElseIfNot)
					{
						ConditionEntry ce2(ConditionType::ElseIf);
						ce2.condPtr = cond;
						_conditionStack.push_back(ce2);
					}
				else if (cond->condition() == Conditions::Else)
					{
						ConditionEntry ce2(ConditionType::Else);
						ce2.condPtr = cond;
						_conditionStack.push_back(ce2);
					}
				else if (cond->condition() == Conditions::While || cond->condition() == Conditions::WhileNot)
					{
						// while (func()): the function is the loop condition itself, so there is
						// nothing to re-evaluate at the end (no whileExpression), but the loop must
						// still be on the stack so break/continue find it and its closing brace
						// pops the right entry.
						ConditionEntry ceWhile(ConditionType::While);
						ceWhile.condPtr = cond;
						_conditionStack.push_back(ceWhile);
					}
			}
		}
		else if (list.front()->type() == ParseType::Array)
		{
			// if ($table[$key]) / while ($array[0]): the condition is stored as the assignment of the array read.
			// Whether it has a block is only known when the brace arrives, so the stack entry is pushed there
			// (without it the closing brace pops the enclosing while, and a later 'continue' / 'break' fails).
			const ParseArray* arr = dynamic_cast<const ParseArray*>(list.front());
			if (arr->assignment() && arr->assignment()->type() == ParseType::Condition)
			{
				const ParseCondition* cond = dynamic_cast<const ParseCondition*>(arr->assignment());
				if (cond->condition() != Conditions::None)
				{
					_pendingArrayCond = cond;
					_pendingArrayExpr = expression;
				}
			}
		}
	}


	// first do all the functions
	// For while conditions, collect inc/dec nodes that need re-emitting at continue/end.
	// Post-increment (isPostRun==true): skip in first loop entirely, emit only at continue/end.
	// Pre-increment (isPostRun==false, fn is inc/dec): runs normally in first loop (before while),
	// but ALSO needs re-emitting at continue/end — stored separately.
	if (!_prePassMode && expression->condition())
	{
		const ParseCondition* cond = dynamic_cast<const ParseCondition*>(expression->condition());
		Conditions condType = cond->condition();
		if ((condType == Conditions::While || condType == Conditions::WhileNot) &&
			!_conditionStack.empty() && _conditionStack.back().type == ConditionType::While)
		{
			for (auto itr = list.begin(); itr != list.end(); itr++)
			{
				if ((*itr)->type() == ParseType::Function)
				{
					const ParseFunction* fn = dynamic_cast<const ParseFunction*>(*itr);
					if (fn->isPostRun() ||
						fn->function() == L"inc" || fn->function() == L"dec")
					{
						_conditionStack.back().whilePostRunNodes.push_back(fn);
					}
				}
			}
		}
	}

	const BaseParse* previous = NULL;
	for (auto itr = list.begin(); itr != list.end(); itr++)
	{
		const BaseParse* parse = *itr;

		// Skip post-run nodes (post-increment) that have been stored for deferred
		// emission — they must not run here at all.
		// Pre-increment nodes ARE allowed to run here (they go before the while),
		// but are also stored in whilePostRunNodes for re-emission at continue/end.
		if (!_conditionStack.empty() && _conditionStack.back().type == ConditionType::While)
		{
			if (parse->type() == ParseType::Function)
			{
				const ParseFunction* fn = dynamic_cast<const ParseFunction*>(parse);
				if (fn->isPostRun()) // only skip post-run, not pre-increment
				{
					previous = parse;
					continue;
				}
			}
		}


		if (parse->type() == ParseType::Macro)
		{
			const ParseMacro* macroNode = dynamic_cast<const ParseMacro*>(parse);
			if (!macroNode->items().empty())
			{
				if (!_runDataList(macroNode->items(), topLevel))
					return false;
			}
			// Do NOT return here — continue processing remaining items in the list.
		}
		else if (parse->type() == ParseType::Expression)
		{
			if (!_runExpressionList(dynamic_cast<const ParseExpression*>(parse), false, previousExpr, isInCondition))
				return false;
		}
		else if (parse->type() == ParseType::Brackets)
		{
			if (!_runDataList(dynamic_cast<const ParseBrackets*>(parse)->constList(), false))
				return false;
		}
		else
		{
			InlineState state = expression->size() > 1 || !topLevel ? InlineState::Inline : InlineState::Normal;
			// check for condition inline
			if (isInCondition || isCurrentCondition || (expression->condition() && expression->condition()->condition() != Conditions::None))
				state = state == InlineState::Inline ? InlineState::InlineCondition : InlineState::Condition;

			if (!_runParse(*itr, previous, expression->condition(), false, state))
				return false;
		}
		previous = *itr;
	}

	// only do the expression if it has more than just the function call
	bool anyExpression = false;
	for (auto itr = list.begin(); itr != list.end(); itr++)
	{
		if ((*itr)->type() == ParseType::Function || (*itr)->type() == ParseType::Array || (*itr)->type() == ParseType::Property)
			continue;
		else if ((*itr)->type() == ParseType::Symbol)
		{
			const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(*itr);
			if (sym->symbol() == SymbolType::StartBlock || sym->symbol() == SymbolType::EndBlock)
				continue;
		}

		anyExpression = true;
		break;
	}

	if (!anyExpression && !expression->assignment() && !expression->condition())
	{
		const ParseCondition* prevCond = nullptr;

		if (previousExpr && previousExpr->condition() && !previousExpr->condition()->isBlock())
			prevCond = dynamic_cast<const ParseCondition*>(previousExpr->condition());
		else if (previousExpr && !previousExpr->condition() && !previousExpr->list().empty() && previousExpr->list().front()->type() == ParseType::Function)
		{
			const ParseFunction* fn = dynamic_cast<const ParseFunction*>(previousExpr->list().front());
			if (fn->condition() && !fn->condition()->isBlock())
				prevCond = fn->condition();
		}

		if (prevCond)
		{
			Conditions prevType = prevCond->condition();
			bool prevIsWhile = (prevType == Conditions::While || prevType == Conditions::WhileNot);
			bool prevIsIf = (prevType == Conditions::If || prevType == Conditions::IfNot ||
			                 prevType == Conditions::SkipIf || prevType == Conditions::SkipIfNot);

			// Safety check: if prevCond is not found anywhere in the conditionStack,
			// it's stale — from a braceless if body that already closed and was popped.
			// Popping with a stale prevCond corrupts the stack, causing cascade errors.
			// NOTE: we check the whole stack (not just top) so that legitimate nested
			// conditions (inner if already popped, outer if still open) are not blocked.
			bool shouldPop = !_conditionStack.empty();
			if (shouldPop && prevCond != nullptr)
			{
				bool prevCondInStack = false;
				for (const auto& ce : _conditionStack)
				{
					if (ce.condPtr == prevCond)
					{
						prevCondInStack = true;
						break;
					}
				}
				if (!prevCondInStack)
				{
					// prevCond was already popped — it's stale. Skip the pop.
					shouldPop = false;
					addEndBlock = false;
				}
			}
			// Also guard: stale If prevCond vs a While at stack top (condPtr may be null
			// for older While entries that pre-date the condPtr field being set).
			if (shouldPop && prevIsIf && _conditionStack.back().type == ConditionType::While
			    && _conditionStack.back().condPtr == nullptr)
			{
				shouldPop = false;
				addEndBlock = false;
			}

			if (shouldPop)
			{
				// For single-line while, explicitly add the end block so the parser
				// controls placement — finalise would insert it too late (after post-run).
				// addEndBlock calls flushPostRun() before the endCommand, so $i++ lands inside.
				if (prevIsWhile)
					_emitWhileReEval();

				_popCondition();
				bool anyWhile = false;
				for (auto& e : _conditionStack)
					if (e.type == ConditionType::While) { anyWhile = true; break; }
				if (!anyWhile)
					_whileGeneratedVariables = 0;

				if (prevIsWhile)
					_currentScript->addEndBlock(true);
				else if (prevType == Conditions::ElseIf || prevType == Conditions::Else || prevType == Conditions::ElseIfNot)
					_currentScript->addEndBlock(true);
				else if (addEndBlock)
				{
					size_t diff = _currentScript->functionCount() - functionCount;
					if (diff > 1)
						_currentScript->addEndBlock(true);
				}
			}

		}
		else if (addEndBlock)
		{
			// Cross-line braceless if body: conditionStack entry already popped above.
			// Emit the EndBlock now, after the body statement (e.g. continue/break).
			if (!_prePassMode)
				_currentScript->addEndBlock(true);
		}
		return true;
	}

	bool failed = false;

	// assign the expression variable
	// first search for any comparision operators
	if (expression->isComparison())
		const_cast<ParseExpression*>(expression)->setDataType(DataTypes::Number);
	else if (expression->list().size() == 1 && (expression->list().front()->type() == ParseType::Variable || expression->list().front()->type() == ParseType::Constant) && expression->assignment())
	{
		auto dt = _getActualDataTypes(expression->list().front());
		if (!dt.empty())
			const_cast<ParseExpression*>(expression)->setDataType(*dt.begin());
	}
	else if (expression->list().size() == 1 &&
		(expression->list().front()->type() == ParseType::Function ||
			expression->list().front()->type() == ParseType::Property))
	{
		// Single function/property call — use its actual return datatype directly
		// rather than the number/string heuristic, which would clobber the
		// precise type (e.g. DATATYPE_SECTOR) already stored by _doGlobalFunction.
		auto dt = _getActualDataTypes(expression->list().front());
		if (!dt.empty() && dt.find(DataTypes::Unknown) == dt.end())
			const_cast<ParseExpression*>(expression)->setDataType(*dt.begin());
		else
			const_cast<ParseExpression*>(expression)->setDataType(DataTypes::Unknown);
	}
	else
	{

		// check each data type, if everything is a number, the return will be a number too, otherwise, its always a string
		bool isNumber = true;
		for (auto itr = expression->list().begin(); itr != expression->list().end(); itr++)
		{
			// we cant determine the return value from an array
			if ((*itr)->type() == ParseType::Array)
				continue;
			auto dts = _getActualDataTypes(*itr);
			// unknown data type
			if (dts.empty() || (dts.size() == 1 && dts.find(DataTypes::Unknown) != dts.end()))
				continue;
			// ignore any operators
			if (dts.find(DataTypes::Operator) != dts.end())
				continue;
			// a value that may also be null or of unknown type (a script that returns null on one path and a value
			// read from an array on another) says nothing against the expression being numeric: judge only the rest
			if (dts.find(DataTypes::Null) != dts.end() || dts.find(DataTypes::Unknown) != dts.end())
			{
				dts.erase(DataTypes::Null);
				dts.erase(DataTypes::Unknown);
				if (dts.empty() || dts.find(DataTypes::Number) != dts.end())
					continue;
			}
			// check for only a number
			if (dts.size() == 1 && dts.find(DataTypes::Number) != dts.end())
				continue;
			// a value that can be a number (a command that returns a ware or a number, for example) is not
			// reported as non-numeric: it is only a string when something else in the expression is one
			if (dts.find(DataTypes::Number) != dts.end())
				continue;

			isNumber = false;
			break;
		}

		const_cast<ParseExpression*>(expression)->setDataType(isNumber ? DataTypes::Number : DataTypes::String);
	}

	const ParseVariable* retVar = expression->returnValue();
	if (retVar)
	{
		// an assignment inside an if / loop (or anywhere in a sub, whose types are gathered in the pre-pass) may not be the last one: the variable can still hold what it held before, so the
		// new types are added to the old ones; outside a block (or when nothing is known yet) they replace them
		auto assignTypes = [&](const std::unordered_set<DataTypes>& nt) {
			auto prev = _pVariables->find(retVar->name());
			if ((!_conditionStack.empty() || (_prePassMode && _pVariables != &_variables)) && prev != _pVariables->end() && !prev->second.empty() && !nt.empty() &&
				nt.find(DataTypes::Unknown) == nt.end())
			{
				std::unordered_set<DataTypes> merged = prev->second;
				merged.insert(nt.begin(), nt.end());
				(*_pVariables)[retVar->name()] = merged;
			}
			else
				(*_pVariables)[retVar->name()] = nt;
		};
		// "$x = null": the variable is of datatype Null (not the String the expression
		// resolves to). Null is accepted for any argument datatype.
		if (expression->list().size() == 1 && expression->list().front()->type() == ParseType::Null)
		{
			std::unordered_set<DataTypes> nullType;
			nullType.insert(DataTypes::Null);
			// "$x = null" inside an if / loop may not run: the variable can still be what it was before, so the
			// types are added to, not replaced (after the block the variable is an object or null)
			auto prev = _pVariables->find(retVar->name());
			if (!_conditionStack.empty() && prev != _pVariables->end() && !prev->second.empty() &&
				prev->second.find(DataTypes::Unknown) == prev->second.end())
			{
				std::unordered_set<DataTypes> merged = prev->second;
				merged.insert(DataTypes::Null);
				(*_pVariables)[retVar->name()] = merged;
			}
			else
				(*_pVariables)[retVar->name()] = nullType;
		}
		else if (expression->list().size() == 1 && (expression->list().front()->type() == ParseType::Variable || expression->list().front()->type() == ParseType::Constant) && expression->assignment())
			assignTypes(_getActualDataTypes(expression->list().front()));
		else if (expression->list().size() == 1 &&
			(expression->list().front()->type() == ParseType::Function ||
				expression->list().front()->type() == ParseType::Property))
		{
			// For a single function/property, the type was already stored precisely
			// by _doGlobalFunction/_runProperty. Use that rather than the coarser
			// expression->dataType() which resolves everything to Number or String.
			auto dt = _getActualDataTypes(expression->list().front());
			if (!dt.empty() && dt.find(DataTypes::Unknown) == dt.end())
				assignTypes(dt);
			else
			{
				std::unordered_set<DataTypes> fallback;
				fallback.insert(expression->dataType());
				assignTypes(fallback);
			}
		}
		else
		{
			std::unordered_set<DataTypes> dt;
			dt.insert(expression->dataType());
			assignTypes(dt);
		}
	}

	// check for warnings with the expression
	// only some operators are allowed in non number epxressions
	if (expression->dataType() != DataTypes::Number)
	{
		for (auto itr = expression->list().begin(); itr != expression->list().end(); itr++)
		{
			if ((*itr)->type() == ParseType::Operator && dynamic_cast<const ParseOperator*>(*itr)->isNumericOperator())
			{
				auto& warning = _addWarning(ParseWarnings::InvalidExpressionOperator, *itr);
				warning.data.push_back((*itr)->data());
				break;
			}
		}
	}

	// now create the actual expression
	if (_prePassMode)
		return true;

	if (expression->assignment())
	{
		if (isInCondition)
			_currentScript->insertNewExpression(expression->assignment());
		else
			_currentScript->addNewExpression(expression->assignment());
	}
	else if (expression->condition())
	{
		const ParseCondition* cond = dynamic_cast<const ParseCondition*>(expression->condition());
		Conditions condType = cond->condition();
		bool isWhile = (condType == Conditions::While || condType == Conditions::WhileNot);

		_currentScript->addNewExpression(cond);

		// After addNewExpression, the while command is the last function added.
		// Any pending end-block was flushed first by addNewExpression, so we must
		// capture the count AFTER the call — the while command itself is at [count-1].
		// postRunStart is count (one past the while command); functions added between
		// here and the end of expression items are the flushed post-run entries.
		if (isWhile && !_conditionStack.empty() &&
			_conditionStack.back().type == ConditionType::While)
		{
			size_t postRunStart = _currentScript->functionCount(); // one past the while cmd
			// Run expression items first so any post-run flush happens
			for (auto itr = expression->list().begin(); itr != expression->list().end(); itr++)
				_addExpressionItem(*itr);
			size_t funcCountAfter = _currentScript->functionCount();
			if (postRunStart < funcCountAfter)
			{
				_conditionStack.back().whilePostRunStart = postRunStart;
				_conditionStack.back().whilePostRunCount = funcCountAfter - postRunStart;
			}
		}

		// Run expression items (already run above for while loops that need post-run tracking)
		if (!(isWhile && !_conditionStack.empty() && _conditionStack.back().type == ConditionType::While))
		{
			for (auto itr = expression->list().begin(); itr != expression->list().end(); itr++)
				_addExpressionItem(*itr);
		}

		if (addEndBlock && !crossLineBracelessIf)
		{
			// Single-line condition — pop immediately, no StartBlock/EndBlock will fire
			if (!_conditionStack.empty())
			{
				_popCondition();
				bool anyWhile = false;
				for (auto& e : _conditionStack)
					if (e.type == ConditionType::While) { anyWhile = true; break; }
				if (!anyWhile)
					_whileGeneratedVariables = 0;
			}
			_currentScript->addEndBlock(true);
		}
		else if (previousExpr && previousExpr->condition() && !previousExpr->condition()->isBlock())
		{
			if (!_conditionStack.empty())
			{
				_popCondition();
				bool anyWhile = false;
				for (auto& e : _conditionStack)
					if (e.type == ConditionType::While) { anyWhile = true; break; }
				if (!anyWhile)
					_whileGeneratedVariables = 0;
			}
		}

		return true;
	}
	// not a top level, so we can assign a generated variable
	else if (!topLevel)
		return true;
	else if (expression->list().front()->type() == ParseType::Function && dynamic_cast<const ParseFunction*>(expression->list().front())->returnVariable())
		_currentScript->addNewExpression(dynamic_cast<const ParseFunction*>(expression->list().front())->returnVariable());
	else if (expression->list().front()->type() == ParseType::Array)
	{
		failed = true;
		const ParseArray* arr = dynamic_cast<const ParseArray*>(expression->list().front());
		if (arr->assignment())
		{
			if (arr->assignment()->type() == ParseType::Variable)
			{
				_currentScript->addNewExpression(dynamic_cast<const ParseVariable*>(arr->assignment()));
				failed = false;
			}
		}
	}
	else
	{
		_addError(ParseErrors::MissingAssignment, expression);
		failed = true;
	}

	if (failed)
		return false;

	for (auto itr = expression->list().begin(); itr != expression->list().end(); itr++)
		_addExpressionItem(*itr);

	if (addEndBlock && !crossLineBracelessIf)
	{
		if (!_conditionStack.empty())
		{
			// If this is a single-line while body, emit the re-eval before the end block.
			if (_conditionStack.back().type == ConditionType::While)
				_emitWhileReEval();

			_popCondition();
			bool anyWhile = false;
			for (auto& e : _conditionStack)
				if (e.type == ConditionType::While) { anyWhile = true; break; }
			if (!anyWhile)
				_whileGeneratedVariables = 0;
		}
		_currentScript->addEndBlock(true);
	}

	return true;
}

void CScriptParser::_checkWarnings(const std::vector<const BaseParse*>& list)
{
	for (auto itr = list.begin(); itr != list.end(); itr++)
	{
		if ((*itr)->type() == ParseType::Brackets)
			_checkWarnings(dynamic_cast<const ParseBrackets*>(*itr)->constList());
		else if ((*itr)->type() == ParseType::Expression)
			_checkWarnings(dynamic_cast<const ParseExpression*>(*itr)->list());
		else if ((*itr)->type() == ParseType::Function)
		{
			const ParseFunction* func = dynamic_cast<const ParseFunction*>(*itr);
			if (func->arguments())
			{
				for (unsigned int i = 0; i < func->arguments()->count(); i++)
					_checkWarnings({ func->arguments()->get(i) });
			}
		}
		else if ((*itr)->type() == ParseType::Variable)
		{
			// Skip assignment targets — $var = ... — the variable is being defined here,
			// not read, so an uninitialised warning is not appropriate
			auto next = std::next(itr);
			if (next != list.end() && (*next)->type() == ParseType::Symbol)
			{
				const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(*next);
				if (sym->symbol() == SymbolType::Assignment)
					continue;
			}

			const ParseVariable* vari = dynamic_cast<const ParseVariable*>(*itr);
			auto dts = vari->currentDataTypes();
			if (dts.empty()) dts = (*_pVariables)[vari->name()];
			if (dts.empty())
			{
				Warnings& warn = _addWarning(ParseWarnings::NullVariable, vari);
				warn.data.push_back(_displayVarName(vari->data()));
			}
		}
	}
}

bool CScriptParser::_runParse(const BaseParse* parse, const BaseParse* previous, const ParseCondition* condition, bool topLevel, InlineState inlineState)
{
	if (parse->type() == ParseType::Function)
	{
		ParseFunction* function = const_cast<ParseFunction*>(dynamic_cast<const ParseFunction*>(parse));
		if (!_runFunction(function, inlineState))
			return false;
	}
	else if (parse->type() == ParseType::Property)
	{
		ParseProperty* prop = const_cast<ParseProperty*>(dynamic_cast<const ParseProperty*>(parse));
		if (!_runProperty(prop, inlineState, false))
			return false;
	}
	else if (parse->type() == ParseType::Array)
	{
		ParseArray* arr = const_cast<ParseArray*>(dynamic_cast<const ParseArray*>(parse));
		if (!_runArrayFunction(arr, inlineState, false))
			return false;
	}
	else if (parse->type() == ParseType::Symbol)
	{
		const ParseSymbol* symb = dynamic_cast<const ParseSymbol*>(parse);
		if (symb->symbol() == SymbolType::StartBlock)
		{
			// the brace opens the block of the condition on top of the stack, which was pushed as braceless
			// because its block flag was not known yet (the condition of an array read: if ($table[$key]))
			if (!_prePassMode && _pendingArrayCond)
			{
				const Conditions ct = _pendingArrayCond->condition();
				ConditionEntry ce(ConditionType::If);
				if (ct == Conditions::ElseIf || ct == Conditions::ElseIfNot) ce = ConditionEntry(ConditionType::ElseIf);
				else if (ct == Conditions::While || ct == Conditions::WhileNot) ce = ConditionEntry(ConditionType::While);
				ce.braceless = false;
				ce.condPtr = _pendingArrayCond;
				_conditionStack.push_back(ce);
				_pendingArrayCond = nullptr;
				_pendingArrayExpr = nullptr;
			}
			if (_prePassMode)
				_prePassDepth++;

			if (previous && previous->type() == ParseType::Function)
			{
				const ParseFunction* func = dynamic_cast<const ParseFunction*>(previous);
				if (func->condition() && !func->condition()->isBlock())
				{
					const ParseCondition* cond = dynamic_cast<const ParseCondition*>(func->condition());
					const_cast<ParseCondition*>(cond)->setBlock(true);
				}
				else
				{
					// Function has no condition — check if it created a runExpr that carries one
					// (e.g. inc/dec where RetVarType::Return doesn't match the condition)
					auto it = _createdExpressions.find(previous);
					if (it != _createdExpressions.end())
					{
						const ParseExpression* createdExpr = it->second;
						if (createdExpr->condition() && !createdExpr->condition()->isBlock())
							const_cast<ParseCondition*>(createdExpr->condition())->setBlock(true);
					}
				}
			}
			else if (previous && previous->type() == ParseType::Expression)
			{
				const ParseExpression* expr = dynamic_cast<const ParseExpression*>(previous);
				if (expr->condition() && !expr->condition()->isBlock())
				{
					const ParseCondition* cond = dynamic_cast<const ParseCondition*>(expr->condition());
					const_cast<ParseCondition*>(cond)->setBlock(true);
				}
				else if (!expr->condition())
				{
					// Expression with no condition — the { belongs to a prior condition
					// (e.g. from a different parseLine call). Fall through to forceLastConditionBlock.
					if (_currentScript)
						_currentScript->forceLastConditionBlock();
				}
			}
			else if (previous && previous->type() == ParseType::Array)
			{
				const ParseArray* arr = dynamic_cast<const ParseArray*>(previous);
				if (arr->assignment() && arr->assignment()->type() == ParseType::Condition && !dynamic_cast<const ParseCondition*>(arr->assignment())->isBlock())
				{
					const ParseCondition* cond = dynamic_cast<const ParseCondition*>(arr->assignment());
					const_cast<ParseCondition*>(cond)->setBlock(true);
				}
			}
			else
			{
				if (condition && !condition->isBlock())
				{
					const_cast<ParseCondition*>(condition)->setBlock(true);
				}
				else if (!condition && _currentScript)
				{
					// { encountered with no previous/condition — if-expression was finalized
					// on a prior line.  Force-mark the last open condition in _functions.
					_currentScript->forceLastConditionBlock();
				}
			}
		}
		else if (symb->symbol() == SymbolType::EndBlock)
		{
			if (!_prePassMode)
			{
				// Before closing the block, check if the top of the condition stack
				// is a while — if so, emit the re-eval before the end command.
				if (!_conditionStack.empty() && _conditionStack.back().type == ConditionType::While)
					_emitWhileReEval();

				if (!_currentScript->addEndBlock(false))
				{
					ParseFail* fail = new ParseFail(parse, ParseErrors::MissingStartBrace);
					_errors.push_back(fail);
					return false;
				}

				// Pop the condition that this block closed
				if (!_conditionStack.empty())
				{
					_popCondition();
					// Reset the while counter only when no while blocks remain on the stack
					{
						bool anyWhile = false;
						for (auto& e : _conditionStack)
							if (e.type == ConditionType::While) { anyWhile = true; break; }
						if (!anyWhile)
							_whileGeneratedVariables = 0;
					}
				}
			}
			if (_prePassMode && _prePassDepth > 0)
				_prePassDepth--;
		}
	}
	else if (parse->type() == ParseType::Expression)
	{
		if (!_runExpressionList(dynamic_cast<const ParseExpression*>(parse), topLevel, nullptr, _isCondition(inlineState)))
			return false;
	}
	else if (parse->type() == ParseType::Brackets)
	{
		if (!_runDataList(dynamic_cast<const ParseBrackets*>(parse)->constList(), topLevel))
			return false;
	}

	return true;
}

bool CScriptParser::_runDataList(const std::vector<const BaseParse*>& list, bool topLevel)
{
	const BaseParse* previous = NULL;
	for (auto itr = list.begin(); itr != list.end(); itr++)
	{
		const BaseParse* parse = *itr;
		if (parse->type() == ParseType::Expression)
		{
			if (!_runExpressionList(dynamic_cast<const ParseExpression*>(parse), topLevel, dynamic_cast<const ParseExpression*>(previous), false))
				return false;
		}
		else if (parse->type() == ParseType::Brackets)
		{
			if (!_runDataList(dynamic_cast<const ParseBrackets*>(parse)->constList(), topLevel))
				return false;
		}
		else if (parse->type() == ParseType::Function)
		{
			// Direct function nodes in the list — from array increment desugaring
			ParseFunction* func = const_cast<ParseFunction*>(
				dynamic_cast<const ParseFunction*>(parse));
			if (!_runFunction(func, InlineState::Normal))
				return false;
		}
		else if (parse->type() == ParseType::Macro)
		{
			// Macro node encountered during deferred execution (e.g. a nested foreach
			// appearing inside the body of an outer foreach).  We must call _expandMacro
			// to properly emit the while-loop header, push a ConditionEntry, run the
			// body, and emit the closing end — NOT just run macroNode->items() directly
			// (which were captured during the parse phase and would double-emit content).
			const ParseMacro* macroNode = dynamic_cast<const ParseMacro*>(parse);
			if (!_expandMacro(macroNode->macro(), macroNode->args(),
				macroNode->argNodes(), {}, macroNode->macroLinePos(), macroNode->line(), macroNode, true))
				return false;
		}
		else
		{
			if (!_runParse(*itr, previous, NULL, topLevel, !topLevel ? InlineState::Inline : InlineState::Normal))
				return false;
		}

		previous = *itr;
	}

	return true;
}

bool CScriptParser::_setArguments(const ParseArguments* arguments)
{
	if (arguments->count() != 3)
	{
		ParseFail* fail = new ParseFail(arguments, ParseErrors::InvalidArgumentCount);
		fail->addData(std::to_wstring(arguments->count()));
		fail->addData(std::to_wstring(3));
		_errors.push_back(fail);
		return false;
	}

	const ParDefData* pardef = NULL;
	if (arguments->get(2)->type() == ParseType::Constant)
	{
		const ParseConstant* c = static_cast<const ParseConstant*>(arguments->get(2));
		if (c->dataType() == DataTypes::ParDef)
			pardef = _data->getParDefData(static_cast<ParDef>(c->id()));
		else
		{
			_errorArgumentDatatype(arguments, 2, DataTypes::ParDef);
			return false;
		}
	}
	else
	{
		_errorArgumentDatatype(arguments, 2, DataTypes::ParDef);
		return false;
	}

	std::wstring var;
	if (arguments->get(0)->type() == ParseType::Variable)
	{
		const ParseVariable* v = static_cast<const ParseVariable*>(arguments->get(0));
		var = v->name();
	}
	else
	{
		_errorArgumentDatatype(arguments, 0, DataTypes::Variable);
		return false;
	}
	std::wstring desc;
	if (arguments->get(1)->type() == ParseType::String)
	{
		const ParseString* s = static_cast<const ParseString*>(arguments->get(1));
		desc = s->stringData();
	}
	else
	{
		_errorArgumentDatatype(arguments, 1, DataTypes::String);
		return false;
	}

	(*_pVariables)[var] = pardef->datatypes;
	if ((*_pVariables)[var].empty())
		(*_pVariables)[var].insert(DataTypes::Unknown);
	_currentScript->addArgument(var, desc, pardef->id, pardef->name);

	return true;
}

bool CScriptParser::_setDescription(const ParseArguments* arguments)
{
	if (arguments->count() != 1)
	{
		ParseFail* fail = new ParseFail(arguments, ParseErrors::InvalidArgumentCount);
		fail->addData(std::to_wstring(arguments->count()));
		fail->addData(std::to_wstring(1));
		_errors.push_back(fail);
		return false;
	}

	std::wstring desc;
	if (arguments->get(0)->type() == ParseType::String)
	{
		const ParseString* s = static_cast<const ParseString*>(arguments->get(0));
		desc = s->stringData();
	}
	else
	{
		_errorArgumentDatatype(arguments, 0, DataTypes::String);
		return false;
	}

	_currentScript->setDescription(desc);
	return true;
}

bool CScriptParser::_setVersion(const ParseArguments* arguments)
{
	if (arguments->count() != 1)
	{
		ParseFail* fail = new ParseFail(arguments, ParseErrors::InvalidArgumentCount);
		fail->addData(std::to_wstring(arguments->count()));
		fail->addData(std::to_wstring(1));
		_errors.push_back(fail);
		return false;
	}

	int version = 0;
	if (arguments->get(0)->type() == ParseType::Integer)
	{
		const ParseInteger* s = dynamic_cast<const ParseInteger*>(arguments->get(0));
		version = s->value();
	}
	else
	{
		_errorArgumentDatatype(arguments, 0, DataTypes::Number);
		return false;
	}

	_currentScript->setVersion(version);
	return true;
}

bool CScriptParser::_setCommand(const ParseArguments* arguments)
{
	if (arguments->count() != 1)
	{
		ParseFail* fail = new ParseFail(arguments, ParseErrors::InvalidArgumentCount);
		fail->addData(std::to_wstring(arguments->count()));
		fail->addData(std::to_wstring(1));
		_errors.push_back(fail);
		return false;
	}

	const ParseConstant* constant = NULL;
	if (arguments->get(0)->type() == ParseType::Constant)
	{
		constant = static_cast<const ParseConstant*>(arguments->get(0));
		if (constant->dataType() == DataTypes::ObjectCommand)
		{
			_currentScript->setCommand(constant->id());
			return true;
		}
	}
	else if (arguments->get(0)->type() == ParseType::Integer)
	{
		const ParseInteger* integer = dynamic_cast<const ParseInteger*>(arguments->get(0));
		_currentScript->setCommand(integer->value());
		return true;
	}

	if (constant)
		_errorArgumentDatatype(arguments, 0, DataTypes::ParDef);
	else
		_errorArgumentDatatype(arguments, 0, DataTypes::ObjectCommand);
	return false;
}

bool CScriptParser::_isInline(InlineState state) const
{
	return state == InlineState::Inline || state == InlineState::InlineCondition;
}
bool CScriptParser::_isCondition(InlineState state) const
{
	return state == InlineState::Condition || state == InlineState::InlineCondition;
}

DataTypes CScriptParser::_getDataTypeFromParse(const BaseParse* parse) const
{
	switch (parse->type())
	{
	case ParseType::String:
		return DataTypes::String;
	case ParseType::Variable:
		return DataTypes::Variable;
	case ParseType::Integer:
		return DataTypes::Number;
	}

	return parse->dataType();
}

std::wstring CScriptParser::_getPardefFlagString(ParDefFlags flags) const
{
	auto addString = [](std::wstringstream& str, std::wstring s, ParDefFlags flags, ParDefFlags check)
		{
			if ((flags & check) == check)
			{
				if (!str.str().empty())
					str << ", ";
				str << s;
			}
		};

	std::wstringstream str;
	addString(str, L"Constant", flags, ParDefFlags::Constant);
	addString(str, L"Variable", flags, ParDefFlags::Variable);
	addString(str, L"Integer", flags, ParDefFlags::Integer);
	addString(str, L"String", flags, ParDefFlags::String);
	addString(str, L"Object", flags, ParDefFlags::Object);

	return str.str();
}

bool CScriptParser::_isDataTypeForObject(DataTypes dt) const
{
	if ((static_cast<int>(dt) & _SCRIPT_DATATYPE_FLAG_OBJ))
		return true;

	switch (dt)
	{
	case DataTypes::Dealer:
	case DataTypes::Merchant:
		return true;
	}
	return false;
}

DataTypes CScriptParser::_getActualDataType(const BaseParse* parse) const
{
	DataTypes dt = parse->dataType();
	if (parse->type() == ParseType::Variable)
	{
		const ParseVariable* var = dynamic_cast<const ParseVariable*>(parse);
		auto findItr = _variables.find(var->name());
		if (findItr != _variables.end() && !findItr->second.empty())
			dt = *findItr->second.begin();
		else
			dt = var->currentDataType();
	}
	else if (parse->type() == ParseType::Constant)
	{
		const ParseConstant* constant = dynamic_cast<const ParseConstant*>(parse);
		dt = constant->subType();
	}
	else
		dt = parse->dataType();

	return dt;
}

std::unordered_set<DataTypes> CScriptParser::_getActualDataTypes(const BaseParse* parse) const
{
	if (parse->type() == ParseType::Variable)
	{
		const ParseVariable* var = dynamic_cast<const ParseVariable*>(parse);
		auto findItr = _variables.find(var->name());
		if (findItr != _variables.end())
			return findItr->second;

		std::unordered_set<DataTypes> dt;
		return dt;
	}
	else if (parse->type() == ParseType::Function)
	{
		const ParseFunction* func = dynamic_cast<const ParseFunction*>(parse);
		if (func->returnVariable())
		{
			auto findItr = _variables.find(func->returnVariable()->name());
			if (findItr != _variables.end())
				return findItr->second;
		}

		std::unordered_set<DataTypes> dt;
		return dt;
	}
	else if (parse->type() == ParseType::Array)
	{
		// the type of an array read is the type of the variable it is read into,
		// not the type of its index
		const ParseArray* arr = dynamic_cast<const ParseArray*>(parse);
		if (arr->assignment() && arr->assignment()->type() == ParseType::Variable)
			return _getActualDataTypes(arr->assignment());

		std::unordered_set<DataTypes> dt;
		dt.insert(DataTypes::Unknown);
		return dt;
	}
	else if (parse->type() == ParseType::Brackets)
	{
		const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(parse);
		auto single = brackets->singleItem();
		if (single)
			return _getActualDataTypes(single);
	}
	else if (parse->type() == ParseType::Expression)
	{
		const ParseExpression* expr = dynamic_cast<const ParseExpression*>(parse);
		if (expr->dataType() == DataTypes::Unknown && expr->returnValue())
			return _getActualDataTypes(expr->returnValue());
	}
	else if (parse->type() == ParseType::Constant)
	{
		const ParseConstant* constant = dynamic_cast<const ParseConstant*>(parse);

		std::unordered_set<DataTypes> dt;
		// Use the subtype — the actual game datatype the constant refers to
		// (e.g. PLAYERSHIP has type=Constant but subtype=DATATYPE_SHIP).
		// Fall back to dataType() only if subtype is Unknown.
		DataTypes resolved = constant->subType();
		if (resolved == DataTypes::Unknown)
			resolved = constant->dataType();
		dt.insert(resolved);
		return dt;
	}

	std::unordered_set<DataTypes> dt;
	dt.insert(parse->dataType());

	return dt;
}

bool CScriptParser::_doesObjectTypeMatch(DataTypes parent, DataTypes child) const
{
	if (parent == child)
		return true;
	if (parent == DataTypes::Object && _isDataTypeForObject(child))
		return true;
	return false;
}

std::wstring CScriptParser::_getDataTypesString(std::unordered_set<DataTypes> datatypes) const
{
	std::wstringstream str;
	for (auto itr = datatypes.begin(); itr != datatypes.end(); itr++)
	{
		if (!str.str().empty())
			str << ", ";
		str << _data->getDataTypeName(*itr);
	}

	return str.str();
}

std::wstring CScriptParser::_makeTempVarName()
{
	// Check if we're currently inside a while block on the condition stack.
	// If so, use a separate while-scoped counter so while temp vars don't
	// get reused by subsequent loop iterations — $VarGenWhile.N stays alive
	// for the whole while loop, whereas $VarGen.N is recycled after 10 uses.
	bool insideWhile = false;
	for (auto itr = _conditionStack.rbegin(); itr != _conditionStack.rend(); ++itr)
	{
		if (itr->type == ConditionType::While)
		{
			insideWhile = true;
			break;
		}
	}

	if (insideWhile)
	{
		_whileGeneratedVariables++;
		return L"$VarGenWhile." + std::to_wstring(_whileGeneratedVariables);
	}
	else
	{
		_generatedVariables++;
		return L"$VarGen." + std::to_wstring(_generatedVariables);
	}
}

ParseVariable* CScriptParser::_generateTempVariable(const BaseParse* source)
{
	std::unordered_set<DataTypes> types;
	types.insert(DataTypes::Unknown);
	ParseVariable* var = new ParseVariable(
		source->line(),
		_makeTempVarName(),
		&types);
	var->setFromParse(source);
	(*_pVariables)[var->name()] = types;
	return var;
}

bool CScriptParser::_isValidDataType(DataTypes from, std::unordered_set<DataTypes> _to) const
{
	if (_to.empty())
		return true;

	for (auto itr = _to.begin(); itr != _to.end(); itr++)
	{
		DataTypes to = *itr;

		if (from == to)
			return true;
		if (from == DataTypes::Object && _isDataTypeForObject(to))
			return true;
		if (to == DataTypes::Object && _isDataTypeForObject(from))
			return true;
		if (from == DataTypes::Unknown || to == DataTypes::Unknown)
			return true;
		if (from == DataTypes::Null)
			return true;
	}
	return false;
}

bool CScriptParser::_isValidDataType(std::unordered_set<DataTypes> _from, std::unordered_set<DataTypes> _to) const
{
	if (_to.empty() || _from.empty())
		return true;

	for (auto fItr = _from.begin(); fItr != _from.end(); fItr++)
	{
		DataTypes from = *fItr;
		for (auto itr = _to.begin(); itr != _to.end(); itr++)
		{
			DataTypes to = *itr;

			if (from == to)
				return true;
			if (to == DataTypes::Unknown)
				return true;
			if (from == DataTypes::Unknown)
				return true;
			if (from == DataTypes::Null)
				return true;
			if (from == DataTypes::Object && _isDataTypeForObject(to))
				return true;
			if (to == DataTypes::Object && _isDataTypeForObject(from))
				return true;
		}
	}
	return false;
}


void CScriptParser::_errorArgumentDatatype(const ParseArguments* arguments, unsigned int i, DataTypes wanted)
{
	ParseFail* fail = new ParseFail(arguments->get(i), ParseErrors::InvalidArgumentDataType);
	fail->addData(_formatString(arguments->get(i)->dataType(), arguments->get(i)->data()));
	fail->addData(std::to_wstring(i));
	DataTypes got = _getDataTypeFromParse(arguments->get(i));
	if (got == DataTypes::Unknown)
		got = DataTypes::Invalid;
	fail->addData(std::to_wstring(static_cast<int>(got)));
	fail->addData(std::to_wstring(static_cast<int>(wanted)));
	_errors.push_back(fail);
}

// ── Function definition parser ────────────────────────────────────────────────
// Pre-scan for a function/sub header, run parseConstants, then handle all function/sub
// definition and body-open/close logic. Called from _parseDataList between _parseNamespaces
// and _parseCompoundAssignment.
// Returns false on error. Returns true with list empty when the line is fully consumed.
// Returns true with list non-empty when remaining tokens are the first body statement.
bool CScriptParser::_parseFunctionDef(std::vector<const BaseParse*>& list)
{
	// ── Pre-scan for a local-scoped user function header ───────────────────────
	// If this batch is "function [returnType] name(...) [{ first-statement...]"
	// (header and the first body statement landed in the same accumulated
	// list — e.g. when "{" was on the function's own line), parseConstants
	// below would mangle the header's own tokens incorrectly AND fail to
	// mangle the first statement's $variables, since _currentUserFunction
	// isn't set until our function-detection block runs (which is AFTER
	// parseConstants). Detect the header here, early, purely to set
	// _currentUserFunction for the duration of this parseConstants call.
	bool prescanSetUserFunction = false;
	if (!list.empty() && list[0]->type() == ParseType::Keyword &&
		dynamic_cast<const ParseKeyword*>(list[0])->keyword() == L"function" &&
		_currentUserFunction.empty())
	{
		size_t scanIdx = 1;
		// Skip return type tokens (pardef/DATATYPE keywords, possibly joined by
		// '|' operators). Advance past any keyword that is NOT immediately followed
		// by a Brackets node — that keyword is either a return type or part of a
		// multi-type return; the keyword whose NEXT token IS a Brackets is the name.
		while (scanIdx < list.size() && list[scanIdx]->type() == ParseType::Keyword)
		{
			if (scanIdx + 1 < list.size() && list[scanIdx + 1]->type() == ParseType::Brackets)
				break; // this keyword is immediately before the brackets — it's the name
			if (scanIdx + 1 < list.size() && list[scanIdx + 1]->type() == ParseType::Operator)
				scanIdx += 2; // skip this keyword + the '|' separator and loop again
			else
				scanIdx++; // skip this return-type keyword and try the next
		}

		if (scanIdx < list.size() && list[scanIdx]->type() == ParseType::Keyword &&
			scanIdx + 1 < list.size() && list[scanIdx + 1]->type() == ParseType::Brackets)
		{
			std::wstring prospectiveName = dynamic_cast<const ParseKeyword*>(list[scanIdx])->keyword();
			if (prospectiveName != L"main")
			{
				_currentUserFunction = prospectiveName;
				prescanSetUserFunction = true;
			}
		}
	}

	// replace the constant
	{
		std::vector<const BaseParse*> originalList(list);
		list.clear();
		if (!parseConstants(originalList, list))
		{
			if (prescanSetUserFunction)
				_currentUserFunction.clear();
			return false;
		}
	}

	// Only clear here if our function-detection block below won't be setting
	// it properly itself (e.g. this batch turned out not to actually be a
	// function header after all, or parsing it failed before reaching that
	// point) — the real, authoritative _currentUserFunction assignment
	// happens inside _parseUserFunctionDefinition; this pre-scan value is
	// only meant to cover the gap during this one parseConstants call.
	if (prescanSetUserFunction)
		_currentUserFunction.clear();

	// ── Function definition / outside-function enforcement ────────────────────
	// By here: brackets are grouped, $variables are ParseVariable, constants resolved.
	if (!list.empty())
	{
		// If the list starts with { and we're waiting for the function body open brace
		if (_inFunctionDef && _functionDefDepth == 0)
		{
			if (list.front()->type() == ParseType::Symbol &&
				dynamic_cast<const ParseSymbol*>(list.front())->symbol() == SymbolType::StartBlock)
			{
				_functionDefDepth = 1;
				// Consume the { and fall through to process any remaining tokens
				delete list.front();
				list.erase(list.begin());
				if (list.empty())
					return true;
				// Fall through — rest of list is first statement in function body
			}
			else
			{
				_addError(ParseErrors::MissingFunctionBodyBrace, list.front());
				return false;
			}
		}

		// If the list starts with { and we're waiting for the sub body open brace
		if (_inSubDef && _subDefDepth == 0)
		{
			if (!list.empty() && list.front()->type() == ParseType::Symbol &&
				dynamic_cast<const ParseSymbol*>(list.front())->symbol() == SymbolType::StartBlock)
			{
				_subDefDepth = 1;
				delete list.front();
				list.erase(list.begin());
				if (list.empty())
					return true;
				// Fall through — rest of list is first statement in sub body
			}
			else if (!list.empty())
			{
				_addError(ParseErrors::MissingSubBodyBrace, list.front());
				return false;
			}
		}

		// function keyword — parse the definition header
		if (list.front()->type() == ParseType::Keyword &&
			dynamic_cast<const ParseKeyword*>(list.front())->keyword() == L"function")
		{
			if (!_parseFunctionKeyword(list))
				return false;
			if (list.empty())
				return true;
			// Otherwise fall through — rest of list is first statement in function body.
		}

		// sub keyword — syntax sugar for "name: ... endsub;". Subs are top-level
		// constructs, siblings of "function main() {...}" — NOT nested inside it.
		if (!list.empty() && list.front()->type() == ParseType::Keyword &&
			dynamic_cast<const ParseKeyword*>(list.front())->keyword() == L"sub")
		{
			if (!_parseSubKeyword(list))
				return false;
			if (list.empty())
				return true;
			// Otherwise fall through — rest of list is first statement in sub body.
		}

		// Outside both a function body and a sub body — only allow { waiting
		// states (handled above), the "function"/"sub" keywords (handled
		// above), and preprocessor directives (handled earlier in parseLine).
		// Anything else here is genuinely misplaced code.
		if (!_inFunctionDef && !_inSubDef)
		{
			// "VARSECTOR function name()": the return type belongs after "function"
			if (list.size() >= 2 && list[1]->type() == ParseType::Keyword &&
				dynamic_cast<const ParseKeyword*>(list[1])->keyword() == L"function" &&
				(list[0]->type() == ParseType::Constant || list[0]->type() == ParseType::Keyword))
			{
				_addError(ParseErrors::ReturnTypeBeforeFunction, list.front());
				return false;
			}
			_addError(ParseErrors::CodeOutsideFunction, list.front());
			return false;
		}

		// Scan the list for { } tokens to track brace depth within the
		// sub/function body. Must run AFTER header detection so _subDefDepth
		// is already set to 1 (body level). Captures depth before updating
		// so the sub-close check can distinguish a nested } from the real one.
		// Skip during macro expansion — macro { } are while/if blocks, not
		// function/sub depth; _expandMacro manages its own depth via its EndBlock
		// handler and the _functionDefDepth/_subDefDepth decrements there.
		int subDepthBeforeScan = _subDefDepth;
		if (_inSubDef && _subDefDepth > 0 && !list.empty() && _macroCallNode == nullptr)
		{
			for (const BaseParse* p : list)
			{
				if (p->type() != ParseType::Symbol)
					continue;
				SymbolType sym = dynamic_cast<const ParseSymbol*>(p)->symbol();
				if (sym == SymbolType::StartBlock)
					_subDefDepth++;
				else if (sym == SymbolType::EndBlock && _subDefDepth > 1)
					_subDefDepth--;
			}
		}

		// Same depth tracking for function main's body
		int funcDepthBeforeScan = _functionDefDepth;
		if (_inFunctionDef && _functionDefDepth > 0 && !list.empty() && _macroCallNode == nullptr)
		{
			for (const BaseParse* p : list)
			{
				if (p->type() != ParseType::Symbol)
					continue;
				SymbolType sym = dynamic_cast<const ParseSymbol*>(p)->symbol();
				if (sym == SymbolType::StartBlock)
					_functionDefDepth++;
				else if (sym == SymbolType::EndBlock && _functionDefDepth > 1)
					_functionDefDepth--;
			}
		}

		// Detect the sub's closing } — replaced with an automatic "endsub;" call.
		// Must be checked before the function-closing check below, since a sub
		// is nested inside the function body and its brace closes first.
		// Use subDepthBeforeScan == 1 — the depth BEFORE the scan updated it —
		// so a lone } that was at depth 1 (the function's own level) is correctly
		// identified even though the scan may have already decremented _subDefDepth.
		// Keep _conditionStack.empty() as an additional guard for non-deferred bodies.
		if (_inSubDef && subDepthBeforeScan == 1 &&
			_macroParseStack.empty() &&
			list.size() == 1 &&
			list.front()->type() == ParseType::Symbol &&
			dynamic_cast<const ParseSymbol*>(list.front())->symbol() == SymbolType::EndBlock &&
			_conditionStack.empty())
		{
			const BaseParse* closingBrace = list.front();
			list.clear();
			_inSubDef = false;
			_subDefDepth = 0;
			_currentUserFunction.clear(); // no-op if this was a plain sub, not a user function

			// Emit the equivalent of a bare "endsub;" call — same construction
			// pattern used elsewhere for special keyword statements with no
			// arguments (see parseFunctions' special-keyword handling).
			const Function* endsubFunc = _data->findGlobalFunction(L"endsub");
			if (endsubFunc)
			{
				ParseFunction* endsubCall = new ParseFunction(closingBrace->line(), L"endsub");
				endsubCall->setFromParse(closingBrace);
				ParseArguments* args = new ParseArguments(closingBrace->line());
				endsubCall->setArguments(args);
				_createdData.push_back(endsubCall);

				if (!_prePassMode && !_mainCompleted)
				{
					// main hasn't closed yet — defer this call so it runs
					// after main's commands, in order with the rest of the sub.
					PendingSubAction action;
					action.statement = { endsubCall };
					_pendingSubActions.push_back(action);
				}
				else if (!_doGlobalFunction(endsubFunc, endsubCall, InlineState::Normal))
				{
					delete closingBrace;
					return false;
				}
			}
			delete closingBrace;
			return true;
		}

		// Detect the function's closing } — it's a lone EndBlock when no
		// while/if blocks are open (_conditionStack is empty) and no sub is open.
		// Skip this check while inside a macro body — the } belongs to an inner
		// block (if/while) inside the macro, not to the function itself.
		if (_inFunctionDef && funcDepthBeforeScan == 1 && !_inSubDef &&
			_macroParseStack.empty() &&
			list.size() == 1 &&
			list.front()->type() == ParseType::Symbol &&
			dynamic_cast<const ParseSymbol*>(list.front())->symbol() == SymbolType::EndBlock &&
			_conditionStack.empty())
		{
			// This } closes the function body
			const BaseParse* closingBrace = list.front();
			list.clear();
			// Only insert the auto-return and run the type check during the real
			// pass — during prepass nothing gets written to _currentScript, so
			// ensureReturn would fire on an empty _functions list and incorrectly
			// insert a return(null) as the very first compiled entry.
			if (!_prePassMode)
			{
				_currentScript->ensureReturn();

				if (_currentScript->ensureReturnWasInserted() &&
					!_functionReturnTypes.empty() &&
					_functionReturnTypes.find(DataTypes::Null) == _functionReturnTypes.end())
				{
					Warnings& warn = _addWarning(ParseWarnings::InvalidDataType, closingBrace);
					warn.data.push_back(L"null");
					warn.data.push_back(L"-1");
					warn.data.push_back(_getDataTypesString({ DataTypes::Null }));
					warn.data.push_back(_getDataTypesString(_functionReturnTypes));
				}
			}

			delete closingBrace;
			_inFunctionDef = false;
			_functionDefDepth = 0;
			_functionDefName.clear();
			_functionReturnTypes.clear();
			// Note: _anyLabelSeen is intentionally NOT reset here — labels/subs
			// are global to the whole script file, not scoped to main alone.

			// main has now fully closed — any sub blocks that appeared earlier
			// in the source file were buffered rather than run immediately, so
			// that main's compiled commands always come first in the output.
			// Replay each action now, in original relative order.
			_mainCompleted = true;
			if (!_prePassMode && !_pendingSubActions.empty())
			{
				for (auto& action : _pendingSubActions)
				{
					if (action.label)
					{
						if (!_currentScript->addLabel(action.label))
						{
							_addError(ParseErrors::DuplicateLabel, action.label);
							return false;
						}
						_applySubEntryTypes(action.label->keyword());
					}
					else if (!action.hintVar.empty())
					{
						(*_pVariables)[action.hintVar] = action.hintTypes;
					}
					else if (action.assignTarget)
					{
						_emitMangledAssignment(action.assignTarget, action.assignValue);
					}
					else
					{
						// the statement was parsed inside a user function; restore that context while it runs
						// so "return" is turned into a return-value assignment + endsub
						std::wstring savedUserFunction = _currentUserFunction;
						_currentUserFunction = action.userFunction;
						bool ranOk = _runDataList(action.statement, true);
						_currentUserFunction = savedUserFunction;
						if (!ranOk)
							return false;
						_currentScript->flushPostRun();
						_checkWarnings(action.statement);
					}
				}
				_pendingSubActions.clear();
				_deferredLabelNames.clear();
			}

			return true;
		}
	}

	return true;
}

// Handle a 'function' keyword at the front of the data list: validate nesting, call
// _parseFunctionDefinition, strip the header tokens, and consume the opening { if present.
// Returns false on error; on success, list contains any remaining items after the header.
bool CScriptParser::_parseFunctionKeyword(std::vector<const BaseParse*>& list)
{
	if (_inFunctionDef)
	{
		_addError(ParseErrors::NestedFunctionDefinition, list.front());
		return false;
	}
	size_t lp = list.front()->linePos();
	if (!_parseFunctionDefinition(list, lp))
		return false;

	// Strip the header tokens: "function" [returnType] name brackets
	while (!list.empty())
	{
		const BaseParse* front = list.front();
		bool isBrackets = (front->type() == ParseType::Brackets);
		delete front;
		list.erase(list.begin());
		if (isBrackets)
			break; // brackets was the last header token
	}

	// Consume the opening { if present
	if (!list.empty() && list.front()->type() == ParseType::Symbol &&
		dynamic_cast<const ParseSymbol*>(list.front())->symbol() == SymbolType::StartBlock)
	{
		delete list.front();
		list.erase(list.begin());
	}

	return true;
}

// Handle a 'sub' keyword at the front of the data list: validate nesting, call
// _parseSubDefinition, strip the header tokens, and consume the opening { if present.
// Returns false on error; on success, list contains any remaining items after the header.
bool CScriptParser::_parseSubKeyword(std::vector<const BaseParse*>& list)
{
	if (_inFunctionDef)
	{
		_addError(ParseErrors::NestedSubDefinition, list.front());
		return false;
	}
	if (_inSubDef)
	{
		_addError(ParseErrors::NestedSubDefinition, list.front());
		return false;
	}
	size_t lp = list.front()->linePos();
	if (!_parseSubDefinition(list, lp))
		return false;

	// Strip the header tokens: "sub" keyword, name token (ownership transferred), brackets
	delete list.front(); // "sub" keyword
	list.erase(list.begin());
	list.erase(list.begin()); // name token — ownership already transferred to _createdData
	if (!list.empty() && list.front()->type() == ParseType::Brackets)
	{
		delete list.front();
		list.erase(list.begin());
	}

	// Consume the opening { if present
	if (!list.empty() && list.front()->type() == ParseType::Symbol &&
		dynamic_cast<const ParseSymbol*>(list.front())->symbol() == SymbolType::StartBlock)
	{
		_subDefDepth = 1;
		delete list.front();
		list.erase(list.begin());
	}

	return true;
}

// Handles: function [ReturnType] name(ParamType $param, ...) [  {  ]
// Returns false on a parse error.
bool CScriptParser::_parseFunctionDefinition(const std::vector<const BaseParse*>& list, size_t linePos)
{
	// list[0] is the "function" keyword — skip it
	size_t idx = 1;

	// Optional return type — after parseConstants runs, DATATYPE_NULL becomes
	// a ParseConstant with dataType()==DataTypes::DataType, and pardef keywords
	// like VARSECTOR become ParseConstant with dataType()==DataTypes::ParDef.
	// "void" stays as ParseKeyword since it's not a registered constant.
	// Multiple types can be combined with '|': DATATYPE_NULL|DATATYPE_SHIP
	std::wstring returnTypeName;
	std::unordered_set<DataTypes> returnDataTypes; // empty = no return type declared (no checking)
	if (idx < list.size())
	{
		bool isReturnType = false;
		DataTypes firstType = DataTypes::Unknown;
		bool firstIsVoid = false;

		if (list[idx]->type() == ParseType::Keyword)
		{
			const ParseKeyword* kw = dynamic_cast<const ParseKeyword*>(list[idx]);
			if (kw->keyword() == L"void")
			{
				returnTypeName = L"void";
				firstType = DataTypes::Null;
				firstIsVoid = true;
				isReturnType = true;
			}
		}
		else if (list[idx]->type() == ParseType::Constant)
		{
			const ParseConstant* c = dynamic_cast<const ParseConstant*>(list[idx]);
			// A DataType constant (e.g. DATATYPE_NULL) used as return type
			if (c->dataType() == DataTypes::DataType)
			{
				returnTypeName = c->data();
				// Only treat as return type if a later token is the function name (keyword)
				// — scan past any |-separated additional types to find it
				size_t scan = idx + 1;
				while (scan + 1 < list.size() &&
					list[scan]->type() == ParseType::Operator &&
					list[scan + 1]->type() == ParseType::Constant)
					scan += 2;
				if (scan < list.size() && list[scan]->type() == ParseType::Keyword)
				{
					isReturnType = true;
					firstType = static_cast<DataTypes>(c->id());
				}
			}
			// A ParDef constant — if a later token (past any |) is the function
			// name, treat as return type
			else if (c->dataType() == DataTypes::ParDef)
			{
				size_t scan = idx + 1;
				while (scan + 1 < list.size() &&
					list[scan]->type() == ParseType::Operator &&
					list[scan + 1]->type() == ParseType::Constant)
					scan += 2;
				if (scan < list.size() && list[scan]->type() == ParseType::Keyword)
				{
					returnTypeName = c->data();
					isReturnType = true;
				}
			}
		}

		if (isReturnType)
		{
			idx++;
			if (!firstIsVoid && firstType != DataTypes::Unknown)
				returnDataTypes.insert(firstType);
			else if (firstIsVoid)
				returnDataTypes.insert(DataTypes::Null);

			// Consume any further |-separated DATATYPE_* constants
			while (idx + 1 < list.size() &&
				list[idx]->type() == ParseType::Operator &&
				list[idx + 1]->type() == ParseType::Constant)
			{
				const ParseConstant* nextC = dynamic_cast<const ParseConstant*>(list[idx + 1]);
				if (nextC->dataType() == DataTypes::DataType || nextC->dataType() == DataTypes::ParDef)
				{
					returnTypeName += L"|" + nextC->data();
					if (nextC->dataType() == DataTypes::DataType)
						returnDataTypes.insert(static_cast<DataTypes>(nextC->id()));
					idx += 2;
				}
				else
					break;
			}
		}
	}

	// Function name
	if (idx >= list.size() || list[idx]->type() != ParseType::Keyword)
	{
		_addError(ParseErrors::MissingFunctionName, list[0]);
		return false;
	}
	const ParseKeyword* nameKw = dynamic_cast<const ParseKeyword*>(list[idx]);
	std::wstring funcName = nameKw->keyword();
	idx++;

	// Non-"main" functions are local-scoped user functions — handled by a
	// separate path since they desugar to label/gosub with mangled variables
	// rather than registering real script arguments.
	if (funcName != L"main")
	{
		// Ensure the name doesn't collide with an existing global function,
		// internal function, or constant — that would cause ambiguity at
		// call sites since the real command would take priority in resolution.
		if (_data->findGlobalFunction(funcName) ||
			_data->findInternalFunction(funcName) != InternalFunctions::Unknown ||
			_data->findConstant(funcName))
		{
			ParseFail* fail = new ParseFail(nameKw, ParseErrors::UserFunctionNameConflict);
			fail->addData(funcName);
			_errors.push_back(fail);
			return false;
		}
		return _parseUserFunctionDefinition(list, idx, funcName, returnDataTypes, linePos);
	}

	// Parameter list — must be brackets
	if (idx >= list.size() || list[idx]->type() != ParseType::Brackets)
	{
		_addError(ParseErrors::MissingFunctionParameterList, list[0]);
		return false;
	}
	const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(list[idx]);
	idx++;

	// Parse parameters: DATATYPE_X $var, DATATYPE_Y $var2, ...
	// Comma-separated pairs in the brackets' constList
	const auto params = brackets->constList();
	std::unordered_set<std::wstring> seenParamNames;
	size_t pi = 0;
	while (pi < params.size())
	{
		// Skip commas
		if (params[pi]->type() == ParseType::Symbol)
		{
			const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(params[pi]);
			if (sym->symbol() == SymbolType::Comma) { pi++; continue; }
		}

		// Expect: pardef constant (VARSECTOR, VARSTRING, etc.) or pardef keyword
		// After parseConstants, pardef names become ParseConstant with dataType()==ParDef
		ParDef pardef = ParDef::Unknown;
		std::wstring paramTypeName;

		if (params[pi]->type() == ParseType::Constant)
		{
			const ParseConstant* c = dynamic_cast<const ParseConstant*>(params[pi]);
			if (c->dataType() == DataTypes::ParDef)
			{
				pardef = static_cast<ParDef>(c->id());
				paramTypeName = c->data();
			}
			else if (c->dataType() == DataTypes::DataType)
			{
				DataTypes dt = static_cast<DataTypes>(c->id());
				const ParDefData* pd = _data->findParDefForDataType(dt);
				if (pd) { pardef = pd->id; paramTypeName = pd->code; }
				else
				{
					ParseFail* fail = new ParseFail(params[pi], ParseErrors::InvalidFunctionParameterType);
					fail->addData(c->data());
					_errors.push_back(fail);
					return false;
				}
			}
			else
			{
				_addError(ParseErrors::InvalidFunctionParameterType, params[pi]);
				return false;
			}
		}
		else if (params[pi]->type() == ParseType::Keyword)
		{
			// Still a keyword — look it up directly
			paramTypeName = dynamic_cast<const ParseKeyword*>(params[pi])->keyword();
			const ParDefData* pd = _data->findParDefData(paramTypeName);
			if (pd)
				pardef = pd->id;
			else
			{
				ParseFail* fail = new ParseFail(params[pi], ParseErrors::InvalidFunctionParameterType);
				fail->addData(paramTypeName);
				_errors.push_back(fail);
				return false;
			}
		}
		else
		{
			_addError(ParseErrors::InvalidFunctionParameterType, params[pi]);
			return false;
		}
		pi++;

		// Optional extra types:  Integer|String $var
		std::wstring firstTypeName = paramTypeName;
		std::vector<ParDef> altPardefs;
		while (pi + 1 < params.size() && params[pi]->type() == ParseType::Operator && params[pi]->data() == L"|")
		{
			const BaseParse* typeNode = params[pi + 1];
			ParDef altPd = ParDef::Unknown;
			std::wstring altName;

			if (typeNode->type() == ParseType::Constant)
			{
				const ParseConstant* ac = dynamic_cast<const ParseConstant*>(typeNode);
				if (ac->dataType() == DataTypes::ParDef)
				{
					altPd = static_cast<ParDef>(ac->id());
					altName = ac->data();
				}
				else if (ac->dataType() == DataTypes::DataType)
				{
					const ParDefData* d = _data->findParDefForDataType(static_cast<DataTypes>(ac->id()));
					if (d) { altPd = d->id; altName = d->code; }
				}
			}
			else if (typeNode->type() == ParseType::Keyword)
			{
				altName = dynamic_cast<const ParseKeyword*>(typeNode)->keyword();
				const ParDefData* d = _data->findParDefData(altName);
				if (d) altPd = d->id;
			}

			if (altPd == ParDef::Unknown)
			{
				ParseFail* fail = new ParseFail(typeNode, ParseErrors::InvalidFunctionParameterType);
				fail->addData(typeNode->data());
				_errors.push_back(fail);
				return false;
			}

			altPardefs.push_back(altPd);
			paramTypeName += L"|" + altName;
			pi += 2;
		}

		// Expect: $variable
		if (pi >= params.size() || params[pi]->type() != ParseType::Variable)
		{
			_addError(ParseErrors::MissingFunctionParameterVariable, params[pi < params.size() ? pi : pi - 1]);
			return false;
		}
		const ParseVariable* paramVar = dynamic_cast<const ParseVariable*>(params[pi]);
		pi++;

		// Optional description:  Type $var "description" — always a string.
		// main() passes it on to the compiled script; other functions only use it as documentation.
		std::wstring paramDesc;
		if (pi < params.size() && params[pi]->type() == ParseType::String)
		{
			paramDesc = dynamic_cast<const ParseString*>(params[pi])->stringData();
			pi++;
		}
		if (pi < params.size())
		{
			bool isComma = params[pi]->type() == ParseType::Symbol &&
				dynamic_cast<const ParseSymbol*>(params[pi])->symbol() == SymbolType::Comma;
			if (!isComma)
			{
				_addError(ParseErrors::InvalidFunctionParameterDescription, params[pi]);
				return false;
			}
		}

		// Check for duplicate parameter names — each must be unique
		if (seenParamNames.find(paramVar->name()) != seenParamNames.end())
		{
			ParseFail* fail = new ParseFail(paramVar, ParseErrors::DuplicateFunctionParameterName);
			fail->addData(paramVar->name());
			_errors.push_back(fail);
			return false;
		}
		seenParamNames.insert(paramVar->name());

		// Register as a script argument. MSCI only supports one type per argument, so with
		// several types the compiled script uses VALUE (or the first type with --multitype first).
		ParDef outPardef = pardef;
		std::wstring outTypeName = firstTypeName;
		if (!altPardefs.empty() && !s_multiTypeUsesFirst)
		{
			const ParDefData* valuePd = _data->findParDefData(L"VALUE");
			outPardef = valuePd ? valuePd->id : static_cast<ParDef>(9);
			outTypeName = L"VALUE";
		}
		if (!_prePassMode) // the pre-pass must not register the arguments a second time
			_currentScript->addArgument(paramVar->name(), paramDesc, outPardef, outTypeName);

		// Register the variable in the parser's own tracking map so it's
		// considered initialised and type-hinted — prevents spurious
		// "variable has not been initialised" warnings for parameters.
		// With several types the variable accepts the union of all of them, and any
		// untyped member makes the whole variable untyped.
		{
			std::unordered_set<DataTypes> paramTypes;
			bool untyped = false;
			auto addTypes = [&](ParDef p)
			{
				const ParDefData* d = _data->getParDefData(p);
				if (!d || d->datatypes.empty())
					untyped = true;
				else
					paramTypes.insert(d->datatypes.begin(), d->datatypes.end());
			};
			addTypes(pardef);
			for (ParDef alt : altPardefs)
				addTypes(alt);

			if (untyped || paramTypes.empty())
				(*_pVariables)[paramVar->name()] = { DataTypes::Unknown }; // known but untyped
			else
				(*_pVariables)[paramVar->name()] = paramTypes;
		}
	}

	// Optional opening brace on the same line
	bool openBraceFound = false;
	if (idx < list.size() && list[idx]->type() == ParseType::Symbol)
	{
		const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(list[idx]);
		if (sym->symbol() == SymbolType::StartBlock)
		{
			openBraceFound = true;
			_inFunctionDef = true;
			_functionDefDepth = 1;
			_functionDefName = funcName;
			_functionReturnTypes = returnDataTypes;
		}
	}

	if (!openBraceFound)
	{
		// No brace yet — flag that we're waiting for it
		_inFunctionDef = true;
		_functionDefDepth = 0;
		_functionDefName = funcName;
		_functionReturnTypes = returnDataTypes;
	}

	return true;
}

// ── User-defined local-scoped function definition parser ───────────────────────
// Handles: function name(ParamType $param, ...) [  {  ]   where name != "main"
// Desugars to: name: ... endsub; with all $variables inside mangled to
// $variable_fn.name so they can never collide with or be visible to other
// functions/subs. Parameters become assignments at each call site rather than
// real script arguments. The function's signature (params + return types) is
// expected to already be known from the prepass scan via _userFunctions.
bool CScriptParser::_parseUserFunctionDefinition(const std::vector<const BaseParse*>& list, size_t idx,
	const std::wstring& funcName, const std::unordered_set<DataTypes>& returnDataTypes, size_t linePos)
{
	if (_inFunctionDef || _inSubDef)
	{
		_addError(ParseErrors::NestedFunctionDefinition, list[0]);
		return false;
	}

	// Parameter list — must be brackets
	if (idx >= list.size() || list[idx]->type() != ParseType::Brackets)
	{
		_addError(ParseErrors::MissingFunctionParameterList, list[0]);
		return false;
	}
	const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(list[idx]);
	idx++;

	// Parse parameters the same way main's do, but DON'T register them as real
	// script arguments — they become per-call assignments to mangled variables.
	const auto params = brackets->constList();
	std::unordered_set<std::wstring> seenParamNames;
	std::vector<UserFunctionParam> parsedParams;
	size_t pi = 0;
	while (pi < params.size())
	{
		if (params[pi]->type() == ParseType::Symbol)
		{
			const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(params[pi]);
			if (sym->symbol() == SymbolType::Comma) { pi++; continue; }
		}

		ParDef pardef = ParDef::Unknown;
		std::wstring paramTypeName;
		const ParDefData* pd = nullptr;

		// If the token is already a $variable (no type keyword preceding it),
		// default to VALUE pardef (id=9, "any value").
		if (params[pi]->type() == ParseType::Variable)
		{
			pd = _data->getParDefData(static_cast<ParDef>(9)); // VALUE
			if (pd)
			{
				pardef        = pd->id;
				paramTypeName = pd->code;
			}
			// Don't increment pi — fall through to the variable-reading block below
		}
		else if (params[pi]->type() == ParseType::Constant)
		{
			const ParseConstant* c = dynamic_cast<const ParseConstant*>(params[pi]);
			if (c->dataType() == DataTypes::ParDef)
			{
				pardef = static_cast<ParDef>(c->id());
				paramTypeName = c->data();
				pd = _data->findParDefData(paramTypeName);
			}
			else if (c->dataType() == DataTypes::DataType)
			{
				// e.g. DATATYPE_INT, DATATYPE_SHIP — find a pardef with exactly
				// this single datatype. Error if no exact single-type match exists.
				DataTypes dt = static_cast<DataTypes>(c->id());
				pd = _data->findParDefForDataType(dt);
				if (pd)
				{
					pardef        = pd->id;
					paramTypeName = pd->code;
				}
				else
				{
					ParseFail* fail = new ParseFail(params[pi], ParseErrors::InvalidFunctionParameterType);
					fail->addData(c->data());
					_errors.push_back(fail);
					return false;
				}
			}
			else
			{
				_addError(ParseErrors::InvalidFunctionParameterType, params[pi]);
				return false;
			}
		}
		else if (params[pi]->type() == ParseType::Keyword)
		{
			paramTypeName = dynamic_cast<const ParseKeyword*>(params[pi])->keyword();
			pd = _data->findParDefData(paramTypeName);
			if (pd)
				pardef = pd->id;
			else
			{
				ParseFail* fail = new ParseFail(params[pi], ParseErrors::InvalidFunctionParameterType);
				fail->addData(paramTypeName);
				_errors.push_back(fail);
				return false;
			}
		}
		else
		{
			_addError(ParseErrors::InvalidFunctionParameterType, params[pi]);
			return false;
		}
		// Only increment past the type token if we consumed one;
		// the VALUE-default branch left pi pointing at the variable already.
		if (params[pi]->type() != ParseType::Variable)
			pi++;

		if (pi >= params.size() || params[pi]->type() != ParseType::Variable)
		{
			_addError(ParseErrors::MissingFunctionParameterVariable, params[pi < params.size() ? pi : pi - 1]);
			return false;
		}
		const ParseVariable* paramVar = dynamic_cast<const ParseVariable*>(params[pi]);
		pi++;

		// Optional description:  Type $var "description" — always a string.
		// main() passes it on to the compiled script; other functions only use it as documentation.
		std::wstring paramDesc;
		if (pi < params.size() && params[pi]->type() == ParseType::String)
		{
			paramDesc = dynamic_cast<const ParseString*>(params[pi])->stringData();
			pi++;
		}
		if (pi < params.size())
		{
			bool isComma = params[pi]->type() == ParseType::Symbol &&
				dynamic_cast<const ParseSymbol*>(params[pi])->symbol() == SymbolType::Comma;
			if (!isComma)
			{
				_addError(ParseErrors::InvalidFunctionParameterDescription, params[pi]);
				return false;
			}
		}

		if (seenParamNames.find(_displayVarName(paramVar->name())) != seenParamNames.end())
		{
			ParseFail* fail = new ParseFail(paramVar, ParseErrors::DuplicateFunctionParameterName);
			fail->addData(paramVar->name());
			_errors.push_back(fail);
			return false;
		}
		seenParamNames.insert(_displayVarName(paramVar->name()));
		if (pd)
			const_cast<ParseVariable*>(paramVar)->setDataTypes(pd->datatypes);
		else
			const_cast<ParseVariable*>(paramVar)->addDataType(DataTypes::Unknown);
		(*_pVariables)[paramVar->name()] = paramVar->currentDataTypes();

		UserFunctionParam p;
		p.description = paramDesc;
		p.pardef = pardef;
		p.pardefCode = paramTypeName;
		p.name = _displayVarName(paramVar->name()); // use original name — pre-scan may have mangled it
		parsedParams.push_back(p);
	}

	// Register/confirm the signature. During prepass this is the first time
	// we see it, so register fresh; during the real pass it should already
	// exist from prepass — but register anyway in case prepass was skipped.
	UserFunctionDef def;
	def.name = funcName;
	def.returnTypes = returnDataTypes;
	def.params = parsedParams;
	_userFunctions[funcName] = def;

	if (_prePassMode)
	{
		// Hoist mangled parameter variables into this function's variable map
		// so the real pass doesn't flag them as uninitialised.
		_currentSubLabel = funcName;
		_subVariables[_currentSubLabel];
		_pVariables = &_subVariables[_currentSubLabel];
		_prePassDepth = 0;
		for (const auto& p : parsedParams)
		{
			std::wstring mangled = _mangleVarName(p.name, funcName);
			const ParDefData* pd = _data->getParDefData(p.pardef);
			if (pd && !pd->datatypes.empty())
				(*_pVariables)[mangled] = pd->datatypes;
			else
				(*_pVariables)[mangled] = { DataTypes::Unknown };
		}
		// The return variable is also local to this function's scope.
		// Use the declared return type so callers don't get a false-positive
		// NullVariable warning when they assign the function's return value.
		(*_pVariables)[_userFunctionReturnVar(funcName)] = returnDataTypes.empty()
			? std::unordered_set<DataTypes>{ DataTypes::Unknown }
			: returnDataTypes;
	}

	_currentUserFunction = funcName;
	_inSubDef = true; // reuse sub brace-tracking machinery
	_anyLabelSeen = true; // a label now exists — endsub is valid from here

	bool openBraceFound = false;
	if (idx < list.size() && list[idx]->type() == ParseType::Symbol)
	{
		const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(list[idx]);
		if (sym->symbol() == SymbolType::StartBlock)
			openBraceFound = true;
	}
	_subDefDepth = openBraceFound ? 1 : 0;

	if (_prePassMode)
		return true; // nothing else to emit during prepass

	// Register the mangled parameter variables and return variable in
	// _pVariables with their correct datatypes, so the real pass doesn't
	// flag them as uninitialised in _checkWarnings.
	for (const auto& p : parsedParams)
	{
		std::wstring mangled = _mangleVarName(p.name, funcName);
		const ParDefData* pd = _data->getParDefData(p.pardef);
		if (pd && !pd->datatypes.empty())
			(*_pVariables)[mangled] = pd->datatypes;
		else
			(*_pVariables)[mangled] = { DataTypes::Unknown };
		_mangledToOriginal[mangled] = p.name;
	}
	// Return variable is considered "initialised" (we reset it to null at the top).
	// Use the declared return type so the real pass propagates it correctly.
	(*_pVariables)[_userFunctionReturnVar(funcName)] = returnDataTypes.empty()
		? std::unordered_set<DataTypes>{ DataTypes::Unknown }
		: returnDataTypes;

	// Emit the label and the return-variable reset, exactly as if the user
	// had written "funcName:" then "$fn.funcName.return = null;" themselves.
	ParseKeyword* labelKw = new ParseKeyword(list[0]->line(), _userFunctionLabel(funcName));
	labelKw->setLinePosition(list[0]->linePos());
	labelKw->setFile(_currentFile.back());
	labelKw->setPosition(list[0]->startingPos(), list[0]->endingPos());
	if (!_addLabel(labelKw))
	{
		ParseFail* fail = new ParseFail(labelKw, ParseErrors::DuplicateUserFunctionName);
		fail->addData(funcName);
		_errors.push_back(fail);
		return false;
	}

	ParseVariable* returnVar = new ParseVariable(list[0]->line(), _userFunctionReturnVar(funcName), nullptr);
	returnVar->setLinePosition(list[0]->linePos());
	returnVar->setFile(_currentFile.back());
	returnVar->setPosition(list[0]->startingPos(), list[0]->endingPos());
	_createdData.push_back(returnVar);
	ParseNull* nullLiteral = new ParseNull(list[0]->line());
	_createdData.push_back(nullLiteral);

	if (!_mainCompleted)
	{
		// Defer the return-reset assignment too, so it ends up right after
		// the (also deferred) label in the final compiled order.
		PendingSubAction action;
		action.assignTarget = returnVar;
		action.assignValue = nullLiteral;
		_pendingSubActions.push_back(action);
	}
	else
	{
		_emitMangledAssignment(returnVar, nullLiteral);
	}

	return true;
}

// ── Sub definition parser (syntax sugar) ───────────────────────────────────────
// Handles: sub name() [  {  ]
// "sub name() { ... }" is sugar for "name: ... endsub;" — the keyword + name +
// empty parameter list are consumed here and replaced with a label definition
// via _addLabel; the matching "}" (handled by the caller in _parseDataList) is
// replaced with an automatic "endsub;" call.
bool CScriptParser::_parseSubDefinition(const std::vector<const BaseParse*>& list, size_t linePos)
{
	// list[0] is the "sub" keyword — skip it
	size_t idx = 1;

	// Sub name
	if (idx >= list.size() || list[idx]->type() != ParseType::Keyword)
	{
		_addError(ParseErrors::MissingSubName, list[0]);
		return false;
	}
	const ParseKeyword* nameKw = dynamic_cast<const ParseKeyword*>(list[idx]);
	idx++;

	// Parameter list — must be brackets, and must be empty (subs take no arguments)
	if (idx >= list.size() || list[idx]->type() != ParseType::Brackets)
	{
		_addError(ParseErrors::MissingSubParameterList, list[0]);
		return false;
	}
	const ParseBrackets* brackets = dynamic_cast<const ParseBrackets*>(list[idx]);
	if (!brackets->constList().empty())
	{
		_addError(ParseErrors::SubParametersNotAllowed, list[idx]);
		return false;
	}
	idx++;

	// Define the label using the sub's name — same path a plain "name:" takes
	if (!_addLabel(nameKw))
	{
		_addError(ParseErrors::DuplicateLabel, nameKw);
		return false;
	}

	// Optional opening brace on the same line
	bool openBraceFound = false;
	if (idx < list.size() && list[idx]->type() == ParseType::Symbol)
	{
		const ParseSymbol* sym = dynamic_cast<const ParseSymbol*>(list[idx]);
		if (sym->symbol() == SymbolType::StartBlock)
		{
			openBraceFound = true;
			_inSubDef = true;
			_subDefDepth = 1;
		}
	}

	if (!openBraceFound)
	{
		_inSubDef = true;
		_subDefDepth = 0;
	}

	return true;
}

// ── User-defined local-scoped function helpers ──────────────────────────────────

std::wstring CScriptParser::_mangleVarName(const std::wstring& varName, const std::wstring& funcName) const
{
	// $sector -> $sector_fn.test
	return varName + L"_fn." + funcName;
}

std::wstring CScriptParser::_userFunctionReturnVar(const std::wstring& funcName) const
{
	// -> $fn.test.return
	return L"$fn." + funcName + L".return";
}

std::wstring CScriptParser::_userFunctionLabel(const std::wstring& funcName) const
{
	// -> fn.label.test — mangled so a hand-written "gosub test;" can't bypass
	// the call-expansion (argument assignment + return retrieval) and target
	// this label directly; also keeps it visually distinct from plain
	// labels/subs in decompiled or error output.
	return L"fn.label." + funcName;
}

std::wstring CScriptParser::_displayVarName(const std::wstring& possiblyMangled) const
{
	auto itr = _mangledToOriginal.find(possiblyMangled);
	if (itr != _mangledToOriginal.end())
		return itr->second;
	return possiblyMangled;
}

// Emits a simple, unconditional "$target = value;" statement directly to the
// current script, bypassing the full expression/condition machinery in
// _runExpressionList — safe to use here because these synthetic assignments
// are always plain (no conditions, no operators, single right-hand value).
// "value" must be a BaseParse* that _addExpressionItem already knows how to
// turn into a single argument (ParseVariable, ParseConstant, ParseNull, etc.)
// Emits "gosub <labelName>;" directly — same construction pattern used for
// the synthetic "endsub;" call (see the sub-closing-brace handling above).
// Expands a call to a local-scoped user function into:
//   $param1_fn.funcName = arg1;
//   $param2_fn.funcName = arg2;
//   ...
//   gosub funcName;
//   $result = $fn.funcName.return;   (only if the call's return value is used)
//
// If the call is the single un-braced statement of an if/while (function->
// condition() is set and not yet a block), the condition is converted into a
// block (mirroring how continue/break force a block — see _runParse's
// StartBlock handling) so all of the expanded statements stay inside it.
bool CScriptParser::_expandUserFunctionCall(ParseFunction* function, const UserFunctionDef& def)
{
	if (_prePassMode)
		return true; // call expansion produces no new variables prepass needs to hoist

	int argCount = function->arguments() ? static_cast<int>(function->arguments()->count()) : 0;
	if (argCount != static_cast<int>(def.params.size()))
	{
		ParseFail* fail = new ParseFail(function, ParseErrors::UserFunctionArgumentCountMismatch);
		fail->addData(function->function());
		fail->addData(std::to_wstring(def.params.size()));
		fail->addData(std::to_wstring(argCount));
		_errors.push_back(fail);
		return false;
	}

	// If this call is the lone statement of a blockless if/while, force the
	// condition into a block so our (possibly multiple) expanded statements
	// all stay inside it — same technique used for forcing a block around
	// continue/break.
	const ParseCondition* cond = function->condition() ? dynamic_cast<const ParseCondition*>(function->condition()) : nullptr;
	bool forcedBlock = false;
	if (cond && !cond->isBlock())
	{
		const_cast<ParseCondition*>(cond)->setBlock(true);
		// Count how many statements we're about to emit: N argument
		// assignments + 1 gosub + (1 return-retrieval if used)
		size_t emittedCount = def.params.size() + 1 + (function->returnVariable() ? 1 : 0);
		const_cast<ParseCondition*>(cond)->setBlockCount(static_cast<unsigned int>(emittedCount), "gosub-expansion");
		forcedBlock = true;
	}

	// Argument values that are themselves calls (e.g. Foo($obj->getThing()))
	// must be run first so they get their temp return variable and are emitted
	// ahead of the assignment that consumes them. Without this the argument is
	// a call node with no return variable and saving the script crashes.
	{
		std::function<bool(const BaseParse*)> runNested = [&](const BaseParse* node) -> bool
		{
			if (!node)
				return true;
			switch (node->type())
			{
			case ParseType::Function:
			case ParseType::Array:
			case ParseType::Property:
				return _runParse(node, nullptr, nullptr, false, InlineState::Inline);
			case ParseType::Expression:
				for (const BaseParse* item : dynamic_cast<const ParseExpression*>(node)->list())
					if (!runNested(item))
						return false;
				return true;
			default:
				return true;
			}
		};
		for (size_t i = 0; i < def.params.size(); i++)
			if (!runNested(function->arguments()->get(static_cast<unsigned int>(i))))
				return false;
	}

	// Emit argument assignments: $paramName_fn.funcName = argValue;
	for (size_t i = 0; i < def.params.size(); i++)
	{
		const UserFunctionParam& param = def.params[i];
		const BaseParse* argValue = function->arguments()->get(static_cast<unsigned int>(i));

		std::wstring mangledParamName = _mangleVarName(param.name, def.name);
		ParseVariable* target = new ParseVariable(function->line(), mangledParamName, nullptr);
		target->setLinePosition(function->linePos());
		target->setFile(_currentFile.back());
		target->setPosition(function->startingPos(), function->endingPos());
		_createdData.push_back(target);
		_mangledToOriginal[mangledParamName] = param.name;

		_emitMangledAssignment(target, argValue);
	}

	// Emit: gosub funcName;
	if (!_emitGosub(_userFunctionLabel(def.name), function))
		return false;

	// Emit: $result = $fn.funcName.return;   (only if the caller wants the value)
	if (function->returnVariable())
	{
		ParseVariable* returnSrc = new ParseVariable(function->line(), _userFunctionReturnVar(def.name), nullptr);
		returnSrc->setLinePosition(function->linePos());
		returnSrc->setFile(_currentFile.back());
		returnSrc->setPosition(function->startingPos(), function->endingPos());
		_createdData.push_back(returnSrc);

		ParseVariable* target = const_cast<ParseVariable*>(function->returnVariable());
		_emitMangledAssignment(target, returnSrc);

		// Mark the caller's target variable as initialised with the function's
		// declared return type, so _checkWarnings doesn't fire a false-positive
		// NullVariable warning when the return value is used after the call.
		(*_pVariables)[target->name()] = def.returnTypes.empty()
			? std::unordered_set<DataTypes>{ DataTypes::Unknown }
			: def.returnTypes;
	}

	// If we forced a block open, close it now that all our statements are in —
	// using the same mechanism a user-typed "}" goes through (see EndBlock
	// handling in _runParse), not a fabricated call to "end".
	if (forcedBlock)
	{
		if (!_conditionStack.empty() && _conditionStack.back().type == ConditionType::While)
			_emitWhileReEval();

		if (!_currentScript->addEndBlock(false))
		{
			_addError(ParseErrors::MissingStartBrace, function);
			return false;
		}

		if (!_conditionStack.empty())
		{
			_popCondition();
			bool anyWhile = false;
			for (auto& e : _conditionStack)
				if (e.type == ConditionType::While) { anyWhile = true; break; }
			if (!anyWhile)
				_whileGeneratedVariables = 0;
		}
	}

	return true;
}

// Handles "return($x);" written inside a local-scoped user function body.
// Unlike main's return (which exits the whole script), this sets the
// function's own mangled return variable and exits via endsub — equivalent
// to the user having written "$fn.funcName.return = $x; endsub;" themselves.
bool CScriptParser::_expandUserFunctionReturn(ParseFunction* function)
{
	if (_prePassMode)
		return true;

	const std::wstring& funcName = _currentUserFunction;
	auto defItr = _userFunctions.find(funcName);

	// Return-type check — same approach as main's return type checking, but
	// against this user function's own declared return type(s).
	if (defItr != _userFunctions.end() && !defItr->second.returnTypes.empty() &&
		function->arguments() && function->arguments()->count() > 0)
	{
		const BaseParse* retArg = function->arguments()->get(0);
		std::unordered_set<DataTypes> retDts;

		if (retArg->type() == ParseType::Variable)
			retDts = _getActualDataTypes(retArg);
		else if (retArg->type() == ParseType::Function)
		{
			const ParseFunction* retFunc = dynamic_cast<const ParseFunction*>(retArg);
			if (retFunc->returnVariable())
				retDts = _getActualDataTypes(retFunc->returnVariable());
		}
		else if (retArg->type() == ParseType::Constant)
		{
			const ParseConstant* c = dynamic_cast<const ParseConstant*>(retArg);
			DataTypes st = c->subType();
			retDts.insert(st != DataTypes::Unknown ? st : c->dataType());
		}
		else if (retArg->type() == ParseType::Null)
			retDts.insert(DataTypes::Null);

		if (!retDts.empty() && retDts.find(DataTypes::Unknown) == retDts.end())
		{
			bool matches = false;
			for (DataTypes dt : retDts)
				if (defItr->second.returnTypes.find(dt) != defItr->second.returnTypes.end()) { matches = true; break; }

			if (!matches)
			{
				Warnings& warn = _addWarning(ParseWarnings::InvalidDataType, retArg);
				warn.data.push_back(_displayVarName(retArg->data()));
				warn.data.push_back(L"-1");
				warn.data.push_back(_getDataTypesString(retDts));
				warn.data.push_back(_getDataTypesString(defItr->second.returnTypes));
			}
		}
	}

	// return func(); / return $a[0]; / return $a + func(); — evaluate the call, array read or
	// expression first, otherwise it is never run and the saved script is invalid (crash)
	if (function->arguments() && function->arguments()->count() > 0)
	{
		const BaseParse* retArg = function->arguments()->get(0);
		if (retArg->type() == ParseType::Function)
		{
			if (!_runFunction(const_cast<ParseFunction*>(dynamic_cast<const ParseFunction*>(retArg)), InlineState::Inline))
				return false;
		}
		else if (retArg->type() == ParseType::Array)
		{
			if (!_runArrayFunction(const_cast<ParseArray*>(dynamic_cast<const ParseArray*>(retArg)), InlineState::Inline, false))
				return false;
		}
		else if (retArg->type() == ParseType::Property)
		{
			if (!_runProperty(const_cast<ParseProperty*>(dynamic_cast<const ParseProperty*>(retArg)), InlineState::Inline, false))
				return false;
		}
		else if (retArg->type() == ParseType::Expression)
		{
			ParseExpression* expr = const_cast<ParseExpression*>(dynamic_cast<const ParseExpression*>(retArg));
			if (!expr->assignment())
			{
				ParseVariable* var = new ParseVariable(function->line(), _makeTempVarName(), nullptr);
				var->setLinePosition(expr->linePos());
				var->setFile(_currentFile.back());
				var->setPosition(expr->startingPos(), expr->endingPos());
				(*_pVariables)[var->name()] = { DataTypes::Unknown };
				expr->setAssignment(var);
			}
			if (!_runExpressionList(expr, false, nullptr, false))
				return false;
		}
	}

	// $fn.funcName.return = <argument>;
	if (function->arguments() && function->arguments()->count() > 0)
	{
		ParseVariable* target = new ParseVariable(function->line(), _userFunctionReturnVar(funcName), nullptr);
		target->setLinePosition(function->linePos());
		target->setFile(_currentFile.back());
		target->setPosition(function->startingPos(), function->endingPos());
		_createdData.push_back(target);
		_emitMangledAssignment(target, function->arguments()->get(0));
	}

	// endsub;
	const Function* endsubFunc = _data->findGlobalFunction(L"endsub");
	if (endsubFunc)
	{
		ParseFunction* endsubCall = new ParseFunction(function->line(), L"endsub");
		endsubCall->setFromParse(function);
		ParseArguments* args = new ParseArguments(function->line());
		endsubCall->setArguments(args);
		_createdData.push_back(endsubCall);
		return _doGlobalFunction(endsubFunc, endsubCall, InlineState::Normal);
	}

	return true;
}

bool CScriptParser::_emitGosub(const std::wstring& labelName, const BaseParse* sourceNode)
{
	if (_prePassMode)
		return true;

	const Function* gosubFunc = _data->findGlobalFunction(L"gosub");
	if (!gosubFunc)
		return true; // shouldn't happen — gosub is a built-in command

	ParseKeyword* labelKw = new ParseKeyword(sourceNode->line(), labelName);
	labelKw->setLinePosition(sourceNode->linePos());
	labelKw->setFile(_currentFile.back());
	labelKw->setPosition(sourceNode->startingPos(), sourceNode->endingPos());

	ParseLabel* label = new ParseLabel(labelKw);
	delete labelKw; // ParseLabel copies what it needs — matches the established
	// goto/gosub pattern in parseConstants, which deletes the
	// source keyword immediately after constructing ParseLabel.

	ParseFunction* gosubCall = new ParseFunction(sourceNode->line(), L"gosub");
	gosubCall->setFromParse(sourceNode);
	ParseArguments* args = new ParseArguments(sourceNode->line());
	args->addParse(label);
	gosubCall->setArguments(args);
	_createdData.push_back(gosubCall);

	return _doGlobalFunction(gosubFunc, gosubCall, InlineState::Normal);
}

void CScriptParser::_emitMangledAssignment(ParseVariable* target, const BaseParse* value)
{
	if (_prePassMode)
		return;

	_currentScript->addNewExpression(target);
	_addExpressionItem(value);
}

const BaseParse* CScriptParser::_resolveMacroReportNode(const BaseParse* parse) const
{
	// If we're inside a macro expansion and the flagged item corresponds to one
	// of the macro's argument variables, report at the original argument's
	// position at the call site (preferred), or the whole call site as fallback.
	if (_macroCallNode && !_macroCallArgNames.empty())
	{
		for (size_t i = 0; i < _macroCallArgNames.size(); i++)
		{
			if (!_macroCallArgNames[i].empty() && parse->data() == _macroCallArgNames[i])
			{
				if (i < _macroCallArgNodes.size() && _macroCallArgNodes[i])
					return _macroCallArgNodes[i];
				return _macroCallNode;
			}
		}
	}
	return parse;
}

ParseFail* CScriptParser::_addError(ParseErrors error, const BaseParse* parse)
{
	const BaseParse* reportNode = _resolveMacroReportNode(parse);

	ParseFail* fail = new ParseFail(reportNode, error);
	_errors.push_back(fail);

	// add any data
	fail->addData(parse->data());

	return fail;
}

bool CScriptParser::s_multiTypeUsesFirst = false;

void CScriptParser::setMultiTypeUsesFirst(bool useFirst)
{
	s_multiTypeUsesFirst = useFirst;
}

// The accepted datatypes of a script argument: the union over all of its pardefs.
// Any untyped pardef makes the argument accept anything (empty datatypes).
std::unordered_set<DataTypes> CScriptParser::_scriptArgTypes(ParDef primary, const std::vector<ParDef>& alternatives) const
{
	std::unordered_set<DataTypes> result;
	bool untyped = false;
	auto add = [&](ParDef p)
	{
		const ParDefData* d = _data->getParDefData(p);
		if (!d || d->datatypes.empty())
			untyped = true;
		else
			result.insert(d->datatypes.begin(), d->datatypes.end());
	};
	add(primary);
	for (ParDef alt : alternatives)
		add(alt);
	if (untyped)
		result.clear();
	return result;
}

bool CScriptParser::_isWarningSuppressed(const std::wstring& file, size_t linePos, ParseWarnings type) const
{
	for (const auto& r : _warningRanges)
	{
		if (r.type == static_cast<int>(type) && r.file == file && linePos >= r.start && linePos <= r.end)
			return true;
	}
	return false;
}

// Handles:  #pragma warning disable [all | Name | number ...]
//           #pragma warning enable  [all | Name | number ...]   ("restore" is accepted too)
// No list means every warning. Names are the ParseWarnings names, e.g. InvalidDataType,
// or the number shown in the warning output ("Compile Warning [#0]").
bool CScriptParser::_handlePragma(size_t linePos, const std::wstring& line, bool apply)
{
	size_t first = line.find_first_not_of(L" \t");
	if (first == std::wstring::npos || line[first] != L'#')
		return false;

	std::wstring rest = line.substr(first + 1);
	size_t comment = rest.find(L"//");
	if (comment != std::wstring::npos)
		rest = rest.substr(0, comment);

	std::vector<std::wstring> words;
	{
		std::wstring cur;
		for (wchar_t ch : rest)
		{
			if (ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n' || ch == L',')
			{
				if (!cur.empty()) { words.push_back(cur); cur.clear(); }
			}
			else
				cur += ch;
		}
		if (!cur.empty())
			words.push_back(cur);
	}

	auto lower = [](std::wstring s) { for (auto& ch : s) ch = static_cast<wchar_t>(towlower(ch)); return s; };
	if (words.size() < 2 || lower(words[0]) != L"pragma" || lower(words[1]) != L"warning")
		return false;

	if (!apply)
		return true; // inside a skipped #ifdef block

	const int typeCount = static_cast<int>(ParseWarnings::UnknownWare) + 1;
	static const wchar_t* names[] = {
		L"invaliddatatype", L"invalidreturntype", L"invalidobjectdatatype", L"invalidarrayvalue",
		L"invalidconstantgroup", L"nullvariable", L"invalidexpressionoperator",
		L"recursivefunctioncall", L"unknownscript", L"unusedvariable", L"duplicatecase", L"textconflict",
		L"textnotconstant", L"datahintconflict", L"unknownware" };

	std::wstring file = _currentFile.empty() ? std::wstring() : _currentFile.back();
	auto report = [&](const std::wstring& msg)
	{
		std::wcout << L"Warning: [" << file << L":" << linePos << L"] " << msg << std::endl;
	};

	if (words.size() < 3)
	{
		report(L"#pragma warning needs 'disable' or 'enable'");
		return true;
	}

	std::wstring action = lower(words[2]);
	bool disable = (action == L"disable");
	if (!disable && action != L"enable" && action != L"restore")
	{
		report(L"#pragma warning: unknown action '" + words[2] + L"', expected disable or enable");
		return true;
	}

	std::set<int> types;
	if (words.size() == 3)
	{
		for (int i = 0; i < typeCount; i++)
			types.insert(i);
	}
	for (size_t i = 3; i < words.size(); i++)
	{
		std::wstring w = lower(words[i]);
		if (!w.empty() && w[0] == L'#')
			w = w.substr(1);

		if (w == L"all")
		{
			for (int t = 0; t < typeCount; t++)
				types.insert(t);
			continue;
		}

		bool found = false;
		for (int t = 0; t < typeCount; t++)
		{
			if (w == names[t])
			{
				types.insert(t);
				found = true;
				break;
			}
		}
		if (!found && !w.empty() && w.find_first_not_of(L"0123456789") == std::wstring::npos)
		{
			int n = -1;
			try { n = std::stoi(w); }
			catch (const std::exception&) { n = -1; }
			if (n >= 0 && n < typeCount)
			{
				types.insert(n);
				found = true;
			}
		}
		if (!found)
			report(L"#pragma warning: unknown warning '" + words[i] + L"' ignored");
	}

	for (int t : types)
	{
		WarningRange* open = nullptr;
		for (auto& r : _warningRanges)
		{
			if (r.type == t && r.file == file && r.end == static_cast<size_t>(-1))
			{
				open = &r;
				break;
			}
		}

		if (disable)
		{
			if (!open)
				_warningRanges.push_back({ file, t, linePos, static_cast<size_t>(-1) });
		}
		else if (open)
			open->end = linePos;
	}

	return true;
}

Warnings& CScriptParser::_addWarning(ParseWarnings type, const BaseParse* parse)
{
	// During pre-pass, suppress all warnings — they will be re-evaluated
	// and reported correctly during the real compile pass.
	static Warnings dummy{};
	if (_prePassMode)
		return dummy;

	const BaseParse* reportNode = _resolveMacroReportNode(parse);

	// Suppressed by --ignoreWarning for the whole compile, or by "#pragma warning disable" for this file/line?
	if (_ignoredWarnings.count(static_cast<int>(type)) || _isWarningSuppressed(reportNode->file(), reportNode->linePos(), type))
	{
		dummy.data.clear();
		return dummy;
	}

	// Check for duplicate warning — same type, same variable name, same line
	for (auto& existing : _warnings)
	{
		if (existing.warning == type &&
			existing.linePos == reportNode->linePos() &&
			existing.line == reportNode->line())
		{
			// For warnings that include a variable/object name in data[0],
			// also match on that to avoid suppressing different variables
			// that happen to be on the same line
			if (!existing.data.empty() && !parse->data().empty())
			{
				if (existing.data[0] == parse->data())
					return existing; // duplicate — return existing, don't add
			}
			else if (existing.data.empty() && parse->data().empty())
				return existing;
		}
	}

	_warnings.push_back({ type, reportNode->startingPos(), reportNode->endingPos(), reportNode->linePos(), reportNode->line(), reportNode->file() });
	return _warnings.back();
}

std::wstring CScriptParser::_formatString(DataTypes dt, const std::wstring& str)
{
	if (dt == DataTypes::String)
	{
		std::wstringstream strm;
		strm << "\"" << str << "\"";
		return strm.str();
	}
	return str;
}


// ---------------------------------------------------------------------------
// switch statement support
//
// MSCI has no switch, so a switch is converted into an if / else if / else
// chain at the source-text level, before the lines are parsed.  The converted
// text keeps the same number of lines as the original so error line numbers
// stay correct.
//
//   switch ($x) { case 1: case 2: A; break; case 3: B; break; default: C; break; }
// becomes
//   if ($x == 1 || $x == 2) { A; } else if ($x == 3) { B; } else { C; }
//
// There is no fall through: every case block must end with "break;".
// ---------------------------------------------------------------------------
namespace
{
	enum class STok { Ident, Var, Number, String, Punct };

	struct SToken
	{
		STok         kind;
		std::wstring text;
		size_t       pos;		// offset in the full text
		size_t       end;		// one past the last character
		size_t       line;		// 1 based
		size_t       col;		// 0 based
		bool         done = false;	// a break already dealt with
	};

	struct SEdit
	{
		size_t       start;
		size_t       end;
		std::wstring text;
	};

	struct SDiag
	{
		bool         warning;
		size_t       tok;		// token index used for the position
		std::wstring data;
		int          kind = 0;		// 0 switch, 1 inline array, 2 text conflict, 3 text
	};

	bool sIsIdStart(wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'_'; }
	bool sIsIdChar(wchar_t c) { return sIsIdStart(c) || (c >= L'0' && c <= L'9'); }

	std::vector<SToken> sTokenize(const std::wstring& t)
	{
		std::vector<SToken> out;
		size_t i = 0, n = t.size(), line = 1, lineStart = 0;
		bool lineHasToken = false;
		auto push = [&](STok k, size_t s, size_t e)
		{
			SToken tk;
			tk.kind = k;
			tk.text = t.substr(s, e - s);
			tk.pos = s;
			tk.end = e;
			tk.line = line;
			tk.col = s - lineStart;
			out.push_back(tk);
			lineHasToken = true;
		};
		while (i < n)
		{
			wchar_t c = t[i];
			if (c == L'\n') { ++line; ++i; lineStart = i; lineHasToken = false; continue; }
			if (c == L' ' || c == L'\t' || c == L'\r') { ++i; continue; }
			if (c == L'/' && i + 1 < n && t[i + 1] == L'/')
			{
				while (i < n && t[i] != L'\n') ++i;
				continue;
			}
			if (c == L'/' && i + 1 < n && t[i + 1] == L'*')
			{
				i += 2;
				while (i < n && !(t[i] == L'*' && i + 1 < n && t[i + 1] == L'/'))
				{
					if (t[i] == L'\n') { ++line; lineStart = i + 1; }
					++i;
				}
				i = (i < n) ? i + 2 : n;
				continue;
			}
			if (c == L'#' && !lineHasToken)
			{
				// preprocessor line (with backslash continuation)
				while (i < n)
				{
					if (t[i] == L'\n')
					{
						size_t b = i;
						while (b > 0 && (t[b - 1] == L'\r' || t[b - 1] == L' ' || t[b - 1] == L'\t')) --b;
						if (b > 0 && t[b - 1] == L'\\')
						{
							++line; ++i; lineStart = i;
							continue;
						}
						break;
					}
					++i;
				}
				continue;
			}
			if (c == L'"')
			{
				size_t s = i++;
				while (i < n && t[i] != L'"' && t[i] != L'\n')
				{
					if (t[i] == L'\\' && i + 1 < n && t[i + 1] != L'\n') ++i;
					++i;
				}
				if (i < n && t[i] == L'"') ++i;
				push(STok::String, s, i);
				continue;
			}
			if (c == L'$')
			{
				size_t s = i++;
				while (i < n && (sIsIdChar(t[i]) || t[i] == L'.')) ++i;
				push(STok::Var, s, i);
				continue;
			}
			if (c >= L'0' && c <= L'9')
			{
				size_t s = i;
				while (i < n && (sIsIdChar(t[i]) || t[i] == L'.')) ++i;
				push(STok::Number, s, i);
				continue;
			}
			if (sIsIdStart(c))
			{
				size_t s = i;
				while (i < n && sIsIdChar(t[i])) ++i;
				push(STok::Ident, s, i);
				continue;
			}
			if ((c == L':' && i + 1 < n && t[i + 1] == L':') || (c == L'-' && i + 1 < n && t[i + 1] == L'>'))
			{
				push(STok::Punct, i, i + 2);
				i += 2;
				continue;
			}
			push(STok::Punct, i, i + 1);
			++i;
		}
		return out;
	}

	size_t sCountNewlines(const std::wstring& t, size_t s, size_t e)
	{
		size_t c = 0;
		for (size_t i = s; i < e && i < t.size(); ++i)
			if (t[i] == L'\n') ++c;
		return c;
	}
}

class SwitchTranslator
{
public:
	SwitchTranslator(const std::wstring& text, const CScriptData* data) : _text(text), _data(data), _toks(sTokenize(text)) {}

	std::wstring run()
	{
		std::vector<SEdit> edits;
		scan(0, _toks.size(), edits);
		if (edits.empty())
			return _text;
		std::stable_sort(edits.begin(), edits.end(), [](const SEdit& a, const SEdit& b) { return a.start < b.start; });
		std::wstring out;
		size_t p = 0;
		for (const auto& e : edits)
		{
			if (e.start < p)
				continue;	// overlapping (should not happen)
			out.append(_text, p, e.start - p);
			out += e.text;
			out.append(sCountNewlines(_text, e.start, e.end), L'\n');
			p = e.end;
		}
		out.append(_text, p, std::wstring::npos);
		return out;
	}

	// numeric values of #datahint lines, by data key
	std::map<std::wstring, long> pageKeys;

	std::vector<SDiag> diags;
	struct STextRec
	{
		size_t tok;
		bool literal = false;
		long page = 0;
		long id = 0;
		std::wstring pageStr;
		std::wstring idStr;
		std::wstring text;
	};
	std::vector<STextRec> texts;
	const std::vector<SToken>& tokens() const { return _toks; }

private:
	const std::wstring& _text;
	const CScriptData*  _data;
	std::set<size_t>    _recorded;
	std::vector<SToken> _toks;

	bool is(size_t i, const wchar_t* s) const { return i < _toks.size() && _toks[i].text == s && _toks[i].kind != STok::String; }
	bool isIdent(size_t i, const wchar_t* s) const { return i < _toks.size() && _toks[i].kind == STok::Ident && _toks[i].text == s; }

	// index of the token closing the bracket opened at 'open', or npos
	size_t matching(size_t open, size_t limit) const
	{
		int depth = 0;
		for (size_t i = open; i < limit; ++i)
		{
			if (_toks[i].kind != STok::Punct) continue;
			const std::wstring& t = _toks[i].text;
			if (t == L"(" || t == L"{" || t == L"[") ++depth;
			else if (t == L")" || t == L"}" || t == L"]")
			{
				if (--depth == 0) return i;
			}
		}
		return std::wstring::npos;
	}

	size_t matchingBack(size_t close, size_t limit) const
	{
		int depth = 0;
		for (size_t i = close + 1; i-- > limit; )
		{
			if (_toks[i].kind != STok::Punct) continue;
			const std::wstring& t = _toks[i].text;
			if (t == L")" || t == L"}" || t == L"]") ++depth;
			else if (t == L"(" || t == L"{" || t == L"[")
			{
				if (--depth == 0) return i;
			}
		}
		return std::wstring::npos;
	}

	void error(size_t tok, const std::wstring& msg) { diags.push_back({ false, tok, msg }); }
	void warn(size_t tok, const std::wstring& msg) { diags.push_back({ true, tok, msg }); }

	void arrayError(size_t tok, const std::wstring& msg) { diags.push_back({ false, tok, msg, 1 }); }
	void textError(size_t tok, const std::wstring& msg) { diags.push_back({ false, tok, msg, 3 }); }

	// ---- T(page, id, "default", args...) -------------------------------------------------
	bool isTCall(size_t i) const
	{
		if (!isIdent(i, L"T") || !is(i + 1, L"("))
			return false;
		if (i > 0)
		{
			if (is(i - 1, L"->") || is(i - 1, L".") || is(i - 1, L"::"))
				return false;
			if (_toks[i - 1].kind == STok::Ident)
			{
				const std::wstring& p = _toks[i - 1].text;
				if (p == L"function" || p == L"sub" || p == L"gosub" || p == L"goto")
					return false;
			}
		}
		return true;
	}

	// Source text of tokens [a, b) with any T() calls inside converted.
	std::wstring renderRange(size_t a, size_t b)
	{
		std::wstring out;
		for (size_t t = a; t < b; ++t)
		{
			if (isTCall(t))
			{
				size_t e = t;
				std::wstring r;
				if (renderTCall(t, e, r))
					out += r;
				else
					out += L"null";
				if (e < t) e = t;
				t = e;
			}
			else
				out += _toks[t].text;
			if (t + 1 < b)
			{
				size_t gs = _toks[t].end, ge = _toks[t + 1].pos;
				bool plain = true;
				for (size_t g = gs; g < ge; ++g)
					if (_text[g] != L' ' && _text[g] != L'\t') { plain = false; break; }
				if (ge > gs)
					out += plain ? _text.substr(gs, ge - gs) : std::wstring(L" ");
			}
		}
		return out;
	}

	// The page of a T() call written as a variable, ie $page.id = data::get("pageid.guilds");
	// It is known when every assignment to the variable in this file reads a data key that has
	// a number in its #datahint, and they all give the same number.
	bool resolveVarPage(size_t varTok, long& out) const
	{
		auto lower = [](std::wstring v) { for (auto& c : v) c = static_cast<wchar_t>(towlower(c)); return v; };
		auto is = [&](size_t i, STok kind, const wchar_t* text)
		{
			return i < _toks.size() && _toks[i].kind == kind && (text == nullptr || lower(_toks[i].text) == text);
		};
		const std::wstring& name = _toks[varTok].text;
		bool found = false;
		long value = 0;
		for (size_t i = 0; i + 1 < _toks.size(); ++i)
		{
			if (_toks[i].kind != STok::Var || _toks[i].text != name)
				continue;
			if (!is(i + 1, STok::Punct, L"="))
				continue;
			if (is(i + 2, STok::Punct, L"="))
				continue;	// a comparison
			size_t r = i + 2;
			size_t keyTok = std::wstring::npos;
			if (is(r, STok::Ident, L"data") && is(r + 1, STok::Punct, L"::") && is(r + 2, STok::Ident, L"get") &&
				is(r + 3, STok::Punct, L"(") && is(r + 4, STok::String, nullptr) && is(r + 5, STok::Punct, L")") && is(r + 6, STok::Punct, L";"))
				keyTok = r + 4;
			else if (is(r, STok::Ident, L"getglobaldata") && is(r + 1, STok::Punct, L"(") && is(r + 2, STok::String, nullptr) &&
				is(r + 3, STok::Punct, L")") && is(r + 4, STok::Punct, L";"))
				keyTok = r + 2;
			if (keyTok == std::wstring::npos)
				return false;
			std::wstring key = _toks[keyTok].text;
			if (key.size() >= 2 && key.front() == L'"' && key.back() == L'"')
				key = key.substr(1, key.size() - 2);
			auto hint = pageKeys.find(key);
			if (hint == pageKeys.end())
				return false;
			if (found && hint->second != value)
				return false;
			found = true;
			value = hint->second;
		}
		out = value;
		return found;
	}

	// Converts the T() call at token 'i'. 'endTok' receives the closing parenthesis.
	bool renderTCall(size_t i, size_t& endTok, std::wstring& out)
	{
		size_t close = matching(i + 1, _toks.size());
		if (close == std::wstring::npos)
		{
			textError(i, L"missing closing ')'");
			endTok = i + 1;
			return false;
		}
		endTok = close;
		auto args = splitElements(i + 2, close);
		if (args.size() == 1 && args[0].first == args[0].second)
			args.clear();
		if (args.size() < 3)
		{
			textError(i, L"T() needs at least a page id, a text id and the default text");
			return false;
		}
		if (args.size() > 8)
		{
			textError(i, L"T() takes at most 5 format arguments after the default text");
			return false;
		}
		for (const auto& a : args)
			if (a.first == a.second)
			{
				textError(a.first > 0 ? a.first - 1 : i, L"empty argument");
				return false;
			}
		const auto& def = args[2];
		if (def.second != def.first + 1 || _toks[def.first].kind != STok::String)
		{
			textError(def.first, L"the default text must be a string in double quotes");
			return false;
		}
		std::wstring page = renderRange(args[0].first, args[0].second);
		std::wstring id = renderRange(args[1].first, args[1].second);

		if (_recorded.insert(i).second)
		{
			STextRec rec;
			rec.tok = i;
			rec.pageStr = page;
			rec.idStr = id;
			auto isNum = [](const std::wstring& v)
			{
				if (v.empty() || v.size() > 9) return false;
				for (wchar_t ch : v) if (ch < L'0' || ch > L'9') return false;
				return true;
			};
			long hintedPage = 0;
			bool pageHinted = false;
			if (!pageKeys.empty() && args[0].second == args[0].first + 1 && _toks[args[0].first].kind == STok::Var)
				pageHinted = resolveVarPage(args[0].first, hintedPage);
			rec.literal = (isNum(page) || pageHinted) && isNum(id);
			if (rec.literal)
			{
				rec.page = pageHinted ? hintedPage : std::stol(page);
				rec.id = std::stol(id);
			}
			std::wstring raw = _toks[def.first].text;
			raw = raw.substr(1, raw.size() >= 2 && raw.back() == L'"' ? raw.size() - 2 : raw.size() - 1);
			std::wstring txt;
			for (size_t c = 0; c < raw.size(); ++c)
			{
				if (raw[c] == L'\\' && c + 1 < raw.size() && raw[c + 1] == L'"') { txt += L'"'; ++c; }
				else txt += raw[c];
			}
			rec.text = txt;
			texts.push_back(rec);
		}

		if (args.size() == 3)
			out = L"readText(" + page + L", " + id + L")";
		else
		{
			// sprintfReadtext always takes five format arguments, unused ones are null
			out = L"sprintfReadtext(" + page + L", " + id;
			for (size_t n = 3; n < 8; ++n)
				out += L", " + (n < args.size() ? renderRange(args[n].first, args[n].second) : std::wstring(L"null"));
			out += L")";
		}
		return true;
	}


	// Splits the tokens between a and b (exclusive) at top level commas.
	std::vector<std::pair<size_t, size_t>> splitElements(size_t a, size_t b) const
	{
		std::vector<std::pair<size_t, size_t>> out;
		int depth = 0;
		size_t start = a;
		for (size_t i = a; i < b; ++i)
		{
			if (_toks[i].kind != STok::Punct) continue;
			const std::wstring& t = _toks[i].text;
			if (t == L"(" || t == L"{" || t == L"[") ++depth;
			else if (t == L")" || t == L"}" || t == L"]") --depth;
			else if (t == L"," && depth == 0)
			{
				out.push_back({ start, i });
				start = i + 1;
			}
		}
		out.push_back({ start, b });
		return out;
	}

	int _arrDepth = 0;			// nesting depth of the inline array being built
	size_t _argStmt = std::wstring::npos;	// statement start of the previous array passed as an argument
	int _argIndex = 0;			// how many were already taken from that statement

	// Builds the statements that fill 'target' from the elements in the braces
	// opened at token 'open' (closed at 'close'). Nested braces use generated variables.
	bool buildArray(const std::wstring& target, size_t open, size_t close, std::wstring& out, size_t& counter)
	{
		bool isTable = is(open, L"[");
		auto elems = splitElements(open + 1, close);
		if (elems.size() == 1 && elems[0].first == elems[0].second)
			elems.clear();
		for (const auto& e : elems)
		{
			if (e.first == e.second)
			{
				arrayError(e.first > 0 ? e.first - 1 : open, L"empty element (extra or trailing comma)");
				return false;
			}
		}
		out += target + (isTable ? L" = tableAlloc(); " : L" = arrayAlloc(" + std::to_wstring(elems.size()) + L"); ");
		auto isWhole = [&](size_t a, size_t b) { return (is(a, L"{") || is(a, L"[")) && matching(a, close) == b - 1; };
		// value expression (or nested literal) -> text usable on the right of '='
		auto value = [&](size_t a, size_t b, std::wstring& text) -> bool
		{
			if (a >= b) { arrayError(a > 0 ? a - 1 : open, L"missing value"); return false; }
			if (isWhole(a, b))
			{
				// nested arrays are copied into their parent as soon as they are built, so one shared
				// variable per nesting depth is enough ($VarGen.Nested.1, $VarGen.Nested.2, ...)
				std::wstring tmp = L"$VarGen.Nested." + std::to_wstring(_arrDepth + 1);
				++_arrDepth;
				bool built = buildArray(tmp, a, b - 1, out, counter);
				--_arrDepth;
				if (!built)
					return false;
				text = tmp;
				return true;
			}
			for (size_t t = a; t < b; ++t)
				if (is(t, L"{")) { arrayError(t, L"'{' is only allowed as a whole element"); return false; }
			text = renderRange(a, b);
			return true;
		};
		for (size_t n = 0; n < elems.size(); ++n)
		{
			size_t a = elems[n].first, b = elems[n].second;
			std::wstring slot, text;
			if (isTable)
			{
				// key : value  (first top level colon)
				size_t colon = std::wstring::npos;
				int depth = 0;
				for (size_t t = a; t < b; ++t)
				{
					if (_toks[t].kind != STok::Punct) continue;
					const std::wstring& p = _toks[t].text;
					if (p == L"(" || p == L"{" || p == L"[") ++depth;
					else if (p == L")" || p == L"}" || p == L"]") --depth;
					else if (p == L":" && depth == 0) { colon = t; break; }
				}
				if (colon == std::wstring::npos)
				{
					arrayError(a, L"table entry needs a key and a value, written \"key\": value");
					return false;
				}
				if (colon == a)
				{
					arrayError(a, L"table entry is missing its key");
					return false;
				}
				for (size_t t = a; t < colon; ++t)
					if (is(t, L"{") || is(t, L"[")) { arrayError(t, L"a table key cannot be an array or table"); return false; }
				slot = target + L"[" + renderRange(a, colon) + L"]";
				if (!value(colon + 1, b, text))
					return false;
			}
			else
			{
				slot = target + L"[" + std::to_wstring(n) + L"]";
				if (!value(a, b, text))
					return false;
			}
			out += slot + L" = " + text + L"; ";
		}
		return true;
	}

	// "$target = { a, b, c };"  ->  "$target = arrayAlloc(3); $target[0] = a; ..."
	size_t doInlineArray(size_t eq, size_t limit, std::vector<SEdit>& edits)
	{
		// ignore ==, !=, <=, >=, += etc.
		if (eq > 0 && _toks[eq - 1].kind == STok::Punct && _toks[eq - 1].end == _toks[eq].pos)
		{
			const std::wstring& p = _toks[eq - 1].text;
			if (p == L"=" || p == L"!" || p == L"<" || p == L">" || p == L"+" || p == L"-" || p == L"*" || p == L"/")
				return std::wstring::npos;
		}
		size_t open = eq + 1;
		size_t close = matching(open, limit);
		if (close == std::wstring::npos)
		{
			arrayError(open, L"missing closing '}'");
			return std::wstring::npos;
		}
		// the target: tokens back to the previous statement boundary
		size_t ts = eq;
		while (ts > 0 && !(is(ts - 1, L";") || is(ts - 1, L"{") || is(ts - 1, L"}") || is(ts - 1, L":")))
			--ts;
		size_t stmtEnd = is(close + 1, L";") ? close + 1 : close;
		size_t blankFrom = ts == eq ? eq : ts;
		auto fail = [&]() { edits.push_back({ _toks[blankFrom].pos, _toks[stmtEnd].end, L"" }); return stmtEnd; };
		if (ts == eq)
		{
			arrayError(eq, L"missing target before '='");
			return fail();
		}
		bool ok = _toks[ts].kind == STok::Var;
		for (size_t t = ts + 1; ok && t < eq; )
		{
			if (!is(t, L"[")) { ok = false; break; }
			size_t m = matching(t, eq);
			if (m == std::wstring::npos) { ok = false; break; }
			t = m + 1;
		}
		if (!ok)
		{
			arrayError(ts, L"an inline array or table can only be assigned to a variable or array element, as a statement of its own (inside a { } block when after if/else/while)");
			return fail();
		}
		if (!is(close + 1, L";"))
		{
			arrayError(close, L"missing ';' after the inline array or table");
			return fail();
		}
		std::wstring target = _text.substr(_toks[ts].pos, _toks[eq - 1].end - _toks[ts].pos);
		size_t counter = 0;
		std::wstring out;
		// elements may use the target itself, so build into a temporary then assign
		bool usesTarget = false;
		for (size_t t = open + 1; t < close; ++t)
			if (_toks[t].kind == STok::Var && _toks[ts].kind == STok::Var && _toks[t].text == _toks[ts].text)
				usesTarget = true;
		std::wstring tmpName = L"$array_" + std::to_wstring(_toks[ts].line) + L"_" + std::to_wstring(_toks[ts].col);
		if (!buildArray(usesTarget ? tmpName : target, open, close, out, counter))
			return fail();
		if (usesTarget)
			out += target + L" = " + tmpName + L"; ";
		while (!out.empty() && out.back() == L' ') out.pop_back();
		edits.push_back({ _toks[ts].pos, _toks[close + 1].end, out });
		return close + 1;
	}

	// f(a, { 1, 2 })  /  f([ "k": 1 ])  ->  the literal is built into a generated variable just before the
	// statement and the variable is passed instead
	size_t doArgArray(size_t open, size_t limit, std::vector<SEdit>& edits)
	{
		size_t close = matching(open, limit);
		if (close == std::wstring::npos)
		{
			arrayError(open, is(open, L"{") ? L"missing closing '}'" : L"missing closing ']'");
			return std::wstring::npos;
		}
		// start of the statement holding the call (literals already passed over are skipped)
		size_t ts = open;
		while (ts > 0)
		{
			size_t pv = ts - 1;
			if (is(pv, L";") || is(pv, L":"))
				break;
			if (is(pv, L"}") || is(pv, L"]"))
			{
				size_t m = matchingBack(pv, 0);
				bool literal = m != std::wstring::npos && m > 0 && (is(m - 1, L"(") || is(m - 1, L",") || is(m - 1, L"="));
				if (m == std::wstring::npos || (is(pv, L"}") && !literal))
					break;
				ts = m;
				continue;
			}
			if (is(pv, L"{"))
				break;
			ts = pv;
		}
		if (close + 1 >= _toks.size() || !(is(close + 1, L",") || is(close + 1, L")")))
		{
			arrayError(close + 1 < _toks.size() ? close + 1 : close, L"expected ',' or ')' after the inline array or table argument");
			edits.push_back({ _toks[open].pos, _toks[close].end, L"null" });
			return close;
		}
		auto reject = [&](const wchar_t* why)
		{
			arrayError(open, why);
			edits.push_back({ _toks[open].pos, _toks[close].end, L"null" });
			return close;
		};
		if (_toks[ts].kind == STok::Ident)
		{
			const std::wstring& w = _toks[ts].text;
			if (w == L"while" || w == L"whilenot")
				return reject(L"an inline array or table cannot be used inside a while condition, assign it to a variable first");
			if (w == L"else" || w == L"switch" || w == L"case" || w == L"default")
				return reject(L"an inline array or table argument needs a statement of its own, assign it to a variable first");
		}
		// The array lives only for this statement, so $VarGen.Array.N is shared by every statement (N counts
		// the arrays passed in the same statement). A loop macro such as foreach keeps its array for the
		// whole loop, so it gets its own variable.
		bool loopMacro = false;
		if (_toks[ts].kind == STok::Ident && _data && is(ts + 1, L"("))
		{
			const MacroData* m = _data->findMacro(_toks[ts].text);
			loopMacro = m && m->hasBlock;
		}
		if (ts != _argStmt)
		{
			_argStmt = ts;
			_argIndex = 0;
		}
		std::wstring tmp = loopMacro
			? L"$array_" + std::to_wstring(_toks[open].line) + L"_" + std::to_wstring(_toks[open].col)
			: L"$VarGen.Array." + std::to_wstring(++_argIndex);
		std::wstring out;
		size_t counter = 0;
		if (!buildArray(tmp, open, close, out, counter))
		{
			edits.push_back({ _toks[open].pos, _toks[close].end, L"null" });
			return close;
		}
		while (!out.empty() && out.back() == L' ') out.pop_back();
		edits.push_back({ _toks[ts].pos, _toks[ts].pos, out + L" " });
		edits.push_back({ _toks[open].pos, _toks[close].end, tmp });
		return close;
	}

	void scan(size_t from, size_t to, std::vector<SEdit>& edits)
	{
		for (size_t i = from; i < to; ++i)
		{
			if (isTCall(i))
			{
				size_t e = i;
				std::wstring r;
				bool ok = renderTCall(i, e, r);
				if (e > i && e < _toks.size())
					edits.push_back({ _toks[i].pos, _toks[e].end, ok ? r : std::wstring(L"null") });
				i = e > i ? e : i;
				continue;
			}
			if ((is(i, L"{") || is(i, L"[")) && i > 0 && (is(i - 1, L"(") || is(i - 1, L",")))
			{
				size_t endTok = doArgArray(i, to, edits);
				if (endTok != std::wstring::npos)
					i = endTok;
				continue;
			}
			if (is(i, L"=") && (is(i + 1, L"{") || is(i + 1, L"[")) && i + 1 < to)
			{
				size_t endTok = doInlineArray(i, to, edits);
				if (endTok != std::wstring::npos)
					i = endTok;
				continue;
			}
			if (!isIdent(i, L"switch") || !is(i + 1, L"("))
				continue;
			if (i > 0 && (is(i - 1, L"->") || is(i - 1, L".") || is(i - 1, L"::")))
				continue;
			size_t endTok = doSwitch(i, to, edits);
			if (endTok == std::wstring::npos)
				return;		// unterminated, nothing more can be translated
			i = endTok;
		}
	}

	void blank(size_t firstTok, size_t lastTok, std::vector<SEdit>& edits)
	{
		edits.push_back({ _toks[firstTok].pos, _toks[lastTok].end, L"" });
	}

	bool isLoopIntro(size_t closeParen, size_t limit) const
	{
		// closeParen is a ')' - look at the word before its '('
		size_t open = matchingBack(closeParen, limit);
		if (open == std::wstring::npos || open == 0 || _toks[open - 1].kind != STok::Ident)
			return false;
		const std::wstring& name = _toks[open - 1].text;
		if (name == L"while" || name == L"whilenot")
			return true;
		if (_data)
		{
			const MacroData* m = _data->findMacro(name);
			if (m && m->hasBlock)
				return true;
		}
		return false;
	}

	// true if the break at 'b' is inside a loop that is itself inside [rs, b)
	bool breakInsideLoop(size_t b, size_t rs) const
	{
		// braceless: "while (x) break;"
		if (b > rs && is(b - 1, L")") && isLoopIntro(b - 1, rs))
			return true;
		int depth = 0;
		for (size_t k = b; k-- > rs; )
		{
			if (is(k, L"}")) ++depth;
			else if (is(k, L"{"))
			{
				if (depth > 0) { --depth; continue; }
				if (k > rs && is(k - 1, L")") && isLoopIntro(k - 1, rs))
					return true;
			}
		}
		return false;
	}

	// Handles the switch whose keyword is at token 'sw'. Returns the index of
	// its closing brace (or of the last token consumed after an error).
	size_t doSwitch(size_t sw, size_t limit, std::vector<SEdit>& outEdits)
	{
		size_t firstTok = sw;
		size_t closeParen = matching(sw + 1, limit);
		if (closeParen == std::wstring::npos)
		{
			error(sw, L"missing ')' after switch expression");
			return std::wstring::npos;
		}
		if (!is(closeParen + 1, L"{") || closeParen + 1 >= limit)
		{
			error(sw, L"missing '{' after switch expression");
			// skip the line to avoid cascades
			blank(sw, closeParen, outEdits);
			return closeParen;
		}
		size_t open = closeParen + 1;
		size_t close = matching(open, limit);
		if (close == std::wstring::npos)
		{
			error(sw, L"switch is missing its closing '}'");
			return std::wstring::npos;
		}

		std::vector<SEdit> edits;
		size_t before = diags.size();

		if (sw > 0 && (is(sw - 1, L")") || isIdent(sw - 1, L"else")))
			error(sw, L"switch must be inside a { } block, not directly after if/else/while");

		// switch value
		std::wstring valueVar;
		std::wstring header;
		bool simpleVar = (closeParen == sw + 3 && _toks[sw + 2].kind == STok::Var && _toks[sw + 2].text.size() > 1 && iswalpha(_toks[sw + 2].text[1]));
		if (closeParen == sw + 2)
			error(sw, L"switch has no expression");
		if (simpleVar)
			valueVar = _toks[sw + 2].text;
		else if (closeParen > sw + 2)
		{
			valueVar = L"$switch_" + std::to_wstring(_toks[sw].line) + L"_" + std::to_wstring(_toks[sw].col);
			header = valueVar + L" = " + renderRange(sw + 2, closeParen) + L";";
		}

		struct Group
		{
			std::vector<std::wstring> values;
			bool   isDefault = false;
			size_t labelStart = 0;	// token
			size_t labelEnd = 0;	// token (the colon)
			size_t bodyStart = 0;
			size_t bodyEnd = 0;
		};
		std::vector<Group> groups;
		std::vector<std::wstring> seen;

		size_t k = open + 1;
		if (k == close)
			error(sw, L"switch has no case");
		else if (!isIdent(k, L"case") && !isIdent(k, L"default"))
			error(k, L"code found before the first case");

		while (k < close && (isIdent(k, L"case") || isIdent(k, L"default")))
		{
			Group g;
			g.labelStart = k;
			while (k < close && (isIdent(k, L"case") || isIdent(k, L"default")))
			{
				if (isIdent(k, L"default"))
				{
					if (!is(k + 1, L":"))
					{
						error(k, L"missing ':' after default");
						k = close;
						break;
					}
					g.isDefault = true;
					g.labelEnd = k + 1;
					k += 2;
				}
				else
				{
					size_t c = k + 1;
					int depth = 0;
					while (c < close)
					{
						if (_toks[c].kind == STok::Punct)
						{
							const std::wstring& t = _toks[c].text;
							if (t == L"(" || t == L"[") ++depth;
							else if (t == L")" || t == L"]") --depth;
							else if (t == L":" && depth == 0) break;
						}
						++c;
					}
					if (c >= close)
					{
						error(k, L"missing ':' after case value");
						k = close;
						break;
					}
					if (c == k + 1)
					{
						error(k, L"case has no value");
						k = c + 1;
						g.labelEnd = c;
						continue;
					}
					std::wstring val = renderRange(k + 1, c);
					std::wstring norm;
					for (size_t t = k + 1; t < c; ++t)
						norm += _toks[t].text;
					if (std::find(seen.begin(), seen.end(), norm) != seen.end())
						warn(k, norm);
					else
						seen.push_back(norm);
					g.values.push_back(val);
					g.labelEnd = c;
					k = c + 1;
				}
			}
			if (k >= close && g.labelEnd == 0)
				break;
			// body: until the next case/default at depth 0
			g.bodyStart = k;
			int depth = 0;
			size_t e = k;
			while (e < close)
			{
				if (_toks[e].kind == STok::Punct)
				{
					const std::wstring& t = _toks[e].text;
					if (t == L"(" || t == L"{" || t == L"[") ++depth;
					else if (t == L")" || t == L"}" || t == L"]") --depth;
				}
				else if (depth == 0 && _toks[e].kind == STok::Ident && (_toks[e].text == L"case" || _toks[e].text == L"default")
					&& e > 0 && (is(e - 1, L";") || is(e - 1, L"}") || is(e - 1, L":") || is(e - 1, L"{")))
					break;
				++e;
			}
			g.bodyEnd = e;
			groups.push_back(g);
			k = e;
		}

		// validate each group
		bool anyCase = false;
		for (size_t gi = 0; gi < groups.size(); ++gi)
		{
			Group& g = groups[gi];
			if (!g.values.empty()) anyCase = true;
			if (g.isDefault && gi + 1 != groups.size())
				error(g.labelStart, L"default must be the last block of the switch");

			// nested switches first, so their breaks are marked as handled
			scan(g.bodyStart, g.bodyEnd, edits);

			// first top-level break
			size_t brk = std::wstring::npos;
			{
				int depth = 0;
				for (size_t t = g.bodyStart; t < g.bodyEnd; ++t)
				{
					if (_toks[t].kind == STok::Punct)
					{
						const std::wstring& s = _toks[t].text;
						if (s == L"(" || s == L"{" || s == L"[") ++depth;
						else if (s == L")" || s == L"}" || s == L"]") --depth;
					}
					else if (depth == 0 && isIdent(t, L"break") && !_toks[t].done && is(t + 1, L";")
						&& (t == g.bodyStart || is(t - 1, L";") || is(t - 1, L"}") || is(t - 1, L"{")))
					{
						brk = t;
						break;
					}
				}
			}
			bool hasTerminal = g.bodyEnd >= g.bodyStart + 2 && isIdent(g.bodyEnd - 2, L"break") && is(g.bodyEnd - 1, L";");
			if (brk != std::wstring::npos && !(hasTerminal && brk == g.bodyEnd - 2))
			{
				_toks[brk].done = true;
				error(brk + 2 < g.bodyEnd ? brk + 2 : brk, L"code found between 'break;' and the next case");
			}
			else if (!hasTerminal)
				error(g.labelEnd, L"case block does not end with 'break;'");
			else
			{
				_toks[g.bodyEnd - 2].done = true;
				blank(g.bodyEnd - 2, g.bodyEnd - 1, edits);
			}

			// any other break inside the body would break an enclosing loop once converted
			for (size_t t = g.bodyStart; t < g.bodyEnd; ++t)
			{
				if (!isIdent(t, L"break") || _toks[t].done)
					continue;
				_toks[t].done = true;
				if (!breakInsideLoop(t, g.bodyStart))
					error(t, L"'break' inside a case must be the last statement of the case (it is not inside a loop)");
			}
		}
		if (!anyCase && diags.size() == before)
			error(sw, L"switch has no case");

		if (diags.size() != before)
		{
			// at least one real error - drop the whole switch to avoid cascading errors
			bool realError = false;
			for (size_t d = before; d < diags.size(); ++d)
				if (!diags[d].warning) realError = true;
			if (realError)
			{
				blank(firstTok, close, outEdits);
				return close;
			}
		}

		// build the replacement
		edits.push_back({ _toks[sw].pos, _toks[open].end, header });
		for (size_t gi = 0; gi < groups.size(); ++gi)
		{
			const Group& g = groups[gi];
			std::wstring text;
			if (gi > 0)
				text = L"} ";
			if (g.isDefault)
				text += (gi == 0) ? L"if (1 == 1) {" : L"else {";
			else
			{
				std::wstring cond;
				for (const auto& v : g.values)
				{
					if (!cond.empty()) cond += L" || ";
					cond += valueVar + L" == " + v;
				}
				text += (gi == 0) ? L"if (" : L"else if (";
				text += cond + L") {";
			}
			edits.push_back({ _toks[g.labelStart].pos, _toks[g.labelEnd].end, text });
		}
		outEdits.insert(outEdits.end(), edits.begin(), edits.end());
		return close;
	}
};

// Reads the "#datahint "key" Type [value]" lines of a file, and of the files it includes (so the
// hints are known before the file is translated or parsed). The lines of the file itself are
// blanked, they produce no code.
void CScriptParser::_scanDataHints(const std::wstring& filename, std::vector<std::wstring>& lines, std::set<std::wstring>& visited, bool diagnose)
{
	auto lower = [](std::wstring v) { for (auto& c : v) c = static_cast<wchar_t>(towlower(c)); return v; };

	for (size_t li = 0; li < lines.size(); ++li)
	{
		const std::wstring orig = lines[li];
		size_t st = orig.find_first_not_of(L" \t");
		if (st == std::wstring::npos || orig[st] != L'#')
			continue;

		// follow includes
		if (orig.compare(st, 8, L"#include") == 0)
		{
			size_t q1 = orig.find(L'"', st + 8);
			size_t q2 = q1 == std::wstring::npos ? q1 : orig.find(L'"', q1 + 1);
			if (q2 == std::wstring::npos)
				continue;
			std::wstring name = orig.substr(q1 + 1, q2 - q1 - 1);
			std::wstring path = resolveInclude(name, filename);
			if (path.empty())
				path = name;
			if (!visited.insert(path).second)
				continue;
			WIFSTREAM_OPEN(inc, path);
			if (!inc.is_open())
				continue;
			std::vector<std::wstring> incLines;
			std::wstring l;
			while (std::getline(inc, l))
				incLines.push_back(l);
			inc.close();
			_scanDataHints(path, incLines, visited, false);
			continue;
		}

		if (orig.compare(st, 9, L"#datahint") != 0)
			continue;
		size_t p = st + 9;
		if (p < orig.size() && orig[p] != L' ' && orig[p] != L'\t')
			continue;
		if (diagnose)
			lines[li].clear();

		auto fail = [&](size_t col, const std::wstring& msg)
		{
			if (!diagnose)
				return;
			SwitchDiag sd;
			sd.isWarning = false;
			sd.kind = 4;
			sd.line = li + 1;
			sd.col = col;
			sd.endCol = orig.size() > col ? orig.size() : col + 1;
			sd.file = filename;
			sd.lineText = orig;
			sd.data = msg;
			_switchDiags.push_back(sd);
		};
		auto skipWs = [&]() { while (p < orig.size() && (orig[p] == L' ' || orig[p] == L'\t' || orig[p] == L'\r')) ++p; };

		skipWs();
		if (p >= orig.size() || orig[p] != L'"')
		{
			fail(p < orig.size() ? p : st, L"#datahint needs the data key in double quotes, e.g. #datahint \"guilds.config\" Table");
			continue;
		}
		size_t keyEnd = orig.find(L'"', p + 1);
		if (keyEnd == std::wstring::npos)
		{
			fail(p, L"#datahint is missing the closing quote of the key");
			continue;
		}
		std::wstring key = orig.substr(p + 1, keyEnd - p - 1);
		p = keyEnd + 1;
		skipWs();

		// data types, separated by |
		size_t tb = p;
		while (p < orig.size() && orig[p] != L' ' && orig[p] != L'\t' && orig[p] != L'\r' && orig[p] != L'"' && !(orig[p] == L'/' && p + 1 < orig.size() && orig[p + 1] == L'/'))
			++p;
		std::wstring typeText = orig.substr(tb, p - tb);
		if (typeText.empty())
		{
			fail(tb < orig.size() ? tb : st, L"#datahint needs a data type after the key, e.g. Table, Number, String or Sector");
			continue;
		}
		static const DataTypes known[] = { DataTypes::Null, DataTypes::Unknown, DataTypes::Number, DataTypes::String, DataTypes::Ship,
			DataTypes::Station, DataTypes::Sector, DataTypes::Ware, DataTypes::Race, DataTypes::StationSerial, DataTypes::ObjectClass,
			DataTypes::TransportClass, DataTypes::Relation, DataTypes::Object, DataTypes::ObjectCommand, DataTypes::FlightReturn,
			DataTypes::DataType, DataTypes::Array, DataTypes::Quest, DataTypes::Wing, DataTypes::WingCommand, DataTypes::Passenger,
			DataTypes::Agent, DataTypes::AgentCommand, DataTypes::Table, DataTypes::Merchant, DataTypes::Dealer, DataTypes::CarrierRole,
			DataTypes::CommandMenu, DataTypes::GalaxySubType, DataTypes::MainType, DataTypes::Time, DataTypes::XMLData };
		DataHint hint;
		bool typeOk = true;
		size_t tp = 0;
		while (typeOk && tp <= typeText.size())
		{
			size_t bar = typeText.find(L'|', tp);
			std::wstring one = typeText.substr(tp, bar == std::wstring::npos ? std::wstring::npos : bar - tp);
			tp = bar == std::wstring::npos ? typeText.size() + 1 : bar + 1;
			std::wstring want = lower(one);
			if (want == L"any")
			{
				hint.types.insert(DataTypes::Unknown);
				continue;
			}
			// friendly names for the types that are named differently in the game data
			if (want == L"number" || want == L"int" || want == L"bool" || want == L"boolean")
				want = L"integer";
			else if (want == L"ship")
				want = L"shipobject";
			else if (want == L"station")
				want = L"stationobject";
			else if (want == L"text")
				want = L"string";
			bool matched = false;
			for (DataTypes dt : known)
			{
				auto clean = [&](std::wstring v)
				{
					v = lower(v);
					v.erase(std::remove(v.begin(), v.end(), L' '), v.end());
					return v;
				};
				std::wstring name = clean(_data->getDataTypeName(dt));
				std::wstring code = clean(_data->getDataTypeCode(dt));
				std::wstring shortCode = code.compare(0, 9, L"datatype_") == 0 ? code.substr(9) : code;
				if (want == name || (!code.empty() && (want == code || want == shortCode)))
				{
					hint.types.insert(dt);
					matched = true;
					break;
				}
			}
			if (!matched)
			{
				fail(tb, L"unknown data type '" + one + L"' in #datahint");
				typeOk = false;
			}
		}
		if (!typeOk)
			continue;

		// the optional value
		skipWs();
		bool bad = false;
		if (p < orig.size() && orig[p] == L'"')
		{
			size_t ve = orig.find(L'"', p + 1);
			if (ve == std::wstring::npos)
			{
				fail(p, L"#datahint is missing the closing quote of the value");
				bad = true;
			}
			else
			{
				hint.hasValue = true;
				hint.text = orig.substr(p + 1, ve - p - 1);
				p = ve + 1;
			}
		}
		else if (p < orig.size() && (iswdigit(orig[p]) || orig[p] == L'-'))
		{
			size_t vb = p;
			if (orig[p] == L'-') ++p;
			size_t digits = p;
			while (p < orig.size() && iswdigit(orig[p])) ++p;
			if (p == digits || p - digits > 9)
			{
				fail(vb, L"the #datahint value must be a number of up to 9 digits or a string in double quotes");
				bad = true;
			}
			else
			{
				hint.hasValue = true;
				hint.numeric = true;
				hint.text = orig.substr(vb, p - vb);
				hint.number = std::stol(hint.text);
			}
		}
		if (bad)
			continue;
		skipWs();
		if (p < orig.size() && !(orig[p] == L'/' && p + 1 < orig.size() && orig[p + 1] == L'/'))
		{
			fail(p, L"unexpected text after the #datahint");
			continue;
		}

		auto found = _dataHints.find(key);
		if (found == _dataHints.end())
			_dataHints[key] = hint;
		else if (diagnose)
		{
			const DataHint& old = found->second;
			if (old.types != hint.types || old.hasValue != hint.hasValue || old.text != hint.text)
			{
				SwitchDiag sd;
				sd.isWarning = true;
				sd.kind = 5;
				sd.line = li + 1;
				sd.col = st;
				sd.endCol = orig.size();
				sd.file = filename;
				sd.lineText = orig;
				sd.data = key;
				_switchDiags.push_back(sd);
			}
		}
	}
}

const CScriptParser::DataHint* CScriptParser::_findDataHint(const BaseParse* keyArg) const
{
	if (!keyArg || keyArg->type() != ParseType::String || _dataHints.empty())
		return nullptr;
	std::wstring key = keyArg->data();
	if (key.size() >= 2 && key.front() == L'"' && key.back() == L'"')
		key = key.substr(1, key.size() - 2);
	auto found = _dataHints.find(key);
	return found == _dataHints.end() ? nullptr : &found->second;
}

bool CScriptParser::loadSourceLines(const std::wstring& filename, std::vector<std::wstring>& lines)
{
	WIFSTREAM_OPEN(infile, filename);
	if (!infile.is_open())
		return false;
	lines.clear();
	std::wstring line;
	bool hasSwitch = false;
	while (std::getline(infile, line))
	{
		lines.push_back(line);
		if (!hasSwitch && (line.find(L"switch") != std::wstring::npos || line.find(L'{') != std::wstring::npos || line.find(L"T(") != std::wstring::npos || line.find(L"T (") != std::wstring::npos))
			hasSwitch = true;
	}
	infile.close();

	// "#datahint" lines (also from the included files): what data::get("key") returns
	{
		std::set<std::wstring> visited;
		visited.insert(filename);
		// files given with --include on the command line (top-level script only)
		if (!_globalIncludes.empty() && _currentFile.size() <= 1)
		{
			std::vector<std::wstring> incLines;
			for (const auto& g : _globalIncludes)
				incLines.push_back(L"#include \"" + g + L"\"");
			_scanDataHints(filename, incLines, visited, true);
		}
		_scanDataHints(filename, lines, visited, true);
	}

	// "#text <page> <id> "text"" directives: they only add a default text for --text export
	// and produce no code, so the line is blanked.
	for (size_t li = 0; li < lines.size(); ++li)
	{
		const std::wstring orig = lines[li];
		size_t st = orig.find_first_not_of(L" \t");
		if (st == std::wstring::npos || orig.compare(st, 5, L"#text") != 0)
			continue;
		size_t p = st + 5;
		if (p < orig.size() && orig[p] != L' ' && orig[p] != L'\t')
			continue;
		lines[li].clear();

		auto diag = [&](bool warning, int kind, size_t col, const std::wstring& msg)
		{
			SwitchDiag sd;
			sd.isWarning = warning;
			sd.kind = kind;
			sd.line = li + 1;
			sd.col = col;
			sd.endCol = orig.size() > col ? orig.size() : col + 1;
			sd.file = filename;
			sd.lineText = orig;
			sd.data = msg;
			_switchDiags.push_back(sd);
		};
		auto skipWs = [&]() { while (p < orig.size() && (orig[p] == L' ' || orig[p] == L'\t' || orig[p] == L'\r')) ++p; };
		auto number = [&](long& v) -> bool
		{
			skipWs();
			size_t b = p;
			v = 0;
			while (p < orig.size() && orig[p] >= L'0' && orig[p] <= L'9' && p - b < 9) { v = v * 10 + (orig[p] - L'0'); ++p; }
			return p > b && !(p < orig.size() && orig[p] >= L'0' && orig[p] <= L'9');
		};
		long page = 0, id = 0;
		if (!number(page) || !number(id))
		{
			diag(false, 3, st, L"#text needs a page number and a text number, e.g. #text 1000 12 \"text\"");
			continue;
		}
		skipWs();
		if (p >= orig.size() || orig[p] != L'"')
		{
			diag(false, 3, p < orig.size() ? p : st, L"#text needs the text in double quotes, e.g. #text 1000 12 \"text\"");
			continue;
		}
		++p;
		std::wstring txt;
		bool closed = false;
		while (p < orig.size())
		{
			if (orig[p] == L'\\' && p + 1 < orig.size() && orig[p + 1] == L'"') { txt += L'"'; p += 2; continue; }
			if (orig[p] == L'"') { closed = true; ++p; break; }
			txt += orig[p++];
		}
		if (!closed)
		{
			diag(false, 3, st, L"#text is missing the closing quote");
			continue;
		}
		skipWs();
		if (p < orig.size() && !(orig[p] == L'/' && p + 1 < orig.size() && orig[p + 1] == L'/'))
		{
			diag(false, 3, p, L"unexpected text after the #text string");
			continue;
		}
		auto key = std::make_pair(page, id);
		auto found = _textEntries.find(key);
		if (found == _textEntries.end())
		{
			TextEntry te;
			te.text = txt;
			te.file = filename;
			te.line = li + 1;
			_textEntries[key] = te;
		}
		else if (found->second.text != txt)
			diag(true, 2, st, std::to_wstring(page) + L"," + std::to_wstring(id));
	}

	if (!hasSwitch)
		return true;

	std::wstring text;
	for (size_t i = 0; i < lines.size(); ++i)
	{
		text += lines[i];
		text += L'\n';
	}
	SwitchTranslator tr(text, _data);
	for (const auto& h : _dataHints)
		if (h.second.numeric)
			tr.pageKeys[h.first] = h.second.number;
	std::wstring out = tr.run();

	for (const auto& r : tr.texts)
	{
		const SToken& t = tr.tokens()[r.tok];
		SwitchDiag sd;
		sd.isWarning = true;
		sd.line = t.line;
		sd.col = t.col;
		sd.endCol = t.col + 1;
		sd.file = filename;
		sd.lineText = (t.line >= 1 && t.line <= lines.size()) ? lines[t.line - 1] : L"";
		if (!r.literal)
		{
			if (_textExport)
			{
				sd.kind = 3;
				sd.data = r.pageStr + L", " + r.idStr;
				_switchDiags.push_back(sd);
			}
			continue;
		}
		auto key = std::make_pair(r.page, r.id);
		auto found = _textEntries.find(key);
		if (found == _textEntries.end())
		{
			TextEntry te;
			te.text = r.text;
			te.file = filename;
			te.line = t.line;
			_textEntries[key] = te;
		}
		else if (found->second.text != r.text)
		{
			sd.kind = 2;
			sd.data = std::to_wstring(r.page) + L"," + std::to_wstring(r.id);
			_switchDiags.push_back(sd);
		}
	}

	for (const auto& d : tr.diags)
	{
		const SToken& t = tr.tokens()[d.tok];
		SwitchDiag sd;
		sd.isWarning = d.warning;
		sd.kind = d.kind;
		sd.line = t.line;
		sd.col = t.col;
		sd.endCol = t.col + (t.end - t.pos);
		sd.file = filename;
		sd.lineText = (t.line >= 1 && t.line <= lines.size()) ? lines[t.line - 1] : L"";
		sd.data = d.data;
		_switchDiags.push_back(sd);
	}

	// split back into lines
	std::vector<std::wstring> before = lines;
	std::vector<std::wstring> result;
	size_t p = 0;
	while (p < out.size() && result.size() < lines.size())
	{
		size_t e = out.find(L'\n', p);
		if (e == std::wstring::npos) e = out.size();
		result.push_back(out.substr(p, e - p));
		p = e + 1;
	}
	while (result.size() < lines.size())
		result.push_back(L"");
	lines = result;
	// remember the source of the lines that were rewritten, errors show that instead of the expanded code
	for (size_t i = 0; i < lines.size() && i < before.size(); ++i)
	{
		auto key = std::make_pair(filename, i + 1);
		if (before[i] != lines[i])
			s_originalLines[key] = before[i];
		else
			s_originalLines.erase(key);
	}
	return true;
}

std::map<std::pair<std::wstring, size_t>, std::wstring> CScriptParser::s_originalLines;

// Replaces the text of a line that the translator rewrote (inline arrays/tables, switch, T(), ...) by the line as
// written in the source. 'col' is moved to the matching place: unchanged text before or after the rewritten part
// keeps its position, anything inside it points at the start of the rewritten part.
void CScriptParser::mapToOriginal(const std::wstring& file, size_t line, std::wstring& text, size_t& col)
{
	auto found = s_originalLines.find(std::make_pair(file, line));
	if (found == s_originalLines.end() || found->second == text)
		return;
	const std::wstring& o = found->second;
	size_t pre = 0;
	while (pre < o.size() && pre < text.size() && o[pre] == text[pre]) ++pre;
	size_t suf = 0;
	while (suf < o.size() - pre && suf < text.size() - pre && o[o.size() - 1 - suf] == text[text.size() - 1 - suf]) ++suf;
	if (col < pre)
		;
	else if (col <= text.size() && text.size() - col <= suf)
		col = o.size() - (text.size() - col);
	else
		col = pre;
	text = o;
}

void CScriptParser::flushSwitchDiagnostics()
{
	std::vector<SwitchDiag> diags;
	diags.swap(_switchDiags);
	for (const auto& d : diags)
	{
		ParseKeyword stub(d.lineText, d.data);
		stub.setLinePosition(d.line);
		stub.setFile(d.file);
		stub.setPosition(d.col, d.endCol);
		stub.setData(d.data);
		if (d.isWarning)
		{
			ParseWarnings wt = d.kind == 2 ? ParseWarnings::TextConflict : d.kind == 3 ? ParseWarnings::TextNotConstant : d.kind == 5 ? ParseWarnings::DataHintConflict : ParseWarnings::DuplicateCase;
			Warnings& w = _addWarning(wt, &stub);
			if (w.data.empty())
				w.data.push_back(d.data);
		}
		else
			_addError(d.kind == 1 ? ParseErrors::InvalidInlineArray : d.kind == 3 ? ParseErrors::InvalidText : d.kind == 4 ? ParseErrors::InvalidDataHint : ParseErrors::InvalidSwitch, &stub);
	}
}

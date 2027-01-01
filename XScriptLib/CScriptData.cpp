#include "pch.h"
#include "CScriptData.h"
#include "ParseArguments.h"

#include "ScriptDataReader.h"
#include "Messages.h"
#include "XScriptLib.h"
#include <iostream>
#include <algorithm>
#include <unordered_set>

using namespace XScript;

ConstantData::ConstantData() : _type(DataTypes::Constant), _id(-1), _subtype(DataTypes::Unknown), _pGroup(NULL)
{

}

ConstantData::ConstantData(DataTypes type, const std::wstring& name, unsigned int id, DataTypes subtype) : _type(type), _name(name), _id(id), _subtype(subtype), _pGroup(NULL)
{

}

ConstantData::ConstantData(DataTypes type, const std::wstring& name, unsigned int id, ConstGroup* group, DataTypes subtype) : _type(type), _name(name), _id(id), _subtype(subtype), _pGroup(group)
{

}

void ConstantData::setGroup(ConstGroup* group)
{
	_pGroup = group;
}

void ConstantData::setStrData(const std::wstring& data)
{
	_strData = data;
}

const std::wstring& ConstantData::strData() const
{
	return _strData;
}

ConstGroup* ConstantData::group() const
{
	return _pGroup;
}

DataTypes ConstantData::type() const
{
	return _type;
}

DataTypes ConstantData::subtype() const
{
	return _subtype;
}

unsigned int ConstantData::id() const
{
	return _id;
}


//####///////////////////////////////////////////////////////////////////////////////////////////////////////////////

Properties::Properties() :
	_getter(0),
	_setter(0)
{

}

Properties::Properties(unsigned int getter, unsigned int setter, const std::wstring& desc) :
	_getter(getter),
	_setter(setter),
	_description(desc)
{

}
unsigned int Properties::getter() const
{
	return _getter;
}
unsigned int Properties::setter() const
{
	return _setter;
}

const std::wstring& Properties::description() const
{
	return _description;
}


//####///////////////////////////////////////////////////////////////////////////////////////////////////////////////

CScriptData::CScriptData() : _elseCommand(5),
_endCommand(4),
_returnCommand(103),
_continueCommand(6),
_expressionCommand(104),
_hiddenGotoCommand(112),
_breakCommand(7),
_defineLabelCommand(101),
_gotoCommand(100),
_gosubCommand(1167)
{

	// register all internal functions
	_internalFunctions[L"SetArgument"] = InternalFunctions::SetArguments;
	_internalFunctions[L"SetDescription"] = InternalFunctions::SetDescription;
	_internalFunctions[L"SetVersion"] = InternalFunctions::SetVersion;
	_internalFunctions[L"SetCommand"] = InternalFunctions::SetCommand;

	_internalFunctionLookup.resize(static_cast<unsigned int>(InternalFunctions::Max));
	_internalFunctionLookup[static_cast<unsigned int>(InternalFunctions::SetArguments)] = L"SetArgument";
	_internalFunctionLookup[static_cast<unsigned int>(InternalFunctions::SetDescription)] = L"SetDescription";
	_internalFunctionLookup[static_cast<unsigned int>(InternalFunctions::SetVersion)] = L"SetVersion";
	_internalFunctionLookup[static_cast<unsigned int>(InternalFunctions::SetCommand)] = L"SetCommand";
}

CScriptData::~CScriptData()
{

}

const GameData& CScriptData::gameData() const
{
	return _gameData;
}

const Function* CScriptData::getFunction(unsigned int id) const
{
	if (id >= _functionData.size())
		return NULL;
	return &_functionData[id];
}

InternalFunctions CScriptData::findInternalFunction(const std::wstring& function) const
{
	auto itr = _internalFunctions.find(function);
	if (itr != _internalFunctions.end())
		return itr->second;

	return InternalFunctions::Unknown;
}

const Function* CScriptData::findGlobalFunction(const std::wstring& function) const
{
	auto itr = _globalFunctions.find(function);
	if (itr != _globalFunctions.end())
		return &_functionData[itr->second];

	return NULL;
}

const Function* CScriptData::findBestGlobalFunction(const std::wstring& function, int argCount, const ParseArguments* args) const
{
	// Helper: score how well a function's argument pardefs match the provided parse arguments.
	// Higher score = better match. Used when arg counts are equal.
	// Rule: CALLNAME pardef (id=7) prefers ParseString; non-CALLNAME prefers non-string.
	static constexpr int PARDEF_CALLNAME = 7;
	auto scoreFunction = [&](const Function* f) -> int
		{
			if (!args) return 0;
			int score = 0;
			int checkCount = (std::min)(static_cast<int>(args->count()), static_cast<int>(f->arguments.size()));
			for (int ai = 0; ai < checkCount; ai++)
			{
				const BaseParse* arg = args->get(ai);
				bool isCallName = (static_cast<int>(f->arguments[ai].pardef) == PARDEF_CALLNAME);
				bool isString = (arg->type() == ParseType::String);
				if (isCallName && isString)    score += 2;  // CALLNAME strongly prefers string literal
				else if (isCallName && !isString) score -= 2; // penalise CALLNAME for non-string arg
				else if (!isCallName && isString) score -= 1; // slight penalty for string into normal pardef
			}
			return score;
		};

	auto countArgs = [](const Function* f) -> int {
		int n = 0;
		for (const auto& a : f->arguments)
			if (a.pardef != ParDef::RetVar) n++;
		return n;
		};

	// If there are aliases (overloads) for this name, pick the best match
	auto aliasItr = _functionAliases.find(function);
	if (aliasItr != _functionAliases.end())
	{
		const Function* best = nullptr;
		int bestDiff = INT_MAX;
		int bestScore = INT_MIN;

		auto consider = [&](const Function* f) {
			// Skip object functions — they require $obj->func() and must not
			// be resolved as a plain global call even when aliased.
			// Exception: allowNullObject functions can be called without an object
			// and auto-fill NULL as the ref object.
			if (!f->refObjType.empty() && !f->allowNullObject)
				return;

			int diff = std::abs(countArgs(f) - argCount);
			int score = scoreFunction(f);
			if (diff < bestDiff || (diff == bestDiff && score > bestScore))
			{
				bestDiff = diff;
				bestScore = score;
				best = f;
			}
			};

		for (unsigned int id : aliasItr->second)
			if (id < _functionData.size())
				consider(&_functionData[id]);

		auto primaryItr = _globalFunctions.find(function);
		if (primaryItr != _globalFunctions.end())
			consider(&_functionData[primaryItr->second]);

		if (best)
			return best;
	}

	// Fallback to exact name lookup — but still exclude object functions
	// since we're resolving a global (non-object) call site.
	// Exception: allowNullObject functions are permitted.
	const Function* fallback = findGlobalFunction(function);
	if (fallback && !fallback->refObjType.empty() && !fallback->allowNullObject)
		return nullptr;
	return fallback;
}

void CScriptData::_addNamespaceFunction(const std::wstring& ns, const std::wstring& alias, unsigned int id)
{
	_namespaceFunctions[ns][alias] = id;
	auto& list = _namespaceOverloads[ns][alias];
	if (std::find(list.begin(), list.end(), id) == list.end())
		list.push_back(id);
}

const Function* CScriptData::findNamespaceFunction(const std::wstring& ns, const std::wstring& alias, int argCount) const
{
	if (argCount >= 0)
	{
		auto o1 = _namespaceOverloads.find(ns);
		if (o1 != _namespaceOverloads.end())
		{
			auto o2 = o1->second.find(alias);
			if (o2 != o1->second.end() && o2->second.size() > 1)
			{
				// the overload that takes this many arguments (return variables do not count), else the closest
				const Function* best = nullptr;
				int bestDiff = INT_MAX;
				for (unsigned int id : o2->second)
				{
					if (id >= _functionData.size()) continue;
					const Function* f = &_functionData[id];
					int n = 0;
					for (const auto& a : f->arguments) if (a.pardef != ParDef::RetVar) n++;
					int diff = std::abs(n - argCount);
					if (diff < bestDiff) { bestDiff = diff; best = f; }
				}
				if (best) return best;
			}
		}
	}
	auto nsItr = _namespaceFunctions.find(ns);
	if (nsItr != _namespaceFunctions.end())
	{
		auto fnItr = nsItr->second.find(alias);
		if (fnItr != nsItr->second.end())
			return &_functionData[fnItr->second];
	}
	return nullptr;
}

std::pair<std::wstring, std::wstring> CScriptData::findNamespaceForFunction(unsigned int funcId) const
{
	for (const auto& ns : _namespaceOverloads)
	{
		for (const auto& fn : ns.second)
		{
			if (std::find(fn.second.begin(), fn.second.end(), funcId) != fn.second.end())
				return { ns.first, fn.first };
		}
	}
	for (const auto& ns : _namespaceFunctions)
	{
		for (const auto& fn : ns.second)
		{
			if (fn.second == funcId)
				return { ns.first, fn.first };
		}
	}
	return { L"", L"" };
}

const MacroData* CScriptData::findMacro(const std::wstring& name) const
{
	auto itr = _macros.find(name);
	if (itr != _macros.end())
		return &itr->second;
	return nullptr;
}

const Function* CScriptData::getSpecialGlobalFunction(SpecialFunction func) const
{
	auto itr = _specialFunctions.find(func);
	if (itr != _specialFunctions.end())
		return &_functionData[itr->second];

	return NULL;
}

const Function* CScriptData::findObjectFunction(const std::wstring& function) const
{
	auto itr = _objectFunctions.find(function);
	if (itr != _objectFunctions.end())
		return &_functionData[itr->second];

	return NULL;
}

const Function* CScriptData::findBestObjectFunction(const std::wstring& function, int argCount, const ParseArguments* args) const
{
	// Mirrors findBestGlobalFunction, but for $obj->function() calls — only
	// considers functions that DO require an object (non-empty refObjType),
	// the opposite filter to the global lookup.
	static constexpr int PARDEF_CALLNAME = 7;
	auto scoreFunction = [&](const Function* f) -> int
		{
			if (!args) return 0;
			int score = 0;
			int checkCount = (std::min)(static_cast<int>(args->count()), static_cast<int>(f->arguments.size()));
			for (int ai = 0; ai < checkCount; ai++)
			{
				const BaseParse* arg = args->get(ai);
				bool isCallName = (static_cast<int>(f->arguments[ai].pardef) == PARDEF_CALLNAME);
				bool isString = (arg->type() == ParseType::String);
				if (isCallName && isString)    score += 2;
				else if (isCallName && !isString) score -= 2;
				else if (!isCallName && isString) score -= 1;
			}
			return score;
		};

	auto countArgs = [](const Function* f) -> int {
		int n = 0;
		for (const auto& a : f->arguments)
			if (a.pardef != ParDef::RetVar) n++;
		return n;
		};

	// If there are aliases (overloads) for this name, pick the best match
	auto aliasItr = _functionAliases.find(function);
	if (aliasItr != _functionAliases.end())
	{
		const Function* best = nullptr;
		int bestDiff = INT_MAX;
		int bestScore = INT_MIN;

		auto consider = [&](const Function* f) {
			// Only consider functions that DO require an object — this is the
			// $obj->func() lookup, the inverse of the global-call filter
			if (f->refObjType.empty())
				return;

			int diff = std::abs(countArgs(f) - argCount);
			int score = scoreFunction(f);
			if (diff < bestDiff || (diff == bestDiff && score > bestScore))
			{
				bestDiff = diff;
				bestScore = score;
				best = f;
			}
			};

		for (unsigned int id : aliasItr->second)
			if (id < _functionData.size())
				consider(&_functionData[id]);

		auto primaryItr = _objectFunctions.find(function);
		if (primaryItr != _objectFunctions.end())
			consider(&_functionData[primaryItr->second]);

		if (best)
			return best;
	}

	// Fallback to exact name lookup — but only return it if it actually
	// requires an object; otherwise this isn't a valid $obj-> call target
	const Function* fallback = findObjectFunction(function);
	if (fallback && fallback->refObjType.empty())
		return nullptr;
	return fallback;
}

const Properties* CScriptData::findObjectProperty(const std::wstring& prop) const
{
	auto itr = _objectProperties.find(prop);
	if (itr != _objectProperties.end())
		return &itr->second;

	return NULL;
}

const Function* CScriptData::findObjectPropertySetter(const std::wstring& prop) const
{
	auto itr = _objectProperties.find(prop);
	if (itr != _objectProperties.end())
		return &_functionData[itr->second.setter()];

	return NULL;
}

const Function* CScriptData::findObjectPropertyGetter(const std::wstring& prop) const
{
	auto itr = _objectProperties.find(prop);
	if (itr != _objectProperties.end())
		return &_functionData[itr->second.getter()];

	return NULL;
}

const Function* CScriptData::findObjectTypeFunction(DataTypes type, const std::wstring& function) const
{
	auto itr = _objectTypeFunctions.find(type);
	if (itr != _objectTypeFunctions.end())
	{
		auto findItr = itr->second.find(function);
		if (findItr != itr->second.end())
			return &_functionData[findItr->second];
	}

	return NULL;
}

const ParDefData* CScriptData::findParDefData(const std::wstring& pardef) const
{
	auto itr = _pardefs.find(pardef);
	if (itr != _pardefs.end())
		return &_pardefData[static_cast<unsigned int>(itr->second)];

	return NULL;
}

const ParDefData* CScriptData::findParDefForDataType(DataTypes dt) const
{
	// Find a pardef whose datatypes set contains exactly this one type.
	// We don't accept broader pardefs (e.g. VALUE which accepts everything)
	// since the user should be using the specific pardef keyword instead.
	for (const auto& pd : _pardefData)
	{
		if (pd.datatypes.size() == 1 && pd.datatypes.find(dt) != pd.datatypes.end())
			return &pd;
	}
	return nullptr; // no exact single-type match — caller should error
}

const CScriptData::ScriptDef* CScriptData::findScript(const std::wstring& name) const
{
	auto itr = _scripts.find(name);
	if (itr != _scripts.end())
		return &itr->second;
	return nullptr;
}

const ConstantData* CScriptData::findConstant(const std::wstring& constant) const
{
	auto itr = _constData.find(constant);
	if (itr != _constData.end())
		return &itr->second;

	return NULL;
}

const ConstantData* CScriptData::findConstant(const std::wstring& ns, const std::wstring& constant) const
{
	auto findItr = _constantNamespaces.find(ns);
	if (findItr != _constantNamespaces.end())
	{
		auto itr = findItr->second.find(constant);
		if (itr != findItr->second.end())
			return &itr->second;
	}

	// Built-in "race" namespace: race::Argon resolves to the Argon race constant.
	// Checked after the data-defined namespaces so a data file can still override it.
	if (ns.size() == 4 && towlower(ns[0]) == L'r' && towlower(ns[1]) == L'a' &&
		towlower(ns[2]) == L'c' && towlower(ns[3]) == L'e')
	{
		auto raceItr = _races.find(constant);
		if (raceItr != _races.end())
		{
			auto constItr = _constData.find(constant);
			if (constItr != _constData.end())
				return &constItr->second;
		}
	}

	// Custom-entry namespaces (TC::Small, Role::Fighter, FlRet::FLRET_LANDED ...).
	// The namespace/member of each entry comes from resolveCustomNamespace(): the data file's
	// namespace / namespaceAlias attributes, else the part of the code before the first '.',
	// else the custom group name. The bare codes keep working as before.
	{
		if (_customNsDirty)
			_buildCustomNamespaces();

		auto nsItr = _customNsCache.find(ns);
		if (nsItr != _customNsCache.end())
		{
			auto memberItr = nsItr->second.find(constant);
			if (memberItr != nsItr->second.end())
			{
				auto constItr = _constData.find(memberItr->second);
				if (constItr != _constData.end() && constItr->second.type() == DataTypes::Custom)
					return &constItr->second;
			}
		}
	}
	return NULL;
}

void CScriptData::resolveCustomNamespace(const CustomData& group, const CustomDataEntry& entry, std::wstring& ns, std::wstring& member)
{
	std::wstring derivedNs = group.name, derivedMember = entry.code;
	size_t dot = entry.code.find(L'.');
	if (dot != std::wstring::npos && dot > 0 && dot + 1 < entry.code.size())
	{
		derivedNs = entry.code.substr(0, dot);
		derivedMember = entry.code.substr(dot + 1);
	}

	ns = !group.ns.empty() ? group.ns : derivedNs;
	member = !entry.nsAlias.empty() ? entry.nsAlias : derivedMember;
}

void CScriptData::_buildCustomNamespaces() const
{
	_customNsCache.clear();

	// Two passes so groups with an explicit namespace win over derived ones.
	for (int pass = 0; pass < 2; pass++)
	{
		for (const auto& group : _customData)
		{
			if ((pass == 0) != !group.second.ns.empty())
				continue;

			for (const auto& e : group.second.entries)
			{
				std::wstring ns, member;
				resolveCustomNamespace(group.second, e.second, ns, member);
				if (ns.empty() || member.empty())
					continue;

				auto& names = _customNsCache[ns];
				names.emplace(member, e.second.code); // primary: alias, else code without "prefix."
				if (!e.second.nsAlias.empty())
					names.emplace(e.second.code, e.second.code); // ns::code
				size_t dot = e.second.code.find(L'.');
				if (dot != std::wstring::npos && dot > 0 && dot + 1 < e.second.code.size())
					names.emplace(e.second.code.substr(dot + 1), e.second.code); // ns::code-without-prefix
				if (!group.second.ns.empty())
					names.emplace(e.second.code, e.second.code);
			}
		}
	}
	_customNsDirty = false;
}

unsigned int CScriptData::findSpecialKeyword(const std::wstring& keyword) const
{
	auto itr = _specialKeywords.find(keyword);
	if (itr != _specialKeywords.end())
		return itr->second;

	return 0;
}

const DataTypeData* CScriptData::findDatatype(const std::wstring& datatype) const
{
	auto itr = _dataTypes.find(datatype);
	if (itr != _dataTypes.end())
		return &_dataTypesData.at(itr->second);

	return NULL;
}
const DataTypeData* CScriptData::findDatatype(DataTypes datatype) const
{
	auto itr = _dataTypesData.find(static_cast<unsigned int>(datatype));
	if (itr != _dataTypesData.end())
		return &(itr->second);

	return NULL;
}

const DataTypeData* CScriptData::findDatatypeByPrefix(const std::wstring& name, unsigned int& outId) const
{
	// Check whether 'name' matches any DataType's prefix pattern.
	// e.g. DataType with prefix="SHIPCOMMAND_" matches "SHIPCOMMAND_1000",
	// setting outId=1000 (the numeric part after the prefix).
	for (const auto& itr : _dataTypesData)
	{
		const DataTypeData& dt = itr.second;
		if (dt.prefix.empty())
			continue;
		if (name.length() <= dt.prefix.length())
			continue;
		if (name.compare(0, dt.prefix.length(), dt.prefix) != 0)
			continue;

		// Prefix matches — the remainder must be a non-empty integer
		const std::wstring remainder = name.substr(dt.prefix.length());
		if (remainder.empty())
			continue;
		bool allDigits = true;
		for (wchar_t c : remainder)
		{
			if (c < L'0' || c > L'9') { allDigits = false; break; }
		}
		if (!allDigits)
			continue;

		try
		{
			outId = static_cast<unsigned int>(std::stoul(remainder));
			return &dt;
		}
		catch (...) { continue; }
	}
	return NULL;
}

const Commands* CScriptData::findCommandsList(DataTypes data) const
{
	auto findItr = _commands.find(data);
	if (findItr != _commands.end())
		return &findItr->second;
	return NULL;
}

std::wstring CScriptData::getDataTypeName(DataTypes type) const
{
	auto data = findDatatype(type);
	if (data)
		return data->name;

	return L"Unknown";
}

std::wstring CScriptData::getDataTypeCode(DataTypes type) const
{
	auto data = findDatatype(type);
	if (data)
		return data->code;

	return L"";
}

std::wstring CScriptData::getWareTypeCode(unsigned int waretype) const
{
	auto findItr = _wareTypesData.find(waretype);
	if (findItr != _wareTypesData.end())
		return findItr->second.id;
	return L"";
}
std::wstring CScriptData::getConstantCode(unsigned int constID) const
{
	auto findItr = _constants.find(constID);
	if (findItr != _constants.end())
		return findItr->second;
	return L"";
}
std::wstring CScriptData::getRaceCode(unsigned int raceID) const
{
	auto findItr = _raceData.find(raceID);
	if (findItr != _raceData.end())
		return findItr->second.code;
	return L"";
}

const CustomData* CScriptData::getCustomDatatype(DataTypes dt) const
{
	auto findItr = _customData.find(dt);
	if (findItr != _customData.end())
		return &findItr->second;
	return NULL;
}

const ObjectCommand* CScriptData::getCommand(DataTypes dt, unsigned int cmd) const
{
	auto dtItr = _commands.find(dt);
	if (dtItr != _commands.end())
	{
		auto findItr = dtItr->second.data.find(cmd);
		if (findItr != dtItr->second.data.end())
			return &findItr->second;
	}

	return NULL;
}

const std::map<const std::wstring, unsigned int>& CScriptData::races() const
{
	return _races;
}

const std::map<DataTypes, Commands>& CScriptData::commands() const
{
	return _commands;
}

const std::map<const std::wstring, ConstantData>& CScriptData::constantData() const
{
	return _constData;
}

const std::vector<Function>& CScriptData::functionData() const
{
	return _functionData;
}

const ParDefData* CScriptData::getParDefData(ParDef id) const
{
	int i = static_cast<int>(id);
	if (i >= 0 && i < _pardefData.size())
		return &_pardefData[i];

	return NULL;
}

const std::map<const std::wstring, unsigned int>& CScriptData::dataTypes() const
{
	return _dataTypes;
}

unsigned int CScriptData::elseCommand() const
{
	return _elseCommand;
}
unsigned int CScriptData::endCommand() const
{
	return _endCommand;
}
unsigned int CScriptData::returnCommand() const
{
	return _returnCommand;
}
unsigned int CScriptData::continueCommand() const
{
	return _continueCommand;
}
unsigned int CScriptData::breakCommand() const
{
	return _breakCommand;
}
unsigned int CScriptData::expressionCommand() const
{
	return _expressionCommand;
}
unsigned int CScriptData::hiddenGotoCommand() const
{
	return _hiddenGotoCommand;
}
unsigned int CScriptData::defineLabelCommand() const
{
	return _defineLabelCommand;
}
unsigned int CScriptData::gotoCommand() const
{
	return _gotoCommand;
}
unsigned int CScriptData::gosubCommand() const
{
	return _gosubCommand;
}

void CScriptData::resetData()
{
	// clear existing data
	_dataTypes.clear();
	_dataTypesData.clear();
	_pardefData.clear();
	_pardefs.clear();
	_constData.clear();
	_functionData.clear();
	_globalFunctions.clear();
	_functionAliases.clear();
	_namespaceFunctions.clear();
	_namespaceOverloads.clear();
	_macros.clear();
	_messages.clear();
	_objectFunctions.clear();
	_objectTypeFunctions.clear();
	_wareTypes.clear();
	_wareTypesData.clear();
	_specialFunctions.clear();
	_specialKeywords.clear();
	_commands.clear();
	_constants.clear();
	_constantGroups.clear();
	_customData.clear();
	_customNsCache.clear();
	_customNsDirty = true;
	_races.clear();
	_categories.clear();
	_raceData.clear();
	_constantNamespaces.clear();
	_objectProperties.clear();

	// clear the game data
	_gameData.language = 0;
	_gameData.dir.clear();
	_gameData.id.clear();
	_gameData.name.clear();
	_gameData.engineMin = 0;
	_gameData.engineMax = 60;
	_gameData.textPrefixes.clear();
}

/////////////////////////////////////////////////////////////////////////////////////////////////////////////////

bool CScriptData::readXMLData(const std::wstring& filename)
{
	resetData();

	ScriptDataReader reader(this);
	bool success = reader.readData(filename);
	if (success)
	{
		for (const auto& m : XScript::messages::buildTexts()) _messages[m.first] = m.second;   // --builddata --language:file.json: these replace the xml's
		XScript::messages::setDataMessages(_messages);
	}

	if (success && _elseCommand)
	{
		_functionData[_elseCommand].order.clear();
		_functionData[_elseCommand].order.push_back(L"RetVar");
	}

	return success;
}

bool WriteWideString(std::ofstream& out, const std::wstring& str)
{
	std::string write;
	std::transform(str.begin(), str.end(), std::back_inserter(write), [](wchar_t c) {
		return (char)c;
		});

	out.write(write.c_str(), write.size());
	if (!out.good())
		return false;

	char c[1];
	c[0] = '\0';
	out.write(c, 1);
	return out.good();
}
// Upper bound for any single string or id read from a data file; guards against corrupt files
static const unsigned int MAX_DATA_STRING = 65535;
static const unsigned int MAX_DATA_ID = 1000000;

std::wstring ReadWideString(std::ifstream& in, unsigned int size)
{
	std::wstring read;
	if (size > MAX_DATA_STRING)
		return read;

	std::vector<char> data(static_cast<size_t>(size) + 1, '\0');
	in.read(data.data(), size + 1);
	if (!in.good())
		return read;

	// the stored string is NUL terminated; never read past the buffer
	data[size] = '\0';
	std::string str(data.data());
	std::transform(str.begin(), str.end(), std::back_inserter(read), [](char c) {
		return (wchar_t)c;
		});
	return read;
}

bool CScriptData::saveData(const std::wstring& filename)
{
	std::ofstream outfile(XS_PATH(filename), std::ios::out | std::ios::binary);
	if (!outfile || !outfile.is_open())
		return false;

	// write the header
	unsigned int dataCount = 23;
	if (!_writeHeader(outfile, "XSCRIPTDATA", DATAVERSION, dataCount))
		return false;

	// write the game data
	{
		if (!_writeHeader(outfile, "GAMEDATA", 1, static_cast<unsigned int>(1)))
			return false;

		GameDataFileData data;
		data.engineMin = _gameData.engineMin;
		data.engineMax = _gameData.engineMax;
		data.language = _gameData.language;
		data.texts = static_cast<unsigned short>(_gameData.textPrefixes.size());
		data.idSize = static_cast<unsigned short>(_gameData.id.size());
		data.dirSize = static_cast<unsigned short>(_gameData.dir.size());
		data.nameSize = static_cast<unsigned short>(_gameData.name.size());

		outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
		if (outfile.bad())
			return false;

		for (auto itr = _gameData.textPrefixes.begin(); itr != _gameData.textPrefixes.end(); itr++)
		{
			unsigned short write = static_cast<unsigned short>(*itr);
			outfile.write(reinterpret_cast<char*>(&write), sizeof(write));
			if (outfile.bad())
				return false;
		}

		if (!WriteWideString(outfile, _gameData.id))
			return false;
		if (!WriteWideString(outfile, _gameData.dir))
			return false;
		if (!WriteWideString(outfile, _gameData.name))
			return false;
	}


	// write the data types
	if (!_writeHeader(outfile, "DATATYPE", 1, static_cast<unsigned int>(_dataTypes.size())))
		return false;

	for (auto itr = _dataTypes.begin(); itr != _dataTypes.end(); itr++)
	{
		auto findItr = _dataTypesData.find(itr->second);
		if (findItr != _dataTypesData.end())
		{
			DataTypeFileData data;
			data.id = itr->second;
			data.isObject = findItr->second.isObject;
			data.descSize = static_cast<short>(findItr->second.desc.size());
			data.idSize = static_cast<short>(findItr->second.code.size());
			data.nameSize = static_cast<short>(findItr->second.name.size());
			data.prefixSize = static_cast<unsigned short>(findItr->second.prefix.size());

			outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
			if (outfile.bad())
				return false;

			if (!WriteWideString(outfile, findItr->second.code))
				return false;
			if (!WriteWideString(outfile, findItr->second.name))
				return false;
			if (!WriteWideString(outfile, findItr->second.desc))
				return false;
			if (!WriteWideString(outfile, findItr->second.prefix))
				return false;
		}
		else
			return false;
	}

	// write the pardefs
	if (!_writeHeader(outfile, "PARDEF", 1, static_cast<unsigned int>(_pardefs.size())))
		return false;

	for (auto itr = _pardefs.begin(); itr != _pardefs.end(); itr++)
	{
		ParDefData* d = &_pardefData[static_cast<size_t>(itr->second)];
		ParDefFileData data;
		data.id = static_cast<uint32_t>(d->id);
		data.flags = static_cast<uint32_t>(d->flags);
		data.descSize = static_cast<short>(d->desc.size());
		data.idSize = static_cast<short>(d->code.size());
		data.nameSize = static_cast<short>(d->name.size());
		data.datatypes = static_cast<unsigned short>(d->datatypes.size());

		outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
		if (outfile.bad())
			return false;

		if (!WriteWideString(outfile, d->code))
			return false;
		if (!WriteWideString(outfile, d->name))
			return false;
		if (!WriteWideString(outfile, d->desc))
			return false;

		for (auto dItr = d->datatypes.begin(); dItr != d->datatypes.end(); dItr++)
		{
			uint32_t write = static_cast<uint32_t>(*dItr);
			outfile.write(reinterpret_cast<char*>(&write), sizeof(write));
			if (outfile.bad())
				return false;
		}
	}

	if (!_writeHeader(outfile, "WARES", 1, static_cast<unsigned int>(_wareTypes.size())))
		return false;

	for (auto itr = _wareTypes.begin(); itr != _wareTypes.end(); itr++)
	{
		auto findItr = _wareTypesData.find(itr->second);
		if (findItr != _wareTypesData.end())
		{
			WareTypeFileData data;
			data.id = itr->second;
			data.idSize = static_cast<unsigned short>(findItr->second.id.size());
			data.descSize = static_cast<unsigned short>(findItr->second.description.size());
			data.nameSize = static_cast<unsigned short>(findItr->second.name.size());

			outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
			if (outfile.bad())
				return false;

			if (!WriteWideString(outfile, findItr->second.id))
				return false;
			if (!WriteWideString(outfile, findItr->second.name))
				return false;
			if (!WriteWideString(outfile, findItr->second.description))
				return false;
		}
		else
			return false;
	}

	if (!_writeHeader(outfile, "CONSTGROUP", 1, static_cast<unsigned int>(_constantGroups.size())))
		return false;

	for (auto itr = _constantGroups.begin(); itr != _constantGroups.end(); itr++)
	{
		ConstGroupFileData data;
		data.idSize = static_cast<unsigned short>(itr->second.name.size());
		data.descSize = static_cast<unsigned short>(itr->second.desc.size());
		outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
		if (outfile.bad())
			return false;
		if (!WriteWideString(outfile, itr->second.name))
			return false;
		if (!WriteWideString(outfile, itr->second.desc))
			return false;
	}

	if (!_writeHeader(outfile, "CONSTANTNS", 1, static_cast<unsigned int>(_constantNamespaces.size())))
		return false;

	for (auto itr = _constantNamespaces.begin(); itr != _constantNamespaces.end(); itr++)
	{
		ConstantNamespaceFileData data;
		data.idSize = static_cast<unsigned short>(itr->first.size());
		data.entries = static_cast<unsigned short>(itr->second.size());
		outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
		if (outfile.bad())
			return false;
		if (!WriteWideString(outfile, itr->first))
			return false;

		for (auto cItr = itr->second.begin(); cItr != itr->second.end(); cItr++)
		{
			ConstantFileData data;
			data.id = static_cast<uint32_t>(cItr->second.id());
			data.subtype = static_cast<uint32_t>(cItr->second.subtype());
			data.idSize = static_cast<unsigned short>(cItr->first.size());
			data.groupSize = static_cast<unsigned short>(cItr->second.group() ? cItr->second.group()->name.size() : 0);
			outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
			if (outfile.bad())
				return false;
			if (!WriteWideString(outfile, cItr->first))
				return false;
			if (cItr->second.group())
			{
				if (!WriteWideString(outfile, cItr->second.group()->name))
					return false;
			}
		}
	}

	if (!_writeHeader(outfile, "CONSTANTS", 1, static_cast<unsigned int>(_constants.size())))
		return false;

	for (auto itr = _constants.begin(); itr != _constants.end(); itr++)
	{
		auto findItr = _constData.find(itr->second);
		if (findItr != _constData.end())
		{
			ConstantFileData data;
			data.id = static_cast<uint32_t>(findItr->second.id());
			data.subtype = static_cast<uint32_t>(findItr->second.subtype());
			data.idSize = static_cast<unsigned short>(itr->second.size());
			data.groupSize = static_cast<unsigned short>(findItr->second.group() ? findItr->second.group()->name.size() : 0);
			outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
			if (outfile.bad())
				return false;
			if (!WriteWideString(outfile, itr->second))
				return false;
			if (findItr->second.group())
			{
				if (!WriteWideString(outfile, findItr->second.group()->name))
					return false;
			}
		}
		else
		{
			std::wstring str = itr->second;
			if (str.find(L"::") != std::wstring::npos)
			{
				std::wstring ns = str.substr(0, str.find(L"::"));
				std::wstring name = str.substr(str.find(L"::") + 2);
				auto findItr = _constantNamespaces.find(ns);
				if (findItr != _constantNamespaces.end())
				{
					auto findItr2 = findItr->second.find(name);
					if (findItr2 != findItr->second.end())
					{
						ConstantFileData data;
						data.id = static_cast<uint32_t>(findItr2->second.id());
						data.subtype = static_cast<uint32_t>(findItr2->second.subtype());
						data.idSize = static_cast<unsigned short>(str.size());
						data.groupSize = static_cast<unsigned short>(findItr2->second.group() ? findItr2->second.group()->name.size() : 0);
						outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
						if (outfile.bad())
							return false;
						if (!WriteWideString(outfile, str))
							return false;
						if (findItr2->second.group())
						{
							if (!WriteWideString(outfile, findItr2->second.group()->name))
								return false;
						}
					}
				}
			}
			else
				return false;
		}
	}

	if (!_writeHeader(outfile, "OBJCMDS", 1, static_cast<unsigned int>(_commands.size())))
		return false;

	for (auto itr = _commands.begin(); itr != _commands.end(); itr++)
	{
		CommandFileData data;
		data.datatype = static_cast<uint32_t>(itr->second.dt);
		data.entries = static_cast<unsigned short>(itr->second.list.size());
		data.nameSize = static_cast<unsigned short>(itr->second.name.size());
		data.descSize = static_cast<unsigned short>(itr->second.desc.size());
		outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
		if (outfile.bad())
			return false;

		if (!WriteWideString(outfile, itr->second.name))
			return false;
		if (!WriteWideString(outfile, itr->second.desc))
			return false;

		for (auto cItr = itr->second.list.begin(); cItr != itr->second.list.end(); cItr++)
		{
			auto findItr = itr->second.data.find(cItr->second);
			if (findItr != itr->second.data.end())
			{
				ObjectCommandFileData data;
				data.id = static_cast<uint32_t>(findItr->second.num);
				data.idSize = static_cast<unsigned short>(findItr->second.id.size());
				data.nameSize = static_cast<unsigned short>(findItr->second.name.size());
				data.descSize = static_cast<unsigned short>(findItr->second.description.size());
				data.shortSize = static_cast<unsigned short>(findItr->second.shortName.size());
				outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
				if (outfile.bad())
					return false;
				if (!WriteWideString(outfile, findItr->second.id))
					return false;
				if (!WriteWideString(outfile, findItr->second.name))
					return false;
				if (!WriteWideString(outfile, findItr->second.shortName))
					return false;
				if (!WriteWideString(outfile, findItr->second.description))
					return false;
			}
			else
				return false;
		}
	}

	if (!_writeHeader(outfile, "GFUNC", 1, static_cast<unsigned int>(_globalFunctions.size())))
		return false;

	for (auto itr = _globalFunctions.begin(); itr != _globalFunctions.end(); itr++)
	{
		if (!_writeFunction(outfile, itr->first, itr->second))
			return false;
	}

	// Write function aliases (overloads) — simple format: funcId (ulong) + nameSize (ushort) + name
	{
		unsigned int totalAliasEntries = 0;
		for (const auto& a : _functionAliases)
			totalAliasEntries += static_cast<unsigned int>(a.second.size());

		if (!_writeHeader(outfile, "GALIAS", 1, totalAliasEntries))
			return false;

		for (const auto& a : _functionAliases)
		{
			for (unsigned int id : a.second)
			{
				uint32_t funcId = static_cast<uint32_t>(id);
				unsigned short nameSize = static_cast<unsigned short>(a.first.size());
				outfile.write(reinterpret_cast<char*>(&funcId), sizeof(funcId));
				outfile.write(reinterpret_cast<char*>(&nameSize), sizeof(nameSize));
				if (outfile.bad())
					return false;
				for (wchar_t wc : a.first)
				{
					uint16_t c = static_cast<uint16_t>(wc); // fixed 16 bit characters keep the file identical on every platform
					outfile.write(reinterpret_cast<char*>(&c), sizeof(c));
				}
			}
		}
	}

	// Write namespace function entries — funcId + nsNameSize + nsName + aliasSize + alias
	{
		unsigned int totalNsEntries = 0;
		for (const auto& ns : _namespaceOverloads)
			for (const auto& fn : ns.second)
				totalNsEntries += static_cast<unsigned int>(fn.second.size());

		if (!_writeHeader(outfile, "NSFUNC", 1, totalNsEntries))
			return false;

		for (const auto& ns : _namespaceOverloads)
		{
			for (const auto& fnList : ns.second)
			for (unsigned int fnId : fnList.second)
			{
				const std::pair<const std::wstring, unsigned int> fn(fnList.first, fnId);
				uint32_t funcId = static_cast<uint32_t>(fn.second);
				unsigned short nsSize = static_cast<unsigned short>(ns.first.size());
				unsigned short aliSize = static_cast<unsigned short>(fn.first.size());
				outfile.write(reinterpret_cast<char*>(&funcId), sizeof(funcId));
				outfile.write(reinterpret_cast<char*>(&nsSize), sizeof(nsSize));
				if (outfile.bad()) return false;
				for (wchar_t wc : ns.first) { uint16_t c = static_cast<uint16_t>(wc); outfile.write(reinterpret_cast<char*>(&c), sizeof(c)); }
				outfile.write(reinterpret_cast<char*>(&aliSize), sizeof(aliSize));
				if (outfile.bad()) return false;
				for (wchar_t wc : fn.first) { uint16_t c = static_cast<uint16_t>(wc); outfile.write(reinterpret_cast<char*>(&c), sizeof(c)); }
			}
		}
	}

	if (!_writeHeader(outfile, "OFUNC", 1, static_cast<unsigned int>(_objectFunctions.size())))
		return false;

	for (auto itr = _objectFunctions.begin(); itr != _objectFunctions.end(); itr++)
	{
		if (!_writeFunction(outfile, itr->first, itr->second))
			return false;
	}

	if (!_writeHeader(outfile, "SFUNC", 1, static_cast<unsigned int>(_specialFunctions.size())))
		return false;

	for (auto itr = _specialFunctions.begin(); itr != _specialFunctions.end(); itr++)
	{
		SpecialFuncFileData data;
		data.id = static_cast<unsigned short>(itr->first);
		data.funcId = static_cast<unsigned short>(itr->second);
		outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
		if (outfile.bad())
			return false;
	}

	if (!_writeHeader(outfile, "SPECIALKEY", 1, static_cast<unsigned int>(_specialKeywords.size())))
		return false;

	for (auto itr = _specialKeywords.begin(); itr != _specialKeywords.end(); itr++)
	{
		SpecialKeyFileData data;
		data.id = static_cast<unsigned short>(itr->second);
		data.idSize = static_cast<unsigned short>(itr->first.size());
		outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
		if (outfile.bad())
			return false;
		if (!WriteWideString(outfile, itr->first))
			return false;
	}

	if (!_writeHeader(outfile, "OTFUNC", 1, static_cast<unsigned int>(_objectTypeFunctions.size())))
		return false;

	for (auto itr = _objectTypeFunctions.begin(); itr != _objectTypeFunctions.end(); itr++)
	{
		ObjectTypeFileData data;
		data.dt = static_cast<unsigned short>(itr->first);
		data.size = static_cast<unsigned short>(itr->second.size());
		outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
		if (outfile.bad())
			return false;

		for (auto dItr = itr->second.begin(); dItr != itr->second.end(); dItr++)
		{
			ObjectTypeFileData dData;
			dData.dt = static_cast<unsigned short>(dItr->second);
			dData.size = static_cast<unsigned short>(dItr->first.size());
			outfile.write(reinterpret_cast<char*>(&dData), sizeof(dData));
			if (outfile.bad())
				return false;
			if (!WriteWideString(outfile, dItr->first))
				return false;
		}
	}

	if (!_writeHeader(outfile, "RACES", 1, static_cast<unsigned int>(_raceData.size())))
		return false;

	for (auto itr = _raceData.begin(); itr != _raceData.end(); itr++)
	{
		RaceFileData data;
		data.id = itr->first;
		data.codeSize = static_cast<unsigned short>(itr->second.code.size());
		data.descSize = static_cast<unsigned short>(itr->second.desc.size());
		data.nameSize = static_cast<unsigned short>(itr->second.name.size());
		outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
		if (outfile.bad())
			return false;

		if (!WriteWideString(outfile, itr->second.code))
			return false;
		if (!WriteWideString(outfile, itr->second.name))
			return false;
		if (!WriteWideString(outfile, itr->second.desc))
			return false;
	}

	if (!_writeHeader(outfile, "PROPERTIES", 1, static_cast<unsigned int>(_objectProperties.size())))
		return false;

	for (auto itr = _objectProperties.begin(); itr != _objectProperties.end(); itr++)
	{
		PropertiesData data;
		data.nameSize = static_cast<unsigned short>(itr->first.size());
		data.descSize = static_cast<unsigned short>(itr->second.description().size());
		data.getterID = static_cast<unsigned short>(itr->second.getter());
		data.setterID = static_cast<unsigned short>(itr->second.setter());

		outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
		if (outfile.bad())
			return false;
		if (!WriteWideString(outfile, itr->first))
			return false;
		if (!WriteWideString(outfile, itr->second.description()))
			return false;
	}

	if (!_writeHeader(outfile, "CUSTOM", 2, static_cast<unsigned int>(_customData.size())))
		return false;

	for (auto itr = _customData.begin(); itr != _customData.end(); itr++)
	{
		CustomFileData data;
		data.entries = static_cast<unsigned short>(itr->second.entries.size());
		data.datatype = static_cast<uint32_t>(itr->first);
		data.nameSize = static_cast<unsigned short>(itr->second.name.size());
		data.descSize = static_cast<unsigned short>(itr->second.desc.size());
		data.isString = itr->second.isStringData;

		outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
		if (outfile.bad())
			return false;

		// v2: group namespace (size first, string after the description)
		unsigned short groupNsSize = static_cast<unsigned short>(itr->second.ns.size());
		outfile.write(reinterpret_cast<char*>(&groupNsSize), sizeof(groupNsSize));
		if (outfile.bad())
			return false;

		if (!WriteWideString(outfile, itr->second.name))
			return false;
		if (!WriteWideString(outfile, itr->second.desc))
			return false;
		if (!WriteWideString(outfile, itr->second.ns))
			return false;

		for (auto eItr = itr->second.entries.begin(); eItr != itr->second.entries.end(); eItr++)
		{
			CustomEntryFileData data;
			data.codeSize = static_cast<unsigned short>(eItr->second.code.size());
			data.descSize = static_cast<unsigned short>(eItr->second.desc.size());
			data.idSize = static_cast<unsigned short>(eItr->second.strID.size());
			data.id = eItr->second.intID;
			outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
			if (outfile.bad())
				return false;

			// v2: entry namespaceAlias size
			unsigned short aliasSize = static_cast<unsigned short>(eItr->second.nsAlias.size());
			outfile.write(reinterpret_cast<char*>(&aliasSize), sizeof(aliasSize));
			if (outfile.bad())
				return false;

			if (!WriteWideString(outfile, eItr->second.code))
				return false;
			if (!WriteWideString(outfile, eItr->second.desc))
				return false;
			if (!WriteWideString(outfile, eItr->second.strID))
				return false;
			if (!WriteWideString(outfile, eItr->second.nsAlias))
				return false;
		}
	}

	// Write the localised compiler texts: id + text, both UTF-8 with a 32 bit length
	{
		if (!_writeHeader(outfile, "MESSAGE", 1, static_cast<unsigned int>(_messages.size())))
			return false;
		for (const auto& m : _messages)
		{
			const uint32_t idSize = static_cast<uint32_t>(m.first.size());
			const uint32_t textSize = static_cast<uint32_t>(m.second.size());
			outfile.write(reinterpret_cast<const char*>(&idSize), sizeof(idSize));
			outfile.write(m.first.data(), idSize);
			outfile.write(reinterpret_cast<const char*>(&textSize), sizeof(textSize));
			outfile.write(m.second.data(), textSize);
			if (outfile.bad())
				return false;
		}
	}

	// Write macros — name + args + routine lines
	{
		if (!_writeHeader(outfile, "MACRO", 1, static_cast<unsigned int>(_macros.size())))
			return false;

		for (const auto& m : _macros)
		{
			const MacroData& macro = m.second;
			unsigned short nameSize = static_cast<unsigned short>(macro.name.size());
			unsigned short argCount = static_cast<unsigned short>(macro.argNames.size());
			unsigned short routineCount = static_cast<unsigned short>(macro.routine.size());
			unsigned char  hasBlock = macro.hasBlock ? 1 : 0;

			outfile.write(reinterpret_cast<const char*>(&nameSize), sizeof(nameSize));
			if (!WriteWideString(outfile, macro.name)) return false;
			outfile.write(reinterpret_cast<const char*>(&argCount), sizeof(argCount));
			outfile.write(reinterpret_cast<const char*>(&routineCount), sizeof(routineCount));
			outfile.write(reinterpret_cast<const char*>(&hasBlock), sizeof(hasBlock));
			if (outfile.bad()) return false;

			for (const auto& argName : macro.argNames)
			{
				unsigned short argNameSize = static_cast<unsigned short>(argName.size());
				outfile.write(reinterpret_cast<const char*>(&argNameSize), sizeof(argNameSize));
				if (!WriteWideString(outfile, argName)) return false;
			}

			for (const auto& rline : macro.routine)
			{
				unsigned char  rtype = static_cast<unsigned char>(rline.type);
				unsigned short textSize = static_cast<unsigned short>(rline.text.size());
				unsigned short funcArgCount = static_cast<unsigned short>(rline.funcArgs.size());
				outfile.write(reinterpret_cast<const char*>(&rtype), sizeof(rtype));
				outfile.write(reinterpret_cast<const char*>(&textSize), sizeof(textSize));
				outfile.write(reinterpret_cast<const char*>(&funcArgCount), sizeof(funcArgCount));
				if (outfile.bad()) return false;
				if (textSize > 0)
					if (!WriteWideString(outfile, rline.text)) return false;
				for (const auto& fa : rline.funcArgs)
				{
					uint32_t  fid = static_cast<uint32_t>(fa.funcId);
					short          argPos = static_cast<short>(fa.argPos);
					outfile.write(reinterpret_cast<const char*>(&fid), sizeof(fid));
					outfile.write(reinterpret_cast<const char*>(&argPos), sizeof(argPos));
					if (outfile.bad()) return false;
				}
			}
		}
	}

	// ── SCRIPTS section ───────────────────────────────────────────────────────
	// Always written even when empty so the reader can find the header.
	{
		unsigned int scriptCount = static_cast<unsigned int>(_scripts.size());
		if (!_writeHeader(outfile, "SCRIPTS", 4, scriptCount))
			return false;

		for (const auto& kvp : _scripts)
		{
			const ScriptDef& s = kvp.second;

			// Write name with explicit size prefix
			unsigned short nameLen = static_cast<unsigned short>(s.name.size());
			outfile.write(reinterpret_cast<const char*>(&nameLen), sizeof(nameLen));
			if (!WriteWideString(outfile, s.name)) return false;

			unsigned int rtCount = static_cast<unsigned int>(s.returnTypes.size());
			outfile.write(reinterpret_cast<const char*>(&rtCount), sizeof(rtCount));
			for (DataTypes dt : s.returnTypes)
			{
				unsigned int dtVal = static_cast<unsigned int>(dt);
				outfile.write(reinterpret_cast<const char*>(&dtVal), sizeof(dtVal));
			}
			if (outfile.bad()) return false;

			// v3: script description (written before the arguments)
			unsigned short descLen = static_cast<unsigned short>(s.description.size());
			outfile.write(reinterpret_cast<const char*>(&descLen), sizeof(descLen));
			if (!WriteWideString(outfile, s.description)) return false;

			// v4: flags (bit 0 = definition came from an .xs source file)
			unsigned char scriptFlags = s.fromXs ? 1 : 0;
			outfile.write(reinterpret_cast<const char*>(&scriptFlags), sizeof(scriptFlags));

			unsigned int argCount = static_cast<unsigned int>(s.args.size());
			outfile.write(reinterpret_cast<const char*>(&argCount), sizeof(argCount));
			for (const auto& arg : s.args)
			{
				unsigned int pd = static_cast<unsigned int>(arg.pardef);
				outfile.write(reinterpret_cast<const char*>(&pd), sizeof(pd));

				unsigned short argNameLen = static_cast<unsigned short>(arg.name.size());
				outfile.write(reinterpret_cast<const char*>(&argNameLen), sizeof(argNameLen));
				if (!WriteWideString(outfile, arg.name)) return false;

				unsigned short argDescLen = static_cast<unsigned short>(arg.desc.size());
				outfile.write(reinterpret_cast<const char*>(&argDescLen), sizeof(argDescLen));
				if (!WriteWideString(outfile, arg.desc)) return false;

				// v2: additional accepted pardefs ("Integer|String $x")
				unsigned short altCount = static_cast<unsigned short>(arg.altPardefs.size());
				outfile.write(reinterpret_cast<const char*>(&altCount), sizeof(altCount));
				for (ParDef alt : arg.altPardefs)
				{
					unsigned int altVal = static_cast<unsigned int>(alt);
					outfile.write(reinterpret_cast<const char*>(&altVal), sizeof(altVal));
				}
			}
			if (outfile.bad()) return false;
		}
	}

	// ── CATEGORY / CATMAP sections ────────────────────────────────────────────
	// CATEGORY: the menu tree, in menu order (parents before children).
	// CATMAP:   per command, the ids of the categories it is listed in.
	{
		if (!_writeHeader(outfile, "CATEGORY", 1, static_cast<unsigned int>(_categories.size())))
			return false;

		for (const auto& c : _categories)
		{
			CategoryFileData data;
			data.id = c.id;
			data.parent = c.parent;
			data.nameSize = static_cast<unsigned short>(c.name.size());
			data.reserved = 0;
			outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
			if (outfile.bad() || !WriteWideString(outfile, c.name))
				return false;
		}

		unsigned int mapCount = 0;
		for (const auto& f : _functionData)
			if (!f.name.empty() && !f.categories.empty())
				mapCount++;

		if (!_writeHeader(outfile, "CATMAP", 1, mapCount))
			return false;

		for (const auto& f : _functionData)
		{
			if (f.name.empty() || f.categories.empty())
				continue;
			CategoryMapFileData data;
			data.funcId = f.id;
			data.count = static_cast<unsigned short>(f.categories.size());
			data.reserved = 0;
			outfile.write(reinterpret_cast<char*>(&data), sizeof(data));
			for (unsigned int cid : f.categories)
			{
				uint32_t v = cid;
				outfile.write(reinterpret_cast<char*>(&v), sizeof(v));
			}
			if (outfile.bad())
				return false;
		}
	}

	outfile.close();
	xscriptLibProgress(L"write-data", L"", 22, 22, 0, 0, true);
	return true;
}

const CategoryData* CScriptData::findCategory(unsigned int id) const
{
	for (const auto& c : _categories)
		if (c.id == id)
			return &c;
	return nullptr;
}

bool CScriptData::loadBinaryData(const std::wstring& filename)
{
	std::ifstream infile(XS_PATH(filename), std::ios::binary);
	if (!infile || !infile.is_open())
		return false;

	// total size of the file, used to reject corrupt counts before allocating
	infile.seekg(0, std::ios::end);
	const std::streamoff fileSize = infile.tellg();
	infile.seekg(0, std::ios::beg);
	if (fileSize <= 0)
		return false;

	DataFileHeader mainheader = _readHeader(infile, 0); // read without version check
	if (!mainheader.success || mainheader.header != "XSCRIPTDATA" || (mainheader.version != DATAVERSION && mainheader.version != 4))
		return false; // wrong version — rebuild the .dat with --builddata

	for (unsigned int i = 0; i < mainheader.count; i++)
	{
		DataFileHeader header = _readHeader(infile, 0);
		if (!header.success)
			return false;

		// every entry takes at least a few bytes, so a count beyond the file size is corrupt
		if (static_cast<std::streamoff>(header.count) > fileSize / 4)
			return false;

		if (header.header == "PARDEF")
			_pardefData.resize(header.count);
		else if (header.header == "GFUNC")
			_functionData.resize(_functionData.size() + header.count);
		else if (header.header == "OFUNC")
			_functionData.resize(_functionData.size() + header.count);
		// GALIAS does not resize _functionData — IDs reference already-loaded GFUNC entries

		for (unsigned int j = 0; j < header.count; j++)
		{
			if (header.header == "DATATYPE")
			{
				DataTypeFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				std::wstring id = ReadWideString(infile, data.idSize);
				if (id.empty())
					return false;

				_dataTypes[id] = data.id;
				_dataTypesData[data.id] = { static_cast<DataTypes>(data.id), id, data.isObject ? true : false, L"", L"" };
				_constData[id] = ConstantData(DataTypes::DataType, id, data.id, static_cast<DataTypes>(data.id));

				std::wstring read = ReadWideString(infile, data.nameSize);
				if (read.empty() && data.nameSize > 0)
					return false;
				_dataTypesData[data.id].name = read;

				read = ReadWideString(infile, data.descSize);
				if (read.empty() && data.descSize > 0)
					return false;
				_dataTypesData[data.id].desc = read;

				read = ReadWideString(infile, data.prefixSize);
				if (read.empty() && data.prefixSize > 0)
					return false;
				_dataTypesData[data.id].prefix = read;
			}
			else if (header.header == "GAMEDATA")
			{
				GameDataFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				_gameData.engineMin = data.engineMin;
				_gameData.engineMax = data.engineMax;
				_gameData.language = data.language;

				for (unsigned int i = 0; i < data.texts; i++)
				{
					short text;
					infile.read(reinterpret_cast<char*>(&text), sizeof(text));
					if (infile.fail())
						return false;

					_gameData.textPrefixes.push_back(text);
				}

				_gameData.id = ReadWideString(infile, data.idSize);
				if (_gameData.id.empty() && data.idSize > 0)
					return false;

				_gameData.dir = ReadWideString(infile, data.dirSize);
				if (_gameData.dir.empty() && data.dirSize > 0)
					return false;

				_gameData.name = ReadWideString(infile, data.nameSize);
				if (_gameData.name.empty() && data.nameSize > 0)
					return false;
			}
			else if (header.header == "PARDEF")
			{
				ParDefFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;
				std::wstring id = ReadWideString(infile, data.idSize);
				if (id.empty())
					return false;

				if (data.id > MAX_DATA_ID)
					return false;
				if (data.id >= _pardefData.size())
					_pardefData.resize(data.id + 1);

				_pardefs[id] = static_cast<ParDef>(data.id);
				_pardefData[data.id] = { static_cast<ParDef>(data.id) , id, L"", L"" };
				_constData[id] = ConstantData(DataTypes::ParDef, id, data.id);
				_pardefData[data.id].flags = static_cast<ParDefFlags>(data.flags);

				std::wstring read = ReadWideString(infile, data.nameSize);
				if (read.empty() && data.nameSize > 0)
					return false;
				_pardefData[data.id].name = read;

				read = ReadWideString(infile, data.descSize);
				if (read.empty() && data.descSize > 0)
					return false;
				_pardefData[data.id].desc = read;

				for (unsigned k = 0; k < data.datatypes; k++)
				{
					int32_t dt;
					infile.read(reinterpret_cast<char*>(&dt), sizeof(dt));
					if (infile.fail())
						return false;
					_pardefData[data.id].datatypes.insert(static_cast<DataTypes>(dt));
				}
			}
			else if (header.header == "WARES")
			{
				WareTypeFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				std::wstring id = ReadWideString(infile, data.idSize);
				if (id.empty())
					return false;

				_wareTypes[id] = data.id;
				_wareTypesData[data.id] = { id, L"", L"", data.id, MAINTYPE(data.id), SUBTYPE(data.id) };
				_constData[id] = ConstantData(DataTypes::Ware, id, data.id);

				std::wstring read = ReadWideString(infile, data.nameSize);
				if (read.empty() && data.nameSize > 0)
					return false;
				_wareTypesData[data.id].name = read;

				read = ReadWideString(infile, data.descSize);
				if (read.empty() && data.descSize > 0)
					return false;
				_wareTypesData[data.id].description = read;
			}
			else if (header.header == "CONSTGROUP")
			{
				ConstGroupFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				std::wstring id = ReadWideString(infile, data.idSize);
				if (id.empty())
					return false;
				std::wstring read = ReadWideString(infile, data.descSize);
				if (read.empty() && data.descSize > 0)
					return false;
				_constantGroups[id] = { id, read };
			}
			else if (header.header == "CONSTANTNS")
			{
				ConstantNamespaceFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				std::wstring ns = ReadWideString(infile, data.idSize);
				if (ns.empty())
					return false;

				auto& map = _constantNamespaces[ns];

				for (unsigned int i = 0; i < data.entries; i++)
				{
					ConstantFileData data;
					infile.read(reinterpret_cast<char*>(&data), sizeof(data));
					if (infile.fail())
						return false;

					std::wstring id = ReadWideString(infile, data.idSize);
					if (id.empty())
						return false;

					ConstGroup* group = NULL;
					if (data.groupSize)
					{
						std::wstring read = ReadWideString(infile, data.groupSize);
						if (read.empty() && data.groupSize > 0)
							return false;
						auto findItr = _constantGroups.find(read);
						if (findItr != _constantGroups.end())
							group = &findItr->second;
					}

					map[id] = ConstantData(DataTypes::Constant, id, data.id, group, static_cast<DataTypes>(data.subtype));
				}
			}
			else if (header.header == "CONSTANTS")
			{
				ConstantFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				std::wstring id = ReadWideString(infile, data.idSize);
				if (id.empty())
					return false;

				ConstGroup* group = NULL;
				if (data.groupSize)
				{
					std::wstring read = ReadWideString(infile, data.groupSize);
					if (read.empty() && data.groupSize > 0)
						return false;
					auto findItr = _constantGroups.find(read);
					if (findItr != _constantGroups.end())
						group = &findItr->second;
				}

				_constants[data.id] = id;
				_constData[id] = ConstantData(DataTypes::Constant, id, data.id, group, static_cast<DataTypes>(data.subtype));
			}
			else if (header.header == "OBJCMDS")
			{
				CommandFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				DataTypes dt = static_cast<DataTypes>(data.datatype);
				_commands[dt].dt = dt;

				std::wstring read = ReadWideString(infile, data.nameSize);
				if (read.empty() && data.nameSize > 0)
					return false;
				_commands[dt].name = read;

				read = ReadWideString(infile, data.descSize);
				if (read.empty() && data.descSize > 0)
					return false;
				_commands[dt].desc = read;

				for (unsigned int i = 0; i < data.entries; i++)
				{
					ObjectCommandFileData data;
					infile.read(reinterpret_cast<char*>(&data), sizeof(data));
					if (infile.fail())
						return false;
					std::wstring id = ReadWideString(infile, data.idSize);
					if (id.empty())
						return false;

					_commands[dt].data[data.id] = { id, L"", L"", L"", data.id };
					_commands[dt].list[id] = data.id;
					_constData[id] = ConstantData(dt, id, data.id);

					read = ReadWideString(infile, data.nameSize);
					if (read.empty() && data.nameSize > 0)
						return false;
					_commands[dt].data[data.id].name = read;

					read = ReadWideString(infile, data.shortSize);
					if (read.empty() && data.shortSize > 0)
						return false;
					_commands[dt].data[data.id].shortName = read;

					read = ReadWideString(infile, data.descSize);
					if (read.empty() && data.descSize > 0)
						return false;
					_commands[dt].data[data.id].description = read;
				}
			}
			else if (header.header == "SFUNC")
			{
				SpecialFuncFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;
				_specialFunctions[static_cast<SpecialFunction>(data.id)] = static_cast<unsigned int>(data.funcId);
			}
			else if (header.header == "GFUNC")
			{
				if (!_readFunction(infile, _globalFunctions))
					return false;
			}
			else if (header.header == "GALIAS")
			{
				// Read one alias entry: funcId (ulong) + nameSize (ushort) + name (wchars)
				uint32_t funcId;
				infile.read(reinterpret_cast<char*>(&funcId), sizeof(funcId));
				if (infile.fail())
					return false;
				unsigned short nameSize;
				infile.read(reinterpret_cast<char*>(&nameSize), sizeof(nameSize));
				if (infile.fail())
					return false;
				std::wstring aliasName;
				aliasName.resize(nameSize);
				for (unsigned short ci = 0; ci < nameSize; ci++)
				{
					uint16_t c;
					infile.read(reinterpret_cast<char*>(&c), sizeof(c));
					if (infile.fail())
						return false;
					aliasName[ci] = c;
				}
				if (!aliasName.empty() && funcId < _functionData.size())
					_functionAliases[aliasName].push_back(static_cast<unsigned int>(funcId));
			}
			else if (header.header == "NSFUNC")
			{
				// Read one namespace entry: funcId (ulong) + nsSize (ushort) + ns + aliSize (ushort) + alias
				uint32_t funcId;
				infile.read(reinterpret_cast<char*>(&funcId), sizeof(funcId));
				if (infile.fail()) return false;
				unsigned short nsSize;
				infile.read(reinterpret_cast<char*>(&nsSize), sizeof(nsSize));
				if (infile.fail()) return false;
				std::wstring nsName(nsSize, L'\0');
				for (unsigned short ci = 0; ci < nsSize; ci++) { uint16_t c; infile.read(reinterpret_cast<char*>(&c), sizeof(c)); if (infile.fail()) return false; nsName[ci] = c; }
				unsigned short aliSize;
				infile.read(reinterpret_cast<char*>(&aliSize), sizeof(aliSize));
				if (infile.fail()) return false;
				std::wstring aliasName(aliSize, L'\0');
				for (unsigned short ci = 0; ci < aliSize; ci++) { uint16_t c; infile.read(reinterpret_cast<char*>(&c), sizeof(c)); if (infile.fail()) return false; aliasName[ci] = c; }
				if (!nsName.empty() && !aliasName.empty() && funcId < _functionData.size())
					_addNamespaceFunction(nsName, aliasName, static_cast<unsigned int>(funcId));
			}
			else if (header.header == "OFUNC")
			{
				if (!_readFunction(infile, _objectFunctions))
					return false;
			}
			else if (header.header == "SPECIALKEY")
			{
				SpecialKeyFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;
				std::wstring id = ReadWideString(infile, data.idSize);
				if (id.empty())
					return false;
				_specialKeywords[id] = static_cast<unsigned int>(data.id);
			}
			else if (header.header == "OTFUNC")
			{
				ObjectTypeFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				DataTypes dt = static_cast<DataTypes>(data.dt);
				for (auto i = 0; i < data.size; i++)
				{
					ObjectTypeFileData dData;
					infile.read(reinterpret_cast<char*>(&dData), sizeof(dData));
					if (infile.fail())
						return false;
					std::wstring read = ReadWideString(infile, dData.size);
					if (read.empty())
						return false;

					_objectTypeFunctions[dt][read] = static_cast<unsigned int>(dData.dt);
				}
			}
			else if (header.header == "RACES")
			{
				RaceFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				_raceData[data.id] = RaceData();
				_raceData[data.id].id = data.id;

				_raceData[data.id].code = ReadWideString(infile, data.codeSize);
				if (_raceData[data.id].code.empty() && data.codeSize > 0)
					return false;
				_raceData[data.id].name = ReadWideString(infile, data.nameSize);
				if (_raceData[data.id].name.empty() && data.nameSize > 0)
					return false;
				_raceData[data.id].desc = ReadWideString(infile, data.descSize);
				if (_raceData[data.id].desc.empty() && data.descSize > 0)
					return false;
				_races[_raceData[data.id].code] = data.id;
				_constData[_raceData[data.id].code] = ConstantData(DataTypes::Race, _raceData[data.id].code, data.id);
			}
			else if (header.header == "PROPERTIES")
			{
				PropertiesData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				std::wstring name = ReadWideString(infile, data.nameSize);
				std::wstring desc = ReadWideString(infile, data.descSize);
				_objectProperties[name] = { data.getterID, data.setterID, desc };
			}
			else if (header.header == "CATEGORY")
			{
				CategoryFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				CategoryData cat;
				cat.id = data.id;
				cat.parent = data.parent;
				cat.name = ReadWideString(infile, data.nameSize);
				if (cat.name.empty() && data.nameSize > 0)
					return false;
				_categories.push_back(cat);
			}
			else if (header.header == "CATMAP")
			{
				CategoryMapFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				std::vector<unsigned int> ids;
				for (unsigned int k = 0; k < data.count; k++)
				{
					uint32_t v;
					infile.read(reinterpret_cast<char*>(&v), sizeof(v));
					if (infile.fail())
						return false;
					ids.push_back(v);
				}
				// CATMAP comes after GFUNC/OFUNC, so the function slot exists already
				if (data.funcId < _functionData.size())
					_functionData[data.funcId].categories = ids;
			}
			else if (header.header == "CUSTOM")
			{
				CustomFileData data;
				infile.read(reinterpret_cast<char*>(&data), sizeof(data));
				if (infile.fail())
					return false;

				DataTypes dt = static_cast<DataTypes>(data.datatype);
				_customData[dt] = CustomData();
				_customData[dt].datatype = dt;
				_customData[dt].isStringData = data.isString;
				_customNsDirty = true;

				// v2+ sections carry the namespace fields; v1 files simply have none
				unsigned short groupNsSize = 0;
				if (header.version >= 2)
				{
					infile.read(reinterpret_cast<char*>(&groupNsSize), sizeof(groupNsSize));
					if (infile.fail())
						return false;
				}

				std::wstring read = ReadWideString(infile, data.nameSize);
				if (read.empty() && data.nameSize > 0)
					return false;
				_customData[dt].name = read;
				read = ReadWideString(infile, data.descSize);
				if (read.empty() && data.descSize > 0)
					return false;
				_customData[dt].desc = read;
				if (header.version >= 2)
				{
					read = ReadWideString(infile, groupNsSize);
					if (read.empty() && groupNsSize > 0)
						return false;
					_customData[dt].ns = read;
				}

				for (unsigned int i = 0; i < data.entries; i++)
				{
					CustomEntryFileData data;
					infile.read(reinterpret_cast<char*>(&data), sizeof(data));
					if (infile.fail())
						return false;

					unsigned short aliasSize = 0;
					if (header.version >= 2)
					{
						infile.read(reinterpret_cast<char*>(&aliasSize), sizeof(aliasSize));
						if (infile.fail())
							return false;
					}

					CustomDataEntry entry;
					entry.code = ReadWideString(infile, data.codeSize);
					if (entry.code.empty() && data.codeSize > 0)
						return false;
					entry.desc = ReadWideString(infile, data.descSize);
					if (entry.desc.empty() && data.descSize > 0)
						return false;
					entry.strID = ReadWideString(infile, data.idSize);
					if (entry.strID.empty() && data.idSize > 0)
						return false;
					entry.intID = data.id;
					if (header.version >= 2)
					{
						entry.nsAlias = ReadWideString(infile, aliasSize);
						if (entry.nsAlias.empty() && aliasSize > 0)
							return false;
					}

					_customData[dt].entries[entry.code] = entry;
					unsigned int keyID = 0;
					if (_customData[dt].isStringData)
					{
						keyID = static_cast<unsigned int>(_customData[dt].strKeys.size());
						_customData[dt].strKeys.push_back(entry.strID);
						_customData[dt].strLookup[entry.strID] = entry.code;
					}
					else
					{
						keyID = static_cast<unsigned int>(_customData[dt].intKeys.size());
						_customData[dt].intKeys.push_back(entry.intID);
						_customData[dt].intLookup[entry.intID] = entry.code;
					}
					_customData[dt].keyMap[entry.code] = keyID;
					_constData[entry.code] = ConstantData(DataTypes::Custom, entry.code, keyID, _customData[dt].datatype);
					_constData[entry.code].setStrData(entry.strID);
				}
			}
			else if (header.header == "MESSAGE")
			{
				uint32_t idSize = 0, textSize = 0;
				infile.read(reinterpret_cast<char*>(&idSize), sizeof(idSize));
				if (infile.fail() || idSize > MAX_DATA_STRING) return false;
				std::string id(idSize, '\0');
				if (idSize) infile.read(&id[0], idSize);
				infile.read(reinterpret_cast<char*>(&textSize), sizeof(textSize));
				if (infile.fail() || textSize > MAX_DATA_STRING) return false;
				std::string text(textSize, '\0');
				if (textSize) infile.read(&text[0], textSize);
				if (infile.fail()) return false;
				_messages[id] = text;
			}
			else if (header.header == "MACRO")
			{
				// Read one macro per inner loop iteration
				MacroData macro;
				macro.hasBlock = false;

				unsigned short nameSize;
				infile.read(reinterpret_cast<char*>(&nameSize), sizeof(nameSize));
				if (infile.fail()) return false;
				macro.name = ReadWideString(infile, nameSize);

				unsigned short argCount;
				infile.read(reinterpret_cast<char*>(&argCount), sizeof(argCount));
				if (infile.fail()) return false;

				unsigned short routineCount;
				infile.read(reinterpret_cast<char*>(&routineCount), sizeof(routineCount));
				if (infile.fail()) return false;

				unsigned char hasBlock;
				infile.read(reinterpret_cast<char*>(&hasBlock), sizeof(hasBlock));
				if (infile.fail()) return false;
				macro.hasBlock = (hasBlock != 0);

				for (unsigned short ai = 0; ai < argCount; ai++)
				{
					unsigned short argNameSize;
					infile.read(reinterpret_cast<char*>(&argNameSize), sizeof(argNameSize));
					if (infile.fail()) return false;
					macro.argNames.push_back(ReadWideString(infile, argNameSize));
				}

				for (unsigned short ri = 0; ri < routineCount; ri++)
				{
					MacroRoutineLine rline;
					unsigned char rtype;
					infile.read(reinterpret_cast<char*>(&rtype), sizeof(rtype));
					if (infile.fail()) return false;
					rline.type = static_cast<MacroRoutineLine::Type>(rtype);

					unsigned short textSize;
					infile.read(reinterpret_cast<char*>(&textSize), sizeof(textSize));
					if (infile.fail()) return false;

					unsigned short funcArgCount;
					infile.read(reinterpret_cast<char*>(&funcArgCount), sizeof(funcArgCount));
					if (infile.fail()) return false;

					if (textSize > 0)
						rline.text = ReadWideString(infile, textSize);

					for (unsigned short fi = 0; fi < funcArgCount; fi++)
					{
						MacroRoutineLine::FuncArg fa;
						uint32_t fid;
						short argPos;
						infile.read(reinterpret_cast<char*>(&fid), sizeof(fid));
						infile.read(reinterpret_cast<char*>(&argPos), sizeof(argPos));
						if (infile.fail()) return false;
						fa.funcId = static_cast<unsigned int>(fid);
						fa.argPos = static_cast<int>(argPos);
						rline.funcArgs.push_back(fa);
					}

					macro.routine.push_back(rline);
				}

				if (!macro.name.empty())
					_macros[macro.name] = macro;
			}
		}

		// SCRIPTS is handled outside the j loop since it manages its own iteration
		if (header.header == "SCRIPTS")
		{
			for (unsigned int si = 0; si < header.count; si++)
			{
				ScriptDef s;

				unsigned short nameSize;
				infile.read(reinterpret_cast<char*>(&nameSize), sizeof(nameSize));
				if (infile.fail()) return false;
				s.name = ReadWideString(infile, nameSize);

				unsigned int rtCount;
				infile.read(reinterpret_cast<char*>(&rtCount), sizeof(rtCount));
				if (infile.fail()) return false;
				for (unsigned int ri = 0; ri < rtCount; ri++)
				{
					unsigned int dtVal;
					infile.read(reinterpret_cast<char*>(&dtVal), sizeof(dtVal));
					if (infile.fail()) return false;
					s.returnTypes.insert(static_cast<DataTypes>(dtVal));
				}

				if (header.version >= 3)
				{
					unsigned short descSize;
					infile.read(reinterpret_cast<char*>(&descSize), sizeof(descSize));
					if (infile.fail()) return false;
					s.description = ReadWideString(infile, descSize);
				}
				if (header.version >= 4)
				{
					unsigned char scriptFlags;
					infile.read(reinterpret_cast<char*>(&scriptFlags), sizeof(scriptFlags));
					if (infile.fail()) return false;
					s.fromXs = (scriptFlags & 1) != 0;
				}

				unsigned int argCount;
				infile.read(reinterpret_cast<char*>(&argCount), sizeof(argCount));
				if (infile.fail()) return false;
				for (unsigned int ai = 0; ai < argCount; ai++)
				{
					ScriptArgDef arg;
					unsigned int pd;
					infile.read(reinterpret_cast<char*>(&pd), sizeof(pd));
					if (infile.fail()) return false;
					arg.pardef = static_cast<ParDef>(pd);

					unsigned short argNameSize;
					infile.read(reinterpret_cast<char*>(&argNameSize), sizeof(argNameSize));
					if (infile.fail()) return false;
					arg.name = ReadWideString(infile, argNameSize);

					unsigned short argDescSize;
					infile.read(reinterpret_cast<char*>(&argDescSize), sizeof(argDescSize));
					if (infile.fail()) return false;
					arg.desc = ReadWideString(infile, argDescSize);

					if (header.version >= 2)
					{
						unsigned short altCount;
						infile.read(reinterpret_cast<char*>(&altCount), sizeof(altCount));
						if (infile.fail()) return false;
						for (unsigned short k = 0; k < altCount; k++)
						{
							unsigned int altVal;
							infile.read(reinterpret_cast<char*>(&altVal), sizeof(altVal));
							if (infile.fail()) return false;
							arg.altPardefs.push_back(static_cast<ParDef>(altVal));
						}
					}

					s.args.push_back(arg);
				}

				if (!s.name.empty())
					_scripts[s.name] = s;
			}
		}
	}

	infile.close();
	return true;
}

bool CScriptData::_writeHeader(std::ofstream& out, const std::string& name, unsigned int version, unsigned int count)
{
	DataFileHeaderRaw header;
	header.version = version;
	memset(header.header, 0, sizeof(header.header));
#ifdef _WIN32
	strcpy_s(header.header, name.c_str());
#else
	strncpy(header.header, name.c_str(), sizeof(header.header) - 1);
#endif
	// progress of saving: the sections are counted (XSCRIPTDATA itself is the file header, saveData writes 22 sections after it)
	if (name != "XSCRIPTDATA")
	{
		static unsigned long section = 0;
		if (name == "GAMEDATA") section = 0;   // the first section
		xscriptLibProgress(L"write-data", std::wstring(name.begin(), name.end()), section < 22 ? section : 21, 22);
		++section;
	}
	// set the count to the number of data entries that follows
	header.count = count;
	out.write(reinterpret_cast<char*>(&header), sizeof(header));
	if (out.bad())
		return false;

	return true;
}

CScriptData::DataFileHeader CScriptData::_readHeader(std::ifstream& in, short version)
{
	DataFileHeaderRaw header;
	in.read(reinterpret_cast<char*>(&header), sizeof(header));
	if (!in.good())
		return DataFileHeader({ false });

	// check the version if specified
	if (version && header.version > version)
		return DataFileHeader({ false });

	return { true, header.header, static_cast<unsigned int>(header.version), static_cast<unsigned int>(header.count) };
}

bool CScriptData::_writeFunction(std::ofstream& out, const std::wstring& name, unsigned int id)
{
	auto* funcData = &_functionData[id];
	FunctionFileData data;
	data.id = static_cast<uint32_t>(id);
	data.idSize = static_cast<unsigned short>(name.size());
	data.descSize = static_cast<unsigned short>(funcData->description.size());
	data.flags = (funcData->allowNull ? 1 : 0) | (funcData->allowNullObject ? 2 : 0) | (funcData->refTrueTypes.empty() ? 0 : 4);
	data.argCount = static_cast<unsigned short>(funcData->arguments.size());
	data.refObj = static_cast<unsigned short>(funcData->refObjType.size());
	data.exampleSize = static_cast<unsigned short>(funcData->example.size());
	data.orderCount = static_cast<unsigned short>(funcData->order.size());
	data.returnArg = static_cast<unsigned short>(funcData->returnArgument);
	data.returnType = static_cast<unsigned short>(funcData->returnValueType);
	data.returnCount = static_cast<unsigned short>(funcData->returnValue.size());
	data.undefinedArgs = funcData->undefinedCount;
	data.commandTextSize = static_cast<unsigned short>(funcData->commandText.size());
	out.write(reinterpret_cast<char*>(&data), sizeof(data));
	if (out.bad())
		return false;
	if (!WriteWideString(out, name))
		return false;
	if (!WriteWideString(out, funcData->description))
		return false;
	if (!WriteWideString(out, funcData->example))
		return false;

	for (auto itr = funcData->order.begin(); itr != funcData->order.end(); itr++)
	{
		unsigned short size = static_cast<unsigned short>(itr->size());
		out.write(reinterpret_cast<char*>(&size), sizeof(size));
		if (out.bad())
			return false;
		if (!WriteWideString(out, *itr))
			return false;
	}
	for (auto itr = funcData->refObjType.begin(); itr != funcData->refObjType.end(); itr++)
	{
		uint32_t val = static_cast<uint32_t>(*itr);
		out.write(reinterpret_cast<char*>(&val), sizeof(val));
		if (out.bad())
			return false;
	}
	for (auto itr = funcData->returnValue.begin(); itr != funcData->returnValue.end(); itr++)
	{
		uint32_t val = static_cast<uint32_t>(*itr);   // must match refObjType write above
		out.write(reinterpret_cast<char*>(&val), sizeof(val));
		if (out.bad())
			return false;
	}
	if (!funcData->refTrueTypes.empty())   // flag bit 2: the truetypes list (count, then the types)
	{
		uint32_t n = static_cast<uint32_t>(funcData->refTrueTypes.size());
		out.write(reinterpret_cast<char*>(&n), sizeof(n));
		for (auto itr = funcData->refTrueTypes.begin(); itr != funcData->refTrueTypes.end(); itr++)
		{
			uint32_t val = static_cast<uint32_t>(*itr);
			out.write(reinterpret_cast<char*>(&val), sizeof(val));
		}
		if (out.bad())
			return false;
	}

	for (auto itr = funcData->arguments.begin(); itr != funcData->arguments.end(); itr++)
	{
		FunctionArgFileData aData;
		aData.id = static_cast<uint32_t>(itr->pardef);
		aData.descSize = static_cast<unsigned short>(itr->description.size());
		aData.groupSize = static_cast<unsigned short>(itr->constGroup ? itr->constGroup->name.size() : 0);
		aData.flags = (itr->scriptCheck ? 1 : 0) | (itr->altPardefs.empty() ? 0 : 2);   // bit 1 = extra pardefs follow the group name
		out.write(reinterpret_cast<char*>(&aData), sizeof(aData));
		if (out.bad())
			return false;
		if (!WriteWideString(out, itr->description))
			return false;
		if (itr->constGroup)
		{
			if (!WriteWideString(out, itr->constGroup->name))
				return false;
		}
		if (!itr->altPardefs.empty())
		{
			unsigned short altCount = static_cast<unsigned short>(itr->altPardefs.size());
			out.write(reinterpret_cast<char*>(&altCount), sizeof(altCount));
			for (ParDef alt : itr->altPardefs)
			{
				uint32_t altVal = static_cast<uint32_t>(alt);
				out.write(reinterpret_cast<char*>(&altVal), sizeof(altVal));
			}
			if (out.bad())
				return false;
		}
	}

	if (!funcData->commandText.empty())
	{
		if (!WriteWideString(out, funcData->commandText))
			return false;
	}

	return true;
}

bool CScriptData::_readFunction(std::ifstream& in, std::map<const std::wstring, unsigned int>& list)
{
	FunctionFileData data;
	in.read(reinterpret_cast<char*>(&data), sizeof(data));
	if (in.fail())
		return false;
	std::wstring id = ReadWideString(in, data.idSize);
	if (id.empty())
		return false;

	list[id] = data.id;

	if (data.id > MAX_DATA_ID)
		return false;
	if (data.id >= _functionData.size())
		_functionData.resize(data.id + 1);

	_functionData[data.id].id = data.id;
	_functionData[data.id].allowNull = (data.flags & 1) != 0;
	_functionData[data.id].allowNullObject = (data.flags & 2) != 0;
	_functionData[data.id].undefinedCount = data.undefinedArgs;
	_functionData[data.id].returnArgument = data.returnArg;
	_functionData[data.id].returnValueType = static_cast<RetVarType>(data.returnType);
	_functionData[data.id].name = id;
	_functionData[data.id].arguments.clear();
	_functionData[data.id].order.clear();
	_functionData[data.id].refObjType.clear();
	_functionData[data.id].returnValue.clear();
	_functionData[data.id].refTrueTypes.clear();

	std::wstring read = ReadWideString(in, data.descSize);
	if (read.empty() && data.descSize > 0)
		return false;
	_functionData[data.id].description = read;

	read = ReadWideString(in, data.exampleSize);
	if (read.empty() && data.exampleSize > 0)
		return false;
	_functionData[data.id].example = read;

	for (auto i = 0; i < data.orderCount; i++)
	{
		unsigned short size;
		in.read(reinterpret_cast<char*>(&size), sizeof(size));
		if (in.fail())
			return false;

		if (size)
		{
			read = ReadWideString(in, size);
			if (read.empty())
				return false;
			_functionData[data.id].order.push_back(read);
		}
	}

	for (auto i = 0; i < data.refObj; i++)
	{
		uint32_t val;
		in.read(reinterpret_cast<char*>(&val), sizeof(val));
		if (in.fail())
			return false;
		_functionData[data.id].refObjType.insert(static_cast<DataTypes>(val));
	}

	for (auto i = 0; i < data.returnCount; i++)
	{
		uint32_t val;
		in.read(reinterpret_cast<char*>(&val), sizeof(val));
		if (in.fail())
			return false;
		_functionData[data.id].returnValue.insert(static_cast<DataTypes>(val));
	}

	if (data.flags & 4)   // the truetypes list
	{
		uint32_t n = 0;
		in.read(reinterpret_cast<char*>(&n), sizeof(n));
		if (in.fail() || n > 256)
			return false;
		for (uint32_t i = 0; i < n; i++)
		{
			uint32_t val;
			in.read(reinterpret_cast<char*>(&val), sizeof(val));
			if (in.fail())
				return false;
			_functionData[data.id].refTrueTypes.insert(static_cast<DataTypes>(val));
		}
	}

	for (auto i = 0; i < data.argCount; i++)
	{
		FunctionArgFileData aData;
		in.read(reinterpret_cast<char*>(&aData), sizeof(aData));
		if (in.fail())
			return false;

		read = ReadWideString(in, aData.descSize);
		if (read.empty() && aData.descSize > 0)
			return false;

		ConstGroup* group = NULL;
		if (aData.groupSize)
		{
			std::wstring groupName = ReadWideString(in, aData.groupSize);
			if (groupName.empty() && aData.groupSize > 0)
				return false;
			auto findItr = _constantGroups.find(groupName);
			if (findItr != _constantGroups.end())
				group = &findItr->second;
		}

		_functionData[data.id].arguments.push_back({ static_cast<ParDef>(aData.id), read, group, (aData.flags & 1) != 0 });
		if (aData.flags & 2)
		{
			unsigned short altCount = 0;
			in.read(reinterpret_cast<char*>(&altCount), sizeof(altCount));
			if (in.fail())
				return false;
			for (unsigned short a = 0; a < altCount; a++)
			{
				uint32_t altVal = 0;
				in.read(reinterpret_cast<char*>(&altVal), sizeof(altVal));
				if (in.fail())
					return false;
				_functionData[data.id].arguments.back().altPardefs.push_back(static_cast<ParDef>(altVal));
			}
		}
	}

	if (data.commandTextSize > 0)
	{
		read = ReadWideString(in, data.commandTextSize);
		if (read.empty() && data.commandTextSize > 0)
			return false;
		_functionData[data.id].commandText = read;
	}

	return true;
}
bool CScriptData::loadData(const std::wstring& filename)
{
	const bool ok = loadBinaryData(filename);
	if (ok) XScript::messages::setDataMessages(_messages);   // the compiler's texts of this data file
	return ok;
}

// ── viewData ──────────────────────────────────────────────────────────────────
// Loads a binary data file and prints its contents in human-readable form.
// Called by --viewdata <file.dat>.
bool CScriptData::viewData(const std::wstring& filename, const std::vector<std::string>& sections, bool verbose) const
{
	// We need a temporary mutable instance to load the binary data into.
	CScriptData tmp;
	if (!tmp.loadBinaryData(filename))
	{
		std::wcout << L"Failed to load data file: " << filename << L"\n"
		           << L"(wrong version, or file not found — rebuild with --builddata)\n";
		return false;
	}

	// Build a lookup set for O(1) section membership tests.
	// When sections is empty, all sections are shown (no filter).
	std::unordered_set<std::string> filter(sections.begin(), sections.end());
	auto want = [&](const std::string& name) -> bool {
		return filter.empty() || filter.count(name) > 0;
	};

	auto sep = [](const std::string& title) {
		std::string line(60, '-');
		std::cout << "\n" << line << "\n  " << title << "\n" << line << "\n";
	};

	std::wcout << L"Data file: " << filename << L"\n";

	// ── GameData ──
	if (want("GAMEDATA"))
	{
		sep("GAMEDATA");
		std::wcout << L"  language : " << tmp._gameData.language << L"\n";
	}

	// ── DATATYPE ──
	if (want("DATATYPE"))
	{
		sep("DATATYPES (" + std::to_string(tmp._dataTypesData.size()) + ")");
		for (auto it = tmp._dataTypesData.begin(); it != tmp._dataTypesData.end(); ++it)
			std::wcout << L"  [" << it->first << L"] " << it->second.name << L" (prefix: " << it->second.prefix << L")\n";
	}

	// ── PARDEF ──
	if (want("PARDEF"))
	{
		sep("PARDEFS (" + std::to_string(tmp._pardefData.size()) + ")");
		for (size_t i = 0; i < tmp._pardefData.size(); ++i)
		{
			const auto& pd = tmp._pardefData[i];
			if (!pd.code.empty())
				std::wcout << L"  [" << i << L"] " << pd.code << L" (" << pd.name << L")\n";
		}
	}

	// ── WARES ──
	if (want("WARES"))
	{
		sep("WARE TYPES (" + std::to_string(tmp._wareTypesData.size()) + ")");
		for (auto it = tmp._wareTypesData.begin(); it != tmp._wareTypesData.end(); ++it)
			std::wcout << L"  [" << it->first << L"] " << it->second.id << L" / " << it->second.name << L"\n";
	}

	// ── CONSTGROUP ──
	if (want("CONSTGROUP"))
	{
		sep("CONSTANT GROUPS (" + std::to_string(tmp._constantGroups.size()) + ")");
		for (auto it = tmp._constantGroups.begin(); it != tmp._constantGroups.end(); ++it)
			std::wcout << L"  " << it->first << L" (ns=" << (it->second.ns ? L"true" : L"false") << L")\n";
	}

	// ── CONSTANTNS + CONSTANTS (shown together; either flag enables this block) ──
	if (want("CONSTANTNS") || want("CONSTANTS"))
	{
		sep("CONSTANTS (" + std::to_string(tmp._constants.size()) + ")");
		for (auto it = tmp._constants.begin(); it != tmp._constants.end(); ++it)
			std::wcout << L"  [" << it->first << L"] " << it->second << L"\n";
	}

	// ── OBJCMDS ──
	if (want("OBJCMDS"))
	{
		sep("OBJECT COMMAND LISTS (" + std::to_string(tmp._commands.size()) + " lists)");
		for (auto it = tmp._commands.begin(); it != tmp._commands.end(); ++it)
		{
			const auto& cmds = it->second;
			std::wcout << L"  List: " << cmds.name << L" (" << cmds.data.size() << L" entries)\n";
			for (auto jt = cmds.data.begin(); jt != cmds.data.end(); ++jt)
				std::wcout << L"    [" << jt->first << L"] " << jt->second.name << L"\n";
		}
	}

	// ── GFUNC (global function name→id map) ──
	if (want("GFUNC"))
	{
		sep("GLOBAL FUNCTIONS (" + std::to_string(tmp._globalFunctions.size()) + ")");
		for (auto it = tmp._globalFunctions.begin(); it != tmp._globalFunctions.end(); ++it)
			std::wcout << L"  " << it->first << L" -> " << it->second << L"\n";
	}

	// ── GALIAS (function slot details: id, name, commandText, description) ──
	if (want("GALIAS"))
	{
		sep("FUNCTION ALIASES / SLOTS (" + std::to_string(tmp._functionData.size()) + " slots)");
		for (const auto& f : tmp._functionData)
		{
			if (f.name.empty())
				continue; // unused slot
			std::wcout << L"  [" << f.id << L"] " << f.name;
			if (!f.commandText.empty())
				std::wcout << L"\n      commandText : \"" << f.commandText << L"\"";
			else
				std::wcout << L"  (no commandText)";
			if (!f.description.empty())
				std::wcout << L"\n      description : " << f.description;
			std::wcout << L"\n";
		}
	}

	// ── NSFUNC (namespace functions) ──
	if (want("NSFUNC"))
	{
		sep("NAMESPACE FUNCTIONS (" + std::to_string(tmp._namespaceFunctions.size()) + " namespaces)");
		for (auto it = tmp._namespaceFunctions.begin(); it != tmp._namespaceFunctions.end(); ++it)
		{
			std::wcout << L"  namespace: " << it->first << L"\n";
			for (auto jt = it->second.begin(); jt != it->second.end(); ++jt)
				std::wcout << L"    " << jt->first << L" -> " << jt->second << L"\n";
		}
	}

	// ── OFUNC (object/special functions) ──
	if (want("OFUNC"))
	{
		sep("OBJECT FUNCTIONS — see GALIAS slots for full list");
	}

	// ── SFUNC (special functions) ──
	if (want("SFUNC"))
	{
		sep("SPECIAL FUNCTIONS (" + std::to_string(tmp._specialFunctions.size()) + ")");
		for (auto it = tmp._specialFunctions.begin(); it != tmp._specialFunctions.end(); ++it)
			std::wcout << L"  [" << static_cast<int>(it->first) << L"] -> " << it->second << L"\n";
	}

	// ── SPECIALKEY ──
	if (want("SPECIALKEY"))
	{
		sep("SPECIAL KEYWORDS (" + std::to_string(tmp._specialKeywords.size()) + ")");
		for (auto it = tmp._specialKeywords.begin(); it != tmp._specialKeywords.end(); ++it)
			std::wcout << L"  " << it->first << L" -> " << it->second << L"\n";
	}

	// ── OTFUNC (other/task functions — shown via GALIAS slots) ──
	if (want("OTFUNC"))
	{
		sep("OTHER TASK FUNCTIONS — see GALIAS slots for full list");
	}

	// ── RACES ──
	if (want("RACES"))
	{
		sep("RACES (" + std::to_string(tmp._raceData.size()) + ")");
		for (auto it = tmp._raceData.begin(); it != tmp._raceData.end(); ++it)
			std::wcout << L"  [" << it->first << L"] " << it->second.code << L" / " << it->second.name << L"\n";
	}

	// ── CATEGORY (command menu tree, with the number of commands directly in each) ──
	if (want("CATEGORY") || want("CATMAP"))
	{
		sep("CATEGORIES (" + std::to_string(tmp._categories.size()) + ")");
		for (const auto& c : tmp._categories)
		{
			size_t n = 0;
			for (const auto& f : tmp._functionData)
				if (std::find(f.categories.begin(), f.categories.end(), c.id) != f.categories.end())
					n++;
			std::wcout << L"  [" << c.id << L"] " << c.name << L"  (parent=" << c.parent << L", commands=" << n << L")\n";
		}
	}

	// ── PROPERTIES ──
	if (want("PROPERTIES"))
	{
		sep("OBJECT PROPERTIES (" + std::to_string(tmp._objectProperties.size()) + ")");
		for (auto it = tmp._objectProperties.begin(); it != tmp._objectProperties.end(); ++it)
			std::wcout << L"  " << it->first << L" (getter=" << it->second.getter() << L", setter=" << it->second.setter() << L")\n";
	}

	// ── CUSTOM (custom datatype groups and their entries) ──
	if (want("CUSTOM"))
	{
		sep("CUSTOM DATATYPES (" + std::to_string(tmp._customData.size()) + ")");

		auto clean = [](const std::wstring& str) -> std::wstring {
			std::wstring out;
			for (wchar_t c : str)
				if (c >= 0x20 && c != 0x7F)
					out += c;
			return out;
		};

		std::vector<const CustomData*> groups;
		for (const auto& kv : tmp._customData)
			groups.push_back(&kv.second);
		std::sort(groups.begin(), groups.end(), [](const CustomData* a, const CustomData* b) {
			return a->name < b->name;
		});

		for (const CustomData* g : groups)
		{
			std::wcout << L"  " << clean(g->name) << L"  (" << clean(tmp.getDataTypeName(g->datatype)) << L", "
			           << (g->isStringData ? L"string" : L"int") << L" ids, " << g->entries.size() << L" entries)\n";

			if (!verbose)
				continue;

			for (const auto& kv : g->entries)
			{
				const CustomDataEntry& e = kv.second;

				// Namespaced form (data-file namespace/namespaceAlias, else code prefix, else group name)
				std::wstring nsName, member;
				resolveCustomNamespace(*g, e, nsName, member);

				std::wcout << L"      " << clean(e.code) << L"  =>  " << clean(nsName) << L"::" << clean(member)
				           << L"  id=" << (g->isStringData ? clean(e.strID) : std::to_wstring(e.intID));
				if (!e.desc.empty())
					std::wcout << L"  - " << clean(e.desc);
				std::wcout << L"\n";
			}
		}
	}

	// ── MACRO ──
	if (want("MACRO"))
	{
		sep("MACROS (" + std::to_string(tmp._macros.size()) + ")");
		for (auto it = tmp._macros.begin(); it != tmp._macros.end(); ++it)
			std::wcout << L"  " << it->first << L"\n";
	}

	// ── SCRIPTS ──
	if (want("SCRIPTS"))
	{
		sep("SCRIPTS (" + std::to_string(tmp._scripts.size()) + ")");

		// Collect and sort by script name
		std::vector<const CScriptData::ScriptDef*> sorted;
		sorted.reserve(tmp._scripts.size());
		for (const auto& kv : tmp._scripts)
			sorted.push_back(&kv.second);
		std::sort(sorted.begin(), sorted.end(), [](const CScriptData::ScriptDef* a, const CScriptData::ScriptDef* b) {
			return a->name < b->name;
		});

		// Helper: strip non-printable wide characters that can corrupt wcout
		auto sanitiseW = [](const std::wstring& s) -> std::wstring {
			std::wstring out;
			out.reserve(s.size());
			for (wchar_t c : s)
			{
				if (c >= 0x20 && c != 0x7F) // keep printable + extended; drop control chars
					out += c;
			}
			return out;
		};

		for (const auto* sd : sorted)
		{
			// Reset wcout in case a previous entry left it in an error state
			if (!std::wcout)
				std::wcout.clear();

			// Script name
			std::wcout << L"  " << sd->name << L"\n";

			// Without --verbose, list names only
			if (!verbose)
				continue;

			if (!sd->description.empty())
				std::wcout << L"    description: " << sanitiseW(sd->description) << L"\n";
			std::wcout << L"    source: " << (sd->fromXs ? L".xs" : L"compiled .xml/.pck") << L"\n";

			// Return type(s)
			if (sd->returnTypes.empty())
			{
				std::wcout << L"      return : (unknown)\n";
			}
			else
			{
				std::wstring retStr;
				for (const auto& rt : sd->returnTypes)
				{
					if (!retStr.empty()) retStr += L", ";
					retStr += tmp.getDataTypeName(rt);
				}
				std::wcout << L"      return : " << retStr << L"\n";
			}

			// Arguments
			if (sd->args.empty())
			{
				std::wcout << L"      args   : (none)\n";
			}
			else
			{
				for (size_t i = 0; i < sd->args.size(); ++i)
				{
					const auto& arg = sd->args[i];
					// Resolve pardef to a type name
					std::wstring typeName = L"?";
					const ParDefData* pd = tmp.getParDefData(arg.pardef);
					if (pd) typeName = pd->code.empty() ? pd->name : pd->code;
					for (ParDef alt : arg.altPardefs)
					{
						const ParDefData* altPd = tmp.getParDefData(alt);
						if (altPd) typeName += L"|" + (altPd->code.empty() ? altPd->name : altPd->code);
					}

					std::wcout << L"      arg[" << i << L"] : " << sanitiseW(typeName);
					if (!arg.name.empty()) std::wcout << L"  " << sanitiseW(arg.name);
					if (!arg.desc.empty()) std::wcout << L"  - " << sanitiseW(arg.desc);
					std::wcout << L"\n";
				}
			}
		}
	}

	return true;
}
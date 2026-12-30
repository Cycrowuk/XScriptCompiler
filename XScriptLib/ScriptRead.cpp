#include "pch.h"
#include <set>
#include "ScriptRead.h"
#include "Utils.h"
#include "CScriptData.h"

#include <sstream>
#include "ParseOperator.h"

#include "VFSHelper.h"

using namespace XScript;

ScriptRead::ScriptRead(CScriptData *data) : _pData(data),
	_version(0),
	_engine(0),
	_command(0),
	_inserted(0),
	_useNamespace(false)
{

}

ScriptRead::~ScriptRead()
{

}

bool ScriptRead::read(const std::wstring& filename)
{
	std::vector<wchar_t> buffer;
	if (!VFSHelper_ReadFile(filename.c_str(), buffer))
		throw XScript::Exception("Unable to open file for reading");

	rapidxml::xml_document<wchar_t>* doc = new rapidxml::xml_document<wchar_t>();
	try
	{
		doc->parse<0>(buffer.data());
	}
	catch (const rapidxml::parse_error& e)
	{
		// Diagnostic: rapidxml's reason, offset, and the first few characters of the data
		std::string msg = std::string("Unable to parse script file (invalid XML): ") + e.what();
		const wchar_t* where = e.where<wchar_t>();
		if (where >= buffer.data() && where < buffer.data() + buffer.size())
			msg += " at offset " + std::to_string(where - buffer.data());
		msg += ", first chars:";
		char hex[8];
		for (size_t i = 0; i < buffer.size() && i < 12; i++)
		{
			sprintf_s(hex, " %04X", static_cast<unsigned int>(buffer[i]));
			msg += hex;
		}
		delete doc;
		throw XScript::Exception(msg.c_str());
	}

	rapidxml::xml_node<wchar_t>* root_node = doc->first_node(L"script");
	if (!root_node)
	{
		delete doc;
		throw XScript::Exception("No <script> node found in file");
	}

	rapidxml::xml_node<wchar_t>* code_node = root_node->first_node(L"codearray");
	if (!code_node)
	{
		delete doc;
		throw XScript::Exception("No <codearray> node found in file");
	}

	rapidxml::xml_node<wchar_t>* main_node = code_node->first_node(L"sval");
	if (!main_node)
	{
		delete doc;
		throw XScript::Exception("Invalid codearray found in file");
	}

	bool isArray = false;
	unsigned int arraySize = 0;
	// check to make sure the item is valid, it should be array of 10 items
	for (rapidxml::xml_attribute<wchar_t>* attr = main_node->first_attribute(); attr; attr = attr->next_attribute())
	{
		std::wstring name = attr->name();
		std::wstring val = attr->value();
		if (name == L"type" && val == L"array")
			isArray = true;
		else if (name == L"size")
			arraySize = XScript::Utils::toInt(val);
	}

	if(!isArray || arraySize != 10)
	{
		delete doc;
		throw XScript::Exception("Invalid codearray found in file");
	}

	unsigned int codePos = 0;
	for (rapidxml::xml_node<wchar_t>* node = main_node->first_node(); node; node = node->next_sibling(), ++codePos)
	{
		std::wstring name = node->name();
		if (name == L"sval")
		{
			bool success = true;
			switch (codePos)
			{
			case 0:
				success = _readName(node);
				break;
			case 1:
				success = _readEngine(node);
				break;
			case 2:
				success = _readDesc(node);
				break;
			case 3:
				success = _readVersion(node);
				break;
			case 5:
				success = _readVariables(node);
				break;
			case 6:
				success = _readCode(node);
				break;
			case 7:
				success = _readArguments(node);
				break;
			case 8:
				success = _readHiddenItems(node);
				break;
			case 9:
				success = _readCommandType(node);
				break;
			}
			if (!success)
				break;
		}
	}

//	in.close();

	delete doc;
	return true;
}

bool ScriptRead::write(const std::wstring& outfile)
{
	WOFSTREAM_OPEN(out, outfile);
	if (out.bad())
		throw XScript::Exception("Unable to open file for writing");

	if (_version)
		out << L"#VERSION " << _version << std::endl;
	if (!_desc.empty())
		out << L"#DESCRIPTION \"" << _desc << "\"" << std::endl;

	if (_command)
	{
		auto cmd = _pData->getCommand(DataTypes::ObjectCommand, _command);
		if (cmd)
			out << L"#COMMAND " << cmd->id << std::endl;
	}

	out << std::endl;

	// ── Pre-scan: identify sub block regions ────────────────────────────────
	// A sub block is a defineLabelCommand entry followed (at brace depth 0,
	// i.e. not inside a nested if/while) by an endsub entry.  Everything
	// before the first such label belongs to main's body; everything from
	// the first label onward is one or more sub blocks.
	// We find the index of the first label that is at the top level.
	// A label is only a sub when it is called with gosub (or is named "sub.xxx"): a plain label that is the target of
	// a goto (e.g. a "Restart:" at the top of the script) must stay a label, even when a later sub has an endsub.
	std::set<std::wstring> gosubTargets;
	for (const FunctionData& fd : _commands)
		if (fd.data && fd.data->id == _pData->gosubCommand() && !fd.arguments.empty())
		{
			auto li = _labels.find(fd.arguments.front());
			if (li != _labels.end()) gosubTargets.insert(li->second);
		}
	auto isSubLabel = [&](const FunctionData& fd) {
		if (!fd.data || fd.data->id != _pData->defineLabelCommand() || fd.arguments.empty()) return false;
		const std::wstring& n = fd.arguments.front();
		return n.substr(0, 4) == L"sub." || gosubTargets.count(n) > 0;
	};
	size_t mainEndIdx = _commands.size(); // index of first top-level label (or end if none)
	{
		int depth = 0;
		for (size_t i = 0; i < _commands.size(); i++)
		{
			const FunctionData& fd = _commands[i];

			if (fd.isBlock && !fd.isElseCondition)
				depth++;
			else if (fd.data && fd.data->id == _pData->endCommand())
				depth--;

			if (fd.data && depth == 0 && isSubLabel(fd))
			{
				// Check that there is a matching endsub at depth 0 somewhere after
				int d2 = 0;
				for (size_t j = i + 1; j < _commands.size(); j++)
				{
					const FunctionData& fd2 = _commands[j];
					if (fd2.isBlock && !fd2.isElseCondition) d2++;
					else if (fd2.data && fd2.data->id == _pData->endCommand()) d2--;
					if (d2 == 0 && fd2.data && fd2.data->name == L"endsub")
					{
						mainEndIdx = i; // this label starts a sub block
						goto foundFirstSub;
					}
				}
			}
		}
		foundFirstSub:;
	}

	// ── Helper lambda: write a range of commands ─────────────────────────────
	auto writeCommands = [&](size_t from, size_t to, unsigned int indent)
	{
		bool isIndentNonBlock = false;
		for (size_t idx = from; idx < to; idx++)
		{
			auto itr = _commands.begin() + static_cast<ptrdiff_t>(idx);

			if (itr->isBlankLine) { out << std::endl; continue; }
			if (!itr->comment.empty()) { out << L"// " << itr->comment << std::endl; continue; }
			if (!itr->data && !itr->isExpression) { out << L"//" << std::endl; continue; }   // an empty comment line (unknown command ids are rejected when the script is read)

			bool isSpecial = itr->data ? (_pData->findSpecialKeyword(itr->data->name) == itr->data->id) : false;

			if (itr->data && itr->data->id == _pData->endCommand())
			{
				if (indent > 0) --indent;
				for (unsigned int i = 0; i < indent; i++) out << L"   ";
				out << L"}" << std::endl;
				continue;
			}
			else if (itr->data && itr->data->id == _pData->elseCommand())
			{
				for (unsigned int i = 0; i < (indent - 1); i++) out << L"   ";
				out << L"}" << std::endl;
				for (unsigned int i = 0; i < (indent - 1); i++) out << L"   ";
				out << L"else" << std::endl;
				for (unsigned int i = 0; i < (indent - 1); i++) out << L"   ";
				out << L"{" << std::endl;
				continue;
			}
			else if (itr->data && itr->data->id == _pData->hiddenGotoCommand())
				continue;
			else if (itr->data && itr->data->id == _pData->defineLabelCommand())
			{
				// Inside a sub body — plain label, emit as-is
				out << itr->arguments.front() << L":" << std::endl;
				continue;
			}
			else if (itr->data && itr->data->name == L"endsub")
			{
				// Inside a sub body — early endsub (not the closing one)
				for (unsigned int i = 0; i < indent; i++) out << L"   ";
				out << L"endsub;" << std::endl;
				if (isIndentNonBlock) { isIndentNonBlock = false; --indent; }   // the body of a braceless condition ("skip if .. / endsub")
				continue;
			}

			if (itr->isElseCondition)
			{
				if (indent > 0) --indent;
				for (unsigned int i = 0; i < indent; i++) out << L"   ";
				out << L"}" << std::endl;
			}

			for (unsigned int i = 0; i < indent; i++) out << L"   ";

			if (isIndentNonBlock) { isIndentNonBlock = false; --indent; }

			bool isCondition = false;
			if (!itr->condition.empty())
			{
				isCondition = true;
				out << itr->condition;
				++indent;
				if (!itr->isBlock) isIndentNonBlock = true;
				out << L"(";
			}
			else if (!itr->retvar.empty())
			{
				if (!itr->data || !itr->data->returnArgument)
					out << itr->retvar;
			}

			if (itr->data && itr->data == _pData->getSpecialGlobalFunction(SpecialFunction::GetArray))
			{
				out << itr->arguments.front() << L"[" << itr->arguments[1] << L"]";
				isSpecial = true;
			}
			else if (itr->data && itr->data == _pData->getSpecialGlobalFunction(SpecialFunction::SetArray))
			{
				out << itr->arguments.front() << L"[" << itr->arguments[1] << L"] = " << itr->arguments[2];
				isSpecial = true;
			}
			else
			{
				if (!itr->isExpression)
				{
					// an entry without a command is an empty comment line (unknown command ids are rejected when the script is read)
					if (!itr->data) { out << L"//" << std::endl; continue; }
					if (!itr->refobj.empty()) out << itr->refobj << L"->";

					if (_useNamespace && itr->data)
					{
						auto nsPair = _pData->findNamespaceForFunction(itr->data->id);
						if (!nsPair.first.empty())
							out << nsPair.first << L"::" << nsPair.second;
						else
							out << itr->data->name;
					}
					else
					{
						out << itr->data->name;
					}
					if (isSpecial) out << L" "; else out << L"(";
				}

				if (itr->data && (itr->data->id == _pData->gosubCommand() || itr->data->id == _pData->gotoCommand()))
				{
					auto findItr = _labels.find(itr->arguments.front());
					if (findItr == _labels.end())
						throw XScript::Exception("Missing label entry");

					std::wstring labelName = findItr->second;
					// Strip the "sub." prefix from gosub targets — the decompiler emits
					// "sub.name:" as "sub name() { }" so the gosub must match: "gosub name;"
					// (a goto to such a label is written the same way, it is the sub's name)
					if ((itr->data->id == _pData->gosubCommand() || itr->data->id == _pData->gotoCommand()) && labelName.substr(0, 4) == L"sub.")
						labelName = labelName.substr(4);
					out << labelName;
				}
				else
				{
					bool firstArg = true;
					if (itr->data && itr->data->returnArgument > 0)
					{
						out << itr->retvar.substr(0, itr->retvar.length() - 3);
						firstArg = false;
					}
					for (auto aItr = itr->arguments.begin(); aItr != itr->arguments.end(); aItr++)
					{
						if (!firstArg && !itr->isExpression) out << L", ";
						firstArg = false;
						out << *aItr;
					}
				}
			}

			if (isCondition && (itr->isExpression || isSpecial))
				out << L")";
			else if (isCondition)
				out << L"))";
			else if (isSpecial || itr->isExpression)
				out << L";";
			else
				out << L");";
			out << std::endl;

			if (itr->isBlock && !isIndentNonBlock)
			{
				for (unsigned int i = 0; i < (indent - 1); i++) out << L"   ";
				out << L"{" << std::endl;
			}
		}
	};

	// ── Write function main(...) { ... } ────────────────────────────────────
	out << L"function main(";
	{
		unsigned int i = 0;
		bool first = true;
		for (auto itr = _arguments.begin(); itr != _arguments.end(); itr++, i++)
		{
			auto data = _pData->getParDefData(itr->type);
			if (!data) continue;
			if (!first) out << L", ";
			first = false;
			out << data->code << L" $" << _variables[i];

			// Argument description goes after the variable as a string: Type $var "description"
			if (!itr->desc.empty())
			{
				std::wstring desc = itr->desc;
				for (auto& ch : desc)
				{
					if (ch == L'"') ch = L'\'';
					else if (ch == L'\r' || ch == L'\n' || ch == L'\t') ch = L' ';
				}
				out << L" \"" << desc << L"\"";
			}
		}
	}
	out << L")" << std::endl;
	out << L"{" << std::endl;

	writeCommands(0, mainEndIdx, 1);

	out << L"}" << std::endl;

	// ── Write sub blocks ─────────────────────────────────────────────────────
	// From mainEndIdx onward: each defineLabelCommand starts a new sub block,
	// closed by its matching endsub.
	if (mainEndIdx < _commands.size())
	{
		size_t i = mainEndIdx;
		while (i < _commands.size())
		{
			const FunctionData& fd = _commands[i];

			// Skip blank lines and comments between subs
			if (fd.isBlankLine) { out << std::endl; i++; continue; }
			if (!fd.comment.empty()) { out << L"// " << fd.comment << std::endl; i++; continue; }

			if (isSubLabel(fd))
			{
				// Found a sub label — find its matching endsub at depth 0
				std::wstring subName = fd.arguments.front();
				// By convention, sub labels are sometimes prefixed "sub." to
				// distinguish them from plain goto targets — strip it for the
				// block syntax since "sub myHelper()" reads better than
				// "sub sub.myHelper()".
				if (subName.substr(0, 4) == L"sub.")
					subName = subName.substr(4);
				// Subs are not strongly defined in X3 scripts: a sub runs from its label up to the next sub label (or the
				// end of the script), and an endsub (also a conditional one, "skip if .. endsub") is only a return in the
				// middle of it. Only an endsub that is the last command of the region closes the sub.
				size_t regionEnd = _commands.size();
				{
					int d = 0;
					for (size_t j = i + 1; j < _commands.size(); j++)
					{
						const FunctionData& f = _commands[j];
						if (f.isBlock && !f.isElseCondition) d++;
						else if (f.data && f.data->id == _pData->endCommand()) d--;
						if (d <= 0 && isSubLabel(f)) { regionEnd = j; break; }
					}
				}
				size_t endIdx = regionEnd; // end of the sub body (exclusive)
				size_t resume = regionEnd; // where the next sub starts
				{
					size_t k = regionEnd;
					while (k > i + 1 && (_commands[k - 1].isBlankLine || !_commands[k - 1].comment.empty())) --k;
					if (k > i + 1)
					{
						const FunctionData& last = _commands[k - 1];
						bool conditionalBody = false;   // "skip if .. / endsub": the endsub is the body of the condition before it
						if (k - 1 > i + 1)
						{
							const FunctionData& prev = _commands[k - 2];
							conditionalBody = !prev.isBlock && !prev.condition.empty();
						}
						if (last.data && last.data->name == L"endsub" && !conditionalBody)
							endIdx = k - 1;
						else if (regionEnd == _commands.size() && k - 1 > i + 1 && last.data && last.data->name == L"return" &&
							(last.arguments.empty() || (last.arguments.size() == 1 && last.arguments.front() == L"null")) &&
							_commands[k - 2].data && _commands[k - 2].data->name == L"endsub")
							endIdx = k - 2;   // the endsub and the "return null" the compiler adds at the end of a script
					}
				}

				out << std::endl;
				out << L"sub " << subName << L"()" << std::endl;
				out << L"{" << std::endl;

				// Write the sub body (between label and endsub, exclusive)
				writeCommands(i + 1, endIdx, 1);

				out << L"}" << std::endl;

				// Skip past the sub (and its closing endsub)
				i = resume;
			}
			else
			{
				// Anything else between subs — emit as plain code at indent 0
				// (shouldn't normally happen in well-formed scripts)
				i++;
			}
		}
	}

	return true;
}

void ScriptRead::_readSval(rapidxml::xml_node<wchar_t>* node, std::wstring& type, std::wstring& value)
{
	for (rapidxml::xml_attribute<wchar_t>* attr = node->first_attribute(); attr; attr = attr->next_attribute())
	{
		std::wstring name = attr->name();
		std::wstring val = attr->value();
		if (name == L"type")
			type = val;
		else if (name == L"size")
			value = val;
		else if (name == L"val")
			value = val;
	}
}

bool ScriptRead::_readName(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type != L"string")
		throw XScript::Exception("Invalid value type for script name");

	_name = value;
	return true;
}
bool ScriptRead::_readDesc(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type != L"string")
		throw XScript::Exception("Invalid value type for script description");

	_desc = value;
	return true;
}
bool ScriptRead::_readVersion(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type != L"int")
		throw XScript::Exception("Invalid value type for script version");

	_version = XScript::Utils::toInt(value);
	return true;
}
bool ScriptRead::_readEngine(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type != L"int")
		throw XScript::Exception("Invalid value type for script engine");

	_engine = XScript::Utils::toInt(value);
	return true;
}

bool ScriptRead::_readVariables(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type == L"array")
	{
		_variables.reserve(XScript::Utils::toInt(value));
		for (rapidxml::xml_node<wchar_t>* n = node->first_node(); n; n = n->next_sibling())
		{
			if (std::wstring(n->name()) == L"sval")
			{
				std::wstring type, value;
				_readSval(n, type, value);

				if (type == L"string")
					_variables.push_back(value);
			}
		}

		// a variable name of a game script can start with a digit ($1), XScript does not allow that: it gets a '_' in front
		std::set<std::wstring> used(_variables.begin(), _variables.end());
		for (std::wstring& v : _variables)
		{
			if (v.empty() || v[0] < L'0' || v[0] > L'9') continue;
			std::wstring nv = L"_" + v;
			while (used.count(nv)) nv = L"_" + nv;
			used.insert(nv);
			v = nv;
		}
	}

	return true;
}

bool ScriptRead::_readCode(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type == L"array")
	{
		(void)XScript::Utils::toInt(value); // validates the attribute
		for (rapidxml::xml_node<wchar_t>* n = node->first_node(); n; n = n->next_sibling())
		{
			if (std::wstring(n->name()) == L"sval")
			{
				if (!_readCommand(n))
					throw XScript::Exception("Unable to read command");
			}
		}
	}

	// find all label references
	for(unsigned int i = 0; i < _commands.size(); i++)
	{		
		if (_commands[i].data && _commands[i].data->id == _pData->defineLabelCommand())
			_labels[std::to_wstring(i)] = _commands[i].arguments.front();
	}

	return true;
}

std::wstring _convertOperator(Operators oper)
{
	switch (oper)
	{
	case Operators::Add:
		return L" + ";
	case Operators::OpenBracket:
		return L"(";
	case Operators::CloseBracket:
		return L")";
	case Operators::And:
		return L" & ";
	case Operators::BoolAnd:
		return L" && ";
	case Operators::BoolNot:
		return L"!";
	case Operators::BoolOr:
		return L" || ";
	case Operators::Divide:
		return L" / ";
	case Operators::Equals:
		return L" == ";
	case Operators::Greater:
		return L" > ";
	case Operators::GreaterEquals:
		return L" >= ";
	case Operators::Lesser:
		return L" < ";
	case Operators::LesserEquals:
		return L" <= ";
	case Operators::Modulus:
		return L" % ";
	case Operators::Multiple:
		return L" * ";
	case Operators::Negate:
		return L"-";
	case Operators::Not:
		return L"~";
	case Operators::NotEquals:
		return L" != ";
	case Operators::Or:
		return L" | ";
	case Operators::Subtract:
		return L" - ";
	case Operators::Xor:
		return L" ^ ";
	}

	throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Unknown operator value '", std::to_wstring(static_cast<int>(oper)), L"'")).c_str());
}

bool ScriptRead::_readCommand(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type == L"array")
	{
		unsigned int commandID = 0;
		FunctionData* currentFunction = NULL;
		unsigned int currentArg = 0;
		int argType = -1;
		unsigned int expressionSize = 0;
		bool readingInfixExpression = false;
		bool readingPosfixExpression = false;
		std::vector<std::wstring> infixExpression;
		int extraArgs = 0;

		(void)XScript::Utils::toInt(value); // validates the attribute
		for (rapidxml::xml_node<wchar_t>* n = node->first_node(); n; n = n->next_sibling())
		{
			std::wstring type, value;
			_readSval(n, type, value);

			if (!currentFunction)
			{
				if (type == L"int")
				{
					commandID = XScript::Utils::toInt(value);
					if (commandID == _pData->expressionCommand())
					{
						_commands.push_back({});
						currentFunction = &_commands.back();
						currentFunction->isBlock = false;
						currentFunction->isElseCondition = false;
						currentFunction->isExpression = true;
						currentFunction->isBlankLine = false;
						currentArg = 0;
						extraArgs = 0;
						argType = -1;
					}
					else
					{
						const Function* funcData = _pData->getFunction(commandID);
						if (!funcData || funcData->name.empty())
							throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Unable to find command '", value, L"'")).c_str());

						_commands.push_back({});
						currentFunction = &_commands.back();
						currentFunction->data = funcData;
						currentFunction->isBlock = false;
						currentFunction->isElseCondition = false;
						currentFunction->isExpression = false;
						currentFunction->isBlankLine = false;
						currentArg = 0;
						extraArgs = 0;
						argType = -1;
					}
				}
				else
					return false;
			}
			else if (commandID == _pData->expressionCommand())
			{
				if (readingInfixExpression && readingPosfixExpression)
				{
					expressionSize = XScript::Utils::toInt(value);
					readingInfixExpression = false;
				}
				else if (readingPosfixExpression)
				{
					expressionSize--;
					int oper = XScript::Utils::toInt(value);
					if (oper < 0)
					{
						unsigned int pos = static_cast<unsigned int>(-1 - oper);
						currentFunction->arguments.push_back(infixExpression[pos]);
					}
					else
						currentFunction->arguments.push_back(_convertOperator(static_cast<Operators>(oper)));
				}
				else if (readingInfixExpression)
				{
					if (argType < 0)
						argType = XScript::Utils::toInt(value);
					else
					{
						infixExpression.push_back(_parseArgument(static_cast<DataTypes>(argType), value));
						argType = -1;

						--expressionSize;
						if (expressionSize <= 0)
							readingPosfixExpression = true;
					}
				}
				else
				{
					// retvar
					if (!currentArg)
					{
						currentFunction->retvar = _parseReturnValue(value);
						currentFunction->condition = _parseCondition(value, currentFunction->isBlock, currentFunction->isElseCondition);
					}
					else if (currentArg == 1)
					{
						expressionSize = XScript::Utils::toInt(value);
						readingInfixExpression = true;
						currentArg = -1;
					}
				}
				++currentArg;
			}
			else if (argType < 0)
			{
				if (currentArg >= currentFunction->data->order.size())
				{
					if (currentFunction->data->undefinedCount)
					{
						if (type != L"int")
							throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Invalid sval '", type, L"' for command")).c_str());

						if (!extraArgs)
							extraArgs = XScript::Utils::toInt(value);
						else
							argType = XScript::Utils::toInt(value);
						continue;
					}
					throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Invalid argument entries for command '", currentFunction->data->name, L"'")).c_str());
				}

				std::wstring strArg = currentFunction->data->order[currentArg];


				// check pardef value
				if (strArg.substr(0, 3) == L"Arg")
				{
					unsigned int a = XScript::Utils::toInt(strArg.substr(3, strArg.length() - 3));
					ParDef pd = currentFunction->data->arguments[a].pardef;
					if (pd == ParDef::CallName)
					{
						if(type != L"string")
							throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Invalid sval '", type, L"' for callname pardef, Expected 'string'")).c_str());

						if (currentFunction->arguments.size() <= a)
							currentFunction->arguments.resize(a + 1);
						currentFunction->arguments[a] = Utils::CombineStrings(L"\"", value, L"\"");
						++currentArg;
						continue;
					}
					else if (pd == ParDef::LabelDef)
					{
						if (type != L"string")
							throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Invalid sval '", type, L"' for labeldef pardef, Expected 'string'")).c_str());

						if (currentFunction->arguments.size() <= a)
							currentFunction->arguments.resize(a + 1);
						currentFunction->arguments[a] = value;
						++currentArg;
						continue;
					}
					else if (pd == ParDef::Label)
					{
						if (type != L"int")
							throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Invalid sval '", type, L"' for label command")).c_str());

						if (currentFunction->arguments.size() <= a)
							currentFunction->arguments.resize(a + 1);
						currentFunction->arguments[a] = value;
						++currentArg;
						continue;
					}
				}

				if (type != L"int")
					throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Invalid sval '", type, L"' for command")).c_str());

				if (strArg.substr(0, 3) == L"Arg")
					argType = XScript::Utils::toInt(value);
				else if (strArg == L"RetVar")
				{
					currentFunction->retvar = _parseReturnValue(value);
					currentFunction->condition = _parseCondition(value, currentFunction->isBlock, currentFunction->isElseCondition);
					++currentArg;
				}
				else if(strArg == L"RefObj")
					argType = XScript::Utils::toInt(value);
			}
			else if (argType >= 0)
			{
				if (currentArg >= currentFunction->data->order.size())
				{
					if (currentFunction->data->undefinedCount)
					{
						currentFunction->arguments.push_back(_parseArgument(static_cast<DataTypes>(argType), value));
						argType = -1;
						++currentArg;
						continue;
					}
					throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Invalid argument entries for command '", currentFunction->data->name, L"'")).c_str());
				}

				std::wstring strArg = currentFunction->data->order[currentArg];
				if (strArg.substr(0, 3) == L"Arg")
				{
					unsigned int a = XScript::Utils::toInt(strArg.substr(3, strArg.length() - 3));
					if (currentFunction->arguments.size() <= a)
						currentFunction->arguments.resize(a + 1);

					// Boolean pardef: emit TRUE/FALSE instead of raw 0/1.
					// VARBOOLEAN = pardef id 63, BOOLEAN = pardef id 64 (from x3fl.xml)
					ParDef pd = currentFunction->data->arguments[a].pardef;
					bool isBoolParDef = (pd == ParDef::Boolean || pd == ParDef::VarBoolean
						|| static_cast<int>(pd) == 63 || static_cast<int>(pd) == 64);
					if (isBoolParDef)
					{
						// [TRUE] / [FALSE] are stored as constants (10 / 9), a plain number is 0 / non zero
						bool isConstant = static_cast<DataTypes>(argType) == DataTypes::Constant;
						const int bv = XScript::Utils::toInt(value);
						std::wstring code = isConstant ? _pData->getConstantCode(bv) : std::wstring();
						if (isConstant && code != L"TRUE" && code != L"FALSE")
							code = (bv == 10) ? L"TRUE" : (bv == 9 ? L"FALSE" : L"");
						if (code.empty())
							code = (bv != 0) ? L"TRUE" : L"FALSE";
						currentFunction->arguments[a] = code;
					}
					else
						currentFunction->arguments[a] = _parseArgument(static_cast<DataTypes>(argType), value);
				}
				else if (strArg == L"RefObj")
					currentFunction->refobj = _parseArgument(static_cast<DataTypes>(argType), value);
				argType = -1;
				++currentArg;
			}
		}
	}
	
	return true;
}

bool ScriptRead::_readArguments(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type == L"array")
	{
		(void)XScript::Utils::toInt(value); // validates the attribute
		for (rapidxml::xml_node<wchar_t>* n = node->first_node(); n; n = n->next_sibling())
		{
			if (!_readArgument(n))
				return false;
		}
	}
	
	return true;
}

bool ScriptRead::_readArgument(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type == L"array")
	{
		unsigned int items = XScript::Utils::toInt(value);
		if (items == 2)
		{
			_arguments.push_back({ ParDef::Unknown, L"" });

			unsigned int i = 0;
			for (rapidxml::xml_node<wchar_t>* n = node->first_node(); n; n = n->next_sibling(), i++)
			{
				std::wstring type, value;
				_readSval(n, type, value);

				if (i == 0)
				{
					if (type == L"int")
						_arguments.back().type = static_cast<ParDef>(XScript::Utils::toInt(value));
				}
				else if (i == 1)
				{
					if (type == L"string")
						_arguments.back().desc = value;
				}
			}
		}
		else
			throw XScript::Exception(Utils::ws2s(Utils::CombineStrings(L"Invalid sval argument array size '", value, L"'")).c_str());
	}
	return true;
}

bool ScriptRead::_readHiddenItems(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type == L"array")
	{
		for (rapidxml::xml_node<wchar_t>* n = node->first_node(); n; n = n->next_sibling())
		{
			if (!_readHiddenItem(n))
				return false;
		}
	}

	return true;
}

bool ScriptRead::_readHiddenItem(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type == L"array")
	{
		unsigned int items = XScript::Utils::toInt(value);
		if (items >= 2)
		{
			rapidxml::xml_node<wchar_t>* n1 = node->first_node();
			rapidxml::xml_node<wchar_t>* n2 = n1->next_sibling();

			if (n1 && n2)
			{
				std::wstring type, value;
				_readSval(n1, type, value);
				if (type == L"int")
				{
					unsigned int pos = XScript::Utils::toInt(value);
					_readSval(n2, type, value);
					if (type == L"int")
					{
						unsigned int cmd = XScript::Utils::toInt(value);
						if (cmd == 1)
						{
							if (items >= 3)
							{
								_readSval(n2->next_sibling(), type, value);
								if (type == L"string")
								{
									_commands.insert(_commands.begin() + pos + _inserted, { NULL, false, value });
									++_inserted;
								}
							}

						}
						else if (cmd == 2)
						{
							_commands.insert(_commands.begin() + pos + _inserted, { NULL, true });
							++_inserted;
						}
						else
						{
							auto data = _pData->getFunction(cmd);
							if (data && data->name.size())
							{
								_commands.insert(_commands.begin() + pos + _inserted, { data, false });
								++_inserted;
							}
						}
					}
				}
			}
		}
	}

	return true;
}


std::wstring ScriptRead::_parseArgument(DataTypes type, const std::wstring& value)
{
	std::wstringstream strm;

	switch (type)
	{
	case DataTypes::Variable:
		strm << "$" << _variables[XScript::Utils::toInt(value)];
		return strm.str();

	case DataTypes::String:
	{
		// a quote or a backslash inside the string has to be escaped
		strm << "\"";
		for (wchar_t ch : value)
		{
			if (ch == L'"' || ch == L'\\') strm << L'\\';
			strm << ch;
		}
		strm << "\"";
		return strm.str();
	}

	case DataTypes::DataType:
		return _pData->getDataTypeCode(static_cast<DataTypes>(XScript::Utils::toInt(value)));

	case DataTypes::Ware:
	{
		std::wstring wareCode = _pData->getWareTypeCode(XScript::Utils::toInt(value));
		if (wareCode.empty())
			return L"_WARE_" + value; // a ware the data file does not know: _WARE_<id>, the compiler uses the id (with a warning)
		return wareCode;
	}

	case DataTypes::Constant:
		return _pData->getConstantCode(XScript::Utils::toInt(value));

	case DataTypes::Race:
	{
		std::wstring raceCode = _pData->getRaceCode(XScript::Utils::toInt(value));
		if (raceCode.empty())
			return value; // unknown race id — keep the raw number rather than emit nothing
		return _useNamespace ? L"race::" + raceCode : raceCode;
	}
	case DataTypes::Null:
		return L"null";
	case DataTypes::ParDef:
	{
		const ParDefData* data = _pData->getParDefData(static_cast<ParDef>(XScript::Utils::toInt(value)));
		if (data)
			return data->code;
	}
	}

	auto commandList = _pData->findCommandsList(type);
	if (commandList)
	{
		auto findItr = commandList->data.find(XScript::Utils::toInt(value));
		if (findItr != commandList->data.end())
			return findItr->second.id;

		// Command not found in the known list — check if this DataType has a prefix.
		// If so, emit  PREFIX + id  so the script is valid for XScript even when the
		// command is from a third-party mod and not in our data file.
		const DataTypeData* dt = _pData->findDatatype(type);
		if (dt && !dt->prefix.empty())
		{
			std::wstringstream strm;
			strm << dt->prefix << value;
			return strm.str();
		}
	}

	auto customData = _pData->getCustomDatatype(type);
	if (customData)
	{
		// With --usenamespace, emit TC::Small / FlRet::FLRET_LANDED instead of the bare code.
		// Namespace/member come from the data file (namespace / namespaceAlias), else the code prefix, else the group name.
		// Only used when the namespaced form resolves back to the very same entry.
		auto qualify = [&](const std::wstring& code) -> std::wstring
		{
			if (!_useNamespace)
				return code;

			auto entryItr = customData->entries.find(code);
			if (entryItr == customData->entries.end())
				return code;

			std::wstring nsName, member;
			CScriptData::resolveCustomNamespace(*customData, entryItr->second, nsName, member);
			if (nsName.empty() || member.empty())
				return code;

			const ConstantData* viaNs = _pData->findConstant(nsName, member);
			const ConstantData* direct = _pData->findConstant(code);
			if (!viaNs || !direct || viaNs->type() != direct->type() ||
				viaNs->id() != direct->id() || viaNs->subtype() != direct->subtype())
				return code;

			return nsName + L"::" + member;
		};

		if (customData->isStringData)
		{
			auto findItr = customData->strLookup.find(value);
			if (findItr != customData->strLookup.end())
				return qualify(findItr->second);
		}
		else
		{
			auto findItr = customData->intLookup.find(XScript::Utils::toInt(value));
			if (findItr != customData->intLookup.end())
				return qualify(findItr->second);
		}
	}

	return value;
}

std::wstring ScriptRead::_parseReturnValue(const std::wstring& value)
{
	int pos = XScript::Utils::toInt(value);
	if (pos >= 0)
	{
		std::wstringstream strm;
		strm << "$" << _variables[pos] << " = ";

		return strm.str();
	}
	else
	{
		if ((pos & _SCRIPT_VARIDX_MASK_OP) == 2)
			return L"START ";
	}

	return L"";
}
std::wstring ScriptRead::_parseCondition(const std::wstring& value, bool& isBlock, bool& isElse)
{
	isBlock = false;
	isElse = false;

	int pos = XScript::Utils::toInt(value);
	if (pos < 0)
	{
		switch (pos & _SCRIPT_VARIDX_MASK_OP)
		{
		case 1:	// no retvar
			return L"";
		case 2:	// START
			return L""; // ignore it
		case 3: // if
			isBlock = true;
			return L"if ";
		case 4: // if not
			isBlock = true;
			return L"if not ";
		case 5: // else if
			isBlock = true;
			isElse = true;
			return L"else if ";
		case 6: // else if not
			isBlock = true;
			isElse = true;
			return L"else if not ";
		case 7: // skip if
			return L"if not ";
		case 8: // do if
			return L"if ";
		case 9: // while
			isBlock = true;
			return L"while ";
		case 10: // while not
			isBlock = true;
			return L"while not ";
		}
	}

	return L"";
}

bool ScriptRead::_readCommandType(rapidxml::xml_node<wchar_t>* node)
{
	std::wstring type, value;
	_readSval(node, type, value);

	if (type != L"int")
		return false;

	_command = XScript::Utils::toInt(value);
	return true;
}

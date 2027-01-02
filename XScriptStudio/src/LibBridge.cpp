#include "LibBridge.h"
#include "XScriptLib.h"
#include "CScriptData.h"
#include "VFSHelper.h"
#include "Messages.h"
#include <algorithm>
#include <set>

#include <iostream>
#include <mutex>
#include <cstring>
#include <sstream>

namespace bridge
{
namespace
{
	std::mutex g_runMutex;   // the library has global state: one operation at a time
	std::wstring g_loadedGameDir, g_loadedGameMod;   // game filesystem already loaded into the library (it cannot be unloaded)

	// splits what is written to a stream into lines and hands them to the sink
	template <class CharT>
	class LineBuf : public std::basic_streambuf<CharT>
	{
	public:
		typedef typename std::basic_streambuf<CharT>::int_type int_type;
		explicit LineBuf(std::function<void(const std::basic_string<CharT>&)> out) : _out(out) {}
		~LineBuf() { flushLine(); }
		void flushLine()
		{
			if (!_line.empty()) { _out(_line); _line.clear(); }
		}
	protected:
		int_type overflow(int_type c) override
		{
			if (c == std::char_traits<CharT>::eof()) return std::char_traits<CharT>::not_eof(c);
			CharT ch = std::char_traits<CharT>::to_char_type(c);
			if (ch == CharT('\n')) { _out(_line); _line.clear(); }
			else if (ch != CharT('\r')) _line.push_back(ch);
			return c;
		}
		std::streamsize xsputn(const CharT* s, std::streamsize n) override
		{
			for (std::streamsize i = 0; i < n; i++) overflow(std::char_traits<CharT>::to_int_type(s[i]));
			return n;
		}
	private:
		std::function<void(const std::basic_string<CharT>&)> _out;
		std::basic_string<CharT> _line;
	};

	std::wstring widen(const std::string& s)
	{
		// the library writes narrow text as UTF-8 / ASCII
		std::wstring w;
		w.reserve(s.size());
		for (size_t i = 0; i < s.size(); )
		{
			unsigned char c = static_cast<unsigned char>(s[i]);
			unsigned int cp = c;
			int extra = 0;
			if (c >= 0xF0) { cp = c & 0x07; extra = 3; }
			else if (c >= 0xE0) { cp = c & 0x0F; extra = 2; }
			else if (c >= 0xC0) { cp = c & 0x1F; extra = 1; }
			if (extra && i + extra >= s.size()) { w.push_back(L'?'); break; }   // truncated sequence
			for (int k = 1; k <= extra; k++) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
			i += 1 + extra;
			if (sizeof(wchar_t) == 2 && cp > 0xFFFF)
			{
				cp -= 0x10000;
				w.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
				w.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
			}
			else w.push_back(static_cast<wchar_t>(cp));
		}
		return w;
	}

	// While alive, everything written to std::cout / std::wcout goes to the sink
	class Capture
	{
	public:
		explicit Capture(const LineSink& sink)
			: _narrow([sink](const std::string& l) { sink(widen(l)); })
			, _wide([sink](const std::wstring& l) { sink(l); })
		{
			_oldOut = std::cout.rdbuf(&_narrow);
			_oldWOut = std::wcout.rdbuf(&_wide);
			_oldErr = std::cerr.rdbuf(&_narrow);
		}
		~Capture()
		{
			_narrow.flushLine();
			_wide.flushLine();
			std::cout.rdbuf(_oldOut);
			std::wcout.rdbuf(_oldWOut);
			std::cerr.rdbuf(_oldErr);
		}
	private:
		LineBuf<char> _narrow;
		LineBuf<wchar_t> _wide;
		std::streambuf* _oldOut;
		std::wstreambuf* _oldWOut;
		std::streambuf* _oldErr;
	};
}

bool hasGameArchiveSupport() { return XSCRIPT_HAS_VFS != 0; }
std::string libraryVersion() { return XSCRIPT_VERSION; }

bool runBuild(const BuildRequest& req, const LineSink& sink, const BuildProgressFn& progress)
{
	std::lock_guard<std::mutex> lock(g_runMutex);
	Capture capture(sink);
	bool ok = false;

	// the steps of this build, in order, and the one that is running
	struct Step { std::wstring id, title; };
	std::vector<Step> steps;
	if (!req.gameDir.empty()) steps.push_back({ L"game", L"Loading the game directory" });
	steps.push_back({ L"read", L"Reading the game XML" });
	steps.push_back({ L"write", L"Writing the data file" });
	if (req.scanScripts) { steps.push_back({ L"scan", L"Scanning script files" }); steps.push_back({ L"rewrite", L"Saving the script definitions" }); }
	std::wstring running, runningSub;
	std::set<std::wstring> completed;
	const std::vector<std::wstring> readParts = readXmlPhases();
	auto titleOf = [&](const std::wstring& id) { for (const Step& s : steps) if (s.id == id) return s.title; return std::wstring(); };
	auto report = [&](const std::wstring& id, BuildProgress::State st, const std::wstring& detail, double fraction) {
		if (!progress || id.empty()) return;
		BuildProgress p; p.id = id; p.title = titleOf(id); p.state = st; p.detail = detail; p.fraction = fraction;
		if (st == BuildProgress::Done) completed.insert(id);
		progress(p);
	};
	auto begin = [&](const std::wstring& id) {      // starts a step; the one running before it is complete
		if (running == id) return;
		if (!running.empty()) report(running, BuildProgress::Done, L"", 1.0);
		running = id;
		report(id, BuildProgress::Running, L"", 0.0);
	};
	long lastSub = -1;
	std::function<void(bool)> endSub;   // closes the part of the read that is open
	auto finishRunning = [&](bool good) {
		std::wstring id = running;
		if (id.empty() && !good)   // failed before the step reported anything (e.g. the XML cannot be opened): the first step not done
			for (const Step& s : steps) if (!completed.count(s.id)) { id = s.id; break; }
		if (!id.empty()) report(id, good ? BuildProgress::Done : BuildProgress::Failed, L"", good ? 1.0 : 0.0);
		if (id == L"read") endSub(good);
		running.clear();
	};
	auto reportSub = [&](size_t i, BuildProgress::State st, const std::wstring& detail, double fraction) {
		if (!progress || i >= readParts.size()) return;
		BuildProgress p; p.id = L"read." + std::to_wstring(i); p.parent = L"read"; p.title = readParts[i]; p.state = st; p.detail = detail; p.fraction = fraction;
		progress(p);
	};
	for (const Step& s : steps)
	{
		report(s.id, BuildProgress::Waiting, L"", 0.0);
		if (s.id == L"read") for (size_t i = 0; i < readParts.size(); ++i) reportSub(i, BuildProgress::Waiting, L"", 0.0);
	}
	endSub = [&](bool good) { if (lastSub >= 0) reportSub((size_t)lastSub, good ? BuildProgress::Done : BuildProgress::Failed, L"", good ? 1.0 : 0.0); lastSub = -1; };
	bool scanFinished = false;
	setProgressCallback([&](const ProgressInfo& p) {
		const double within = p.total ? (double)(p.current < p.total ? p.current : p.total) / (double)p.total : 0.0;
		const double frac = p.stepCount ? (((double)p.stepIndex + within) / (double)p.stepCount) : within;
		const double f = frac < 0 ? 0 : frac > 1 ? 1 : frac;
		std::wstring id;
		if (p.task == L"read-xml") id = L"read";
		else if (p.task == L"write-data") id = scanFinished ? L"rewrite" : L"write";
		else if (p.task == L"scan-scripts") id = L"scan";
		if (id.empty()) return;
		begin(id);
		if (p.task == L"read-xml")   // the parts of the read: the one before this is complete
		{
			if (p.finished) endSub(true);
			else
			{
				if (lastSub != (long)p.stepIndex) { endSub(true); lastSub = (long)p.stepIndex; }
				reportSub(p.stepIndex, BuildProgress::Running, p.total ? std::to_wstring(p.current) + L" / " + std::to_wstring(p.total) : std::wstring(), p.total ? within : 0.0);
			}
		}
		if (p.finished) { report(id, BuildProgress::Done, L"", 1.0); running.clear(); if (p.task == L"scan-scripts") scanFinished = true; }
		else report(id, BuildProgress::Running, p.detail, f);
	});
	try
	{
		if (req.verbose)
			setLogCallback([sink](const std::wstring& msg) { sink(L"\t" + msg); });
		else
			setLogCallback(nullptr);

		if (!req.gameDir.empty())
		{
#if XSCRIPT_HAS_VFS
			if (g_loadedGameDir == req.gameDir && g_loadedGameMod == req.gameMod)
			{
				sink(L"Game directory: " + req.gameDir + L" (already loaded)");
				begin(L"game"); finishRunning(true);
			}
			else
			{
				if (!g_loadedGameDir.empty())
					sink(L"Warning: another game directory was already loaded in this session; "
					     L"restart XScript Studio if the data is not what you expect.");
				begin(L"game");
				report(L"game", BuildProgress::Running, req.gameDir, -1.0);
				setGameDir(req.gameDir, req.gameMod);
				finishRunning(true);
				g_loadedGameDir = req.gameDir;
				g_loadedGameMod = req.gameMod;
				sink(L"Game directory: " + req.gameDir);
				if (!req.gameMod.empty()) sink(L"Game mod: " + req.gameMod);
			}
#else
			sink(L"Warning: --gamedir/--gamemod are not supported in this build (no game archive reader). "
			     L"Game data is read from a Data folder next to the data XML instead.");
#endif
		}
		else if (!g_loadedGameDir.empty())
		{
			// the library cannot unload a game filesystem once it was loaded
			sink(L"Warning: the game directory loaded earlier in this session is still in use "
			     L"(" + g_loadedGameDir + L"). Restart XScript Studio to build without it.");
		}

		struct TextsGuard { ~TextsGuard() { XScript::messages::setBuildTexts({}); } } textsGuard;
		if (!req.languageFile.empty())
		{
			const std::string prev = XScript::messages::languageFilePath();
			std::string lerr;
			const std::string lf = XScript::messages::wideToUtf8(req.languageFile);
			if (XScript::messages::loadLanguageFile(lf, &lerr))
			{
				XScript::messages::setBuildTexts(XScript::messages::languageTexts());
				sink(L"Language file: " + req.languageFile);
			}
			else
				sink(L"Warning: language file not used: " + std::wstring(lerr.begin(), lerr.end()));
			if (prev.empty()) XScript::messages::clearLanguageFile(); else XScript::messages::loadLanguageFile(prev, nullptr);
		}
		sink(L"Building new data file: " + req.output + L" ...");
		if (!loadXmlData(req.gameXml, req.output))
		{
			sink(L"FAILED");
			finishRunning(false);
			setLogCallback(nullptr);
			setProgressCallback(nullptr);
			return false;
		}
		finishRunning(true);
		sink(L"OK");
		sink(L"Data file: " + req.output + L" has been written");

		ok = true;
		if (req.scanScripts)
		{
			std::vector<std::wstring> dirs = req.scanDirs;
			if (!req.gameDir.empty())
			{
				std::wstring gs = req.gameDir;
				if (gs.back() != L'/' && gs.back() != L'\\') gs += L'/';
				dirs.push_back(gs + L"scripts");   // same as the command line: <gamedir>/scripts is scanned too
			}
			setScanExcludes(req.excludes);
			if (!req.excludes.empty()) sink(L"Skipping " + std::to_wstring(req.excludes.size()) + L" library file(s)");
			sink(L"Scanning script files...");
			for (const auto& d : dirs) sink(L"\t" + d);
			bool scanned = scanScriptFiles(dirs, req.output);
			setScanExcludes(std::vector<std::wstring>());
			if (!scanned)
			{
				finishRunning(false);
				sink(L"Warning: script scan failed or no scripts found.");
			}
			else
				sink(L"Script definitions written to: " + req.output);
		}
	}
	catch (const std::exception& e)
	{
		sink(std::wstring(L"Error: ") + widen(e.what()));
		ok = false;
		finishRunning(false);
	}
	catch (...)
	{
		sink(L"Error: unexpected failure while building the data file");
		ok = false;
		finishRunning(false);
	}
	finishRunning(true);
	setProgressCallback(nullptr);
	setLogCallback(nullptr);
	return ok;
}

bool viewData(const std::wstring& datFile, const LineSink& sink)
{
	std::lock_guard<std::mutex> lock(g_runMutex);
	Capture capture(sink);
	try { return ::viewData(datFile, std::vector<std::wstring>(), false); }
	catch (...) { return false; }
}
namespace
{
	std::string utf8(const std::wstring& w)
	{
		std::string o;
		o.reserve(w.size());
		for (size_t i = 0; i < w.size(); i++)
		{
			unsigned long cp = static_cast<unsigned long>(w[i]);
			if (sizeof(wchar_t) == 2 && cp >= 0xD800 && cp < 0xDC00 && i + 1 < w.size())
				cp = 0x10000 + ((cp - 0xD800) << 10) + (static_cast<unsigned long>(w[++i]) - 0xDC00);
			if (cp < 0x80) o += static_cast<char>(cp);
			else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
			else if (cp < 0x10000) { o += static_cast<char>(0xE0 | (cp >> 12)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
			else { o += static_cast<char>(0xF0 | (cp >> 18)); o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
		}
		return o;
	}

	// "Ship type to query" -> shipTypeToQuery (same rule as the web reference)
	std::string paramName(const std::string& text)
	{
		std::vector<std::string> words;
		std::string cur;
		for (unsigned char ch : text)
		{
			if (std::isalnum(ch)) cur += static_cast<char>(ch);
			else if (!cur.empty()) { words.push_back(cur); cur.clear(); }
		}
		if (!cur.empty()) words.push_back(cur);
		std::string out;
		for (size_t i = 0; i < words.size() && i < 3; i++)
		{
			std::string w = words[i];
			for (auto& ch : w) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
			if (i > 0) w[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(w[0])));
			out += w;
		}
		return out.empty() ? "arg" : out;
	}
}

bool loadGameTexts(const GameTextsRequest& req, std::vector<GameText>& out, std::string& error, const LineSink& sink)
{
	std::lock_guard<std::mutex> lock(g_runMutex);
	Capture capture(sink);
	out.clear();
	if (!hasGameFileReader()) { error = "This build of XScript Studio cannot read the game's archive files (it was built without libspk)."; return false; }
	try
	{
		setLogCallback([sink](const std::wstring& msg) { sink(L"\t" + msg); });
		std::vector<GameTextInfo> all;
		const bool ok = ::loadGameTexts(req.gameDir, req.addon, req.language, all);
		setLogCallback(nullptr);
		if (!ok)
		{
			error = "No texts were found. Check the game directory (it needs the .cat/.dat files or an extracted t folder), the addon folder and the language.";
			return false;
		}
		out.reserve(all.size());
		for (const GameTextInfo& g : all)
		{
			GameText t;
			t.lang = g.lang; t.page = g.page; t.id = g.id;
			t.text = utf8(g.text);
			t.comment = utf8(g.comment);
			out.push_back(std::move(t));
		}
		return true;
	}
	catch (const std::exception& e) { setLogCallback(nullptr); error = e.what(); return false; }
	catch (...) { setLogCallback(nullptr); error = "Unknown error while reading the game texts."; return false; }
}

bool loadSnapshot(const std::wstring& datFile, DataSnapshot& out, std::string& error, const LineSink& sink)
{
	std::lock_guard<std::mutex> lock(g_runMutex);
	Capture capture(sink);
	out = DataSnapshot();
	try
	{
		XScript::CScriptData d;
		if (!d.loadData(datFile)) { error = "The file could not be read as an XScript data file."; return false; }
		using namespace XScript;

		const auto& gd = d.gameData();
		out.gameId = utf8(gd.id); out.gameName = utf8(gd.name); out.gameDir = utf8(gd.dir);

		auto dtName = [&](DataTypes t) { return utf8(d.getDataTypeName(t)); };
		auto joinTypes = [&](const std::unordered_set<DataTypes>& s)
		{
			std::vector<std::string> names;
			for (auto t : s) names.push_back(dtName(t));
			std::sort(names.begin(), names.end());
			std::string r;
			for (auto& n : names) r += (r.empty() ? "" : " | ") + n;
			return r;
		};

		// aliases and namespaces per function id
		std::map<unsigned, std::vector<std::string>> aliases;
		for (const auto& a : d.functionAliases()) for (unsigned id : a.second) aliases[id].push_back(utf8(a.first));
		std::map<unsigned, std::pair<std::string, std::string>> nsOf;
		for (const auto& ns : d.namespaceFunctions()) for (const auto& m : ns.second) nsOf[m.second] = { utf8(ns.first), utf8(m.first) };

		// which function ids are object commands (the data file keeps them in separate tables)
		std::set<unsigned> objectIds;
		for (const auto& kv : d.objectFunctions()) objectIds.insert(kv.second);
		for (const auto& t : d.objectTypeFunctions()) for (const auto& kv : t.second) objectIds.insert(kv.second);

		// commands
		const auto& fns = d.functionData();
		for (size_t i = 0; i < fns.size(); i++)
		{
			const Function& f = fns[i];
			if (f.name.empty()) continue;
			CommandInfo c;
			c.id = f.id;
			c.name = utf8(f.name);
			c.kind = objectIds.count(f.id) ? "object" : "global";
			c.refTypes = joinTypes(f.refObjType);
			auto ns = nsOf.find(f.id);
			size_t refCount = f.refObjType.size();
			std::string firstRef = c.refTypes.substr(0, c.refTypes.find(" | "));
			c.group = c.kind == "object" ? (c.refTypes.empty() ? "Object" : firstRef + (refCount > 1 ? " +" + std::to_string(refCount - 1) : "")) : (ns != nsOf.end() ? ns->second.first : "Global");
			c.description = utf8(f.description); c.example = utf8(f.example); c.commandText = utf8(f.commandText);
			c.returns = joinTypes(f.returnValue);
			switch (f.returnValueType)
			{
			case RetVarType::Return: c.returnStyle = "Returns a value"; break;
			case RetVarType::NoIf: c.returnStyle = "Returns a value (not usable as an if condition)"; break;
			case RetVarType::If: c.returnStyle = "Usable as an if condition"; break;
			case RetVarType::NoIfStart: c.returnStyle = "Can be started asynchronously (START)"; break;
			default: c.returnStyle = "No return value"; break;
			}
			std::vector<std::string> params;
			for (const auto& a : f.arguments)
			{
				ArgInfo ai;
				if (const ParDefData* pd = d.getParDefData(a.pardef)) { ai.pardef = utf8(pd->code); ai.pardefName = utf8(pd->name); }
				ai.description = utf8(a.description);
				if (a.constGroup) ai.constGroup = utf8(a.constGroup->name);
				ai.scriptCheck = a.scriptCheck;
				params.push_back(paramName(ai.description.empty() ? ai.pardefName : ai.description));
				c.args.push_back(ai);
			}
			auto al = aliases.find(f.id);
			if (al != aliases.end()) c.aliases = al->second;
			c.categories = f.categories;
			std::string call = ns != nsOf.end() ? ns->second.first + "::" + ns->second.second : c.name;
			std::string prefix = c.kind == "object" ? "$" + (c.refTypes.empty() ? std::string("object") : c.refTypes.substr(0, c.refTypes.find(' '))) + "->" : "";
			for (auto& ch : prefix) if (ch != '$' && ch != '-' && ch != '>') ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
			std::string plist;
			for (size_t k = 0; k < params.size(); k++) plist += (k ? ", " : "") + params[k];
			bool hasResult = !c.returns.empty() || f.returnValueType == RetVarType::Return || f.returnValueType == RetVarType::NoIf;
			c.signature = (hasResult ? "$result = " : "") + prefix + call + "(" + plist + ")";
			out.commands.push_back(std::move(c));
		}

		// categories with direct / total counts
		std::map<unsigned, int> direct;
		for (const auto& c : out.commands) for (unsigned id : c.categories) direct[id]++;
		for (const auto& cd : d.categories())
		{
			CategoryInfo ci; ci.id = cd.id; ci.parent = cd.parent; ci.name = utf8(cd.name); ci.count = direct[cd.id];
			out.categories.push_back(ci);
		}
		for (auto& ci : out.categories)
		{
			ci.total = ci.count;
			for (const auto& other : out.categories)
			{
				unsigned p = other.parent; int guard = 0;
				while (p && guard++ < 32) { if (p == ci.id && other.id != ci.id) { ci.total += other.count; break; } const CategoryData* pc = d.findCategory(p); p = pc ? pc->parent : 0; }
			}
		}

		// constants
		auto addConst = [&](const std::string& name, const ConstantData& cd, const std::string& source)
		{
			ConstantInfo ci; ci.name = name; ci.source = source;
			if (cd.group()) { ci.group = utf8(cd.group()->name); ci.groupDesc = utf8(cd.group()->desc); }
			ci.value = std::to_string(cd.id());
			ci.type = dtName(cd.subtype());
			out.constants.push_back(ci);
		};
		for (const auto& ns : d.constantNamespaces())
			for (const auto& m : ns.second) addConst(utf8(ns.first) + "::" + utf8(m.first), m.second, "namespace");
		for (const auto& c : d.constantData())
			if (c.second.type() == DataTypes::Constant) addConst(utf8(c.first), c.second, "global");
		for (const auto& r : d.raceData())
		{
			ConstantInfo ci; ci.name = utf8(r.second.code); ci.group = "Races"; ci.value = std::to_string(r.second.id); ci.type = "Race";
			ci.description = utf8(r.second.name.empty() ? r.second.desc : r.second.name); ci.source = "race";
			out.constants.push_back(ci);
		}
		for (const auto& cg : d.customData())
			for (const auto& e : cg.second.entries)
			{
				ConstantInfo ci;
				std::wstring ns, member;
				CScriptData::resolveCustomNamespace(cg.second, e.second, ns, member);
				ci.name = ns.empty() ? utf8(e.second.code) : utf8(ns) + "::" + utf8(member);
				ci.group = utf8(cg.second.name); ci.groupDesc = utf8(cg.second.desc);
				ci.value = cg.second.isStringData ? utf8(e.second.strID) : std::to_string(e.second.intID);
				ci.type = utf8(cg.second.name); ci.description = utf8(e.second.desc); ci.source = "custom";
				out.constants.push_back(ci);
			}

		// properties
		for (const auto& p : d.objectProperties())
		{
			PropertyInfo pi; pi.name = utf8(p.first); pi.description = utf8(p.second.description()); pi.getterId = p.second.getter(); pi.setterId = p.second.setter();
			if (const Function* g = d.getFunction(p.second.getter())) { pi.getter = utf8(g->name); pi.type = joinTypes(g->returnValue); }
			if (p.second.setter()) if (const Function* s = d.getFunction(p.second.setter())) pi.setter = utf8(s->name);
			out.properties.push_back(pi);
		}

		// scripts (the .dat's script registry); "!" scripts first, then alphabetical (case-insensitive)
		for (const auto& kv : d.scripts())
		{
			const auto& s = kv.second;
			ScriptInfo si; si.name = utf8(s.name); si.description = utf8(s.description); si.fromXs = s.fromXs; si.returns = joinTypes(s.returnTypes);
			for (const auto& a : s.args)
			{
				ScriptArgInfo ai; ai.name = utf8(a.name); ai.description = utf8(a.desc);
				if (const ParDefData* pd = d.getParDefData(a.pardef)) ai.type = utf8(pd->name);
				for (auto alt : a.altPardefs) if (const ParDefData* pd = d.getParDefData(alt)) ai.type += " | " + utf8(pd->name);
				si.args.push_back(ai);
			}
			out.scripts.push_back(si);
		}
		auto lower = [](std::string s) { for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch))); return s; };
		std::sort(out.scripts.begin(), out.scripts.end(), [&](const ScriptInfo& a, const ScriptInfo& b)
		{
			bool ai = !a.name.empty() && a.name[0] == '!', bi = !b.name.empty() && b.name[0] == '!';
			if (ai != bi) return ai;
			return lower(a.name) < lower(b.name);
		});

		// data types, wares, parameter types, macros
		for (const auto& kv : d.dataTypesData())
		{
			DataTypeInfo di; di.code = utf8(kv.second.code); di.name = utf8(kv.second.name); di.description = utf8(kv.second.desc); di.prefix = utf8(kv.second.prefix); di.isObject = kv.second.isObject;
			out.dataTypes.push_back(di);
		}
		for (const auto& kv : d.wareTypesData())
			out.wares.push_back({ utf8(kv.second.id), utf8(kv.second.name), utf8(kv.second.description) });
		for (const auto& p : d.parDefData())
		{
			if (p.code.empty() && p.name.empty()) continue;   // the table is indexed by id, so unused ids are empty slots
			ParDefInfo pi; pi.code = utf8(p.code); pi.name = utf8(p.name); pi.description = utf8(p.desc);
			auto has = [&](ParDefFlags f) { return (static_cast<int>(p.flags) & static_cast<int>(f)) != 0; };
			if (has(ParDefFlags::Constant)) pi.accepts += "Constant, ";
			if (has(ParDefFlags::Variable)) pi.accepts += "Variable, ";
			if (has(ParDefFlags::String)) pi.accepts += "String, ";
			if (has(ParDefFlags::Integer)) pi.accepts += "Integer, ";
			if (has(ParDefFlags::Object)) pi.accepts += "Object, ";
			if (pi.accepts.size() > 2) pi.accepts.resize(pi.accepts.size() - 2);
			out.parDefs.push_back(pi);
		}
		for (const auto& m : d.macros())
		{
			MacroInfo mi; mi.name = utf8(m.second.name); mi.hasBlock = m.second.hasBlock;
			for (size_t k = 0; k < m.second.argNames.size(); k++) mi.args += (k ? ", " : "") + utf8(m.second.argNames[k]);
			out.macros.push_back(mi);
		}
		return true;
	}
	catch (const std::exception& e) { error = e.what(); return false; }
	catch (...) { error = "Unexpected error while reading the data file."; return false; }
}

}

namespace bridge
{
// splits "[file:line:col] - message" / "[file:line] message" into its parts
static int _wtoi_compat(const wchar_t* s) { int v = 0; while (*s >= L'0' && *s <= L'9') v = v * 10 + (*s++ - L'0'); return v; }

static void splitLocation(const std::wstring& text, CompileMessage& m)
{
	m.message = text;
	if (text.empty() || text[0] != L'[') return;
	size_t close = text.find(L"] - ");
	size_t skip = 4;
	if (close == std::wstring::npos) { close = text.find(L"] "); skip = 2; }
	if (close == std::wstring::npos) return;
	std::wstring loc = text.substr(1, close - 1);
	auto number = [](const std::wstring& s, int& out) {
		if (s.empty()) return false;
		for (wchar_t ch : s) if (ch < L'0' || ch > L'9') return false;
		out = std::stoi(s);
		return true;
	};
	int a = 0, b = 0;
	size_t p2 = loc.rfind(L':');
	if (p2 == std::wstring::npos) return;
	if (!number(loc.substr(p2 + 1), b)) return;
	std::wstring file = loc.substr(0, p2);
	size_t p1 = file.rfind(L':');
	if (p1 != std::wstring::npos && number(file.substr(p1 + 1), a)) { m.line = a; m.column = b; file = file.substr(0, p1); }
	else m.line = b;
	m.file = file;
	m.message = text.substr(close + skip);
}

int runCompile(const CompileRequest& req, const LineSink& sinkOut, const CompileProgress& progress)
{
	std::lock_guard<std::mutex> lock(g_runMutex);
	std::vector<std::wstring> cur;      // library output of the file being compiled
	bool collecting = false;
	const LineSink sink = [&](const std::wstring& l) { if (collecting) cur.push_back(l); sinkOut(l); };
	Capture capture(sink);
	int failed = 0;
	try
	{
		setLogCallback(nullptr);
		sink(L"Loading data file: " + req.dataFile + L" ...");
		if (!loadData(req.dataFile))
		{
			sink(L"FAILED - the data file could not be loaded. If it was built with an older XScript Compiler, rebuild it.");
			return -1;
		}
		sink(L"OK");
		setScanExcludes(req.excludes);
		if (!req.scanDirs.empty())
		{
			sink(L"Scanning script files...");
			scanScriptFiles(req.scanDirs, L"");   // empty output = memory only
		}
		setScanExcludes(std::vector<std::wstring>());

		// --include files; the library keeps the list globally, so start from an empty one every time
		clearGlobalIncludes();
		for (const std::wstring& inc : req.includes)
		{
			addGlobalInclude(inc);
			sink(L"Global include: " + inc);
		}

		clearIncludeDirs();
		for (const std::wstring& d : req.includeDirs)
		{
			addIncludeDir(d);
			sink(L"Include folder: " + d);
		}

		clearWarningsAsErrors();
		for (const std::wstring& w : req.errorWarnings)
			if (!setWarningAsError(w)) sink(L"Warning: --error:" + w + L" is not a known warning");
		clearIgnoredWarnings();
		for (const std::wstring& w : req.ignoreWarnings)
			if (!addIgnoredWarning(w)) sink(L"Warning: --ignoreWarning:" + w + L" is not a known warning");

		clearCompiledTexts();
		clearExtraTexts();
		for (const CompileText& t : req.extraTexts) addExtraText(t.page, t.id, t.text);
		setTextExportFile(req.textFile);   // the library keeps it globally: always set (an empty name turns it off)
		if (!req.textFile.empty()) sink(L"Text file: " + req.textFile);

		std::wstring outDir = req.outDir;
		if (!outDir.empty() && outDir.back() != L'/' && outDir.back() != L'\\') outDir += L'/';
		const int total = (int)req.files.size();
		for (int i = 0; i < total; ++i)
		{
			const std::wstring& in = req.files[i];
			size_t slash = in.find_last_of(L"/\\");
			std::wstring name = slash == std::wstring::npos ? in : in.substr(slash + 1);
			size_t dot = name.find_last_of(L'.');
			if (dot != std::wstring::npos && dot > 0) name = name.substr(0, dot);
			const auto ex = req.outExt.find(in);
			const std::wstring out = outDir + name + L"." + (ex != req.outExt.end() && ex->second == L"pck" ? L"pck" : L"xml");
			if (req.cancel && req.cancel->load()) { sink(L"Cancelled - " + std::to_wstring(total - i) + L" script(s) were not compiled."); break; }
			progress(i, total, in, false, CompileFileResult());
			sink(L"Compiling script: " + in + L" ...");
			bool ok = false;
			cur.clear();
			const size_t textsBefore = compiledTexts().size();
			collecting = true;
			try { ok = compileScriptFile(in, out, req.defines); }
			catch (const std::exception& e) { const char* w = e.what(); sink(L"Error: " + std::wstring(w, w + strlen(w))); }
			collecting = false;
			if (ok) sink(L"\tOK -> " + out); else { sink(L"\tFAILED"); ++failed; }

			// sort the library's output into errors and warnings; the lines after a message (source line, caret) belong to it
			CompileFileResult res;
			res.ok = ok;
			for (const std::wstring& l : cur)
			{
				const bool isErr = l.compare(0, 13, L"Compile Error") == 0 || l.compare(0, 6, L"Error:") == 0;
				const bool isWarn = l.compare(0, 15, L"Compile Warning") == 0 || l.compare(0, 8, L"Warning:") == 0;
				if (isErr || isWarn)
				{
					std::wstring text = l;
					size_t p = text.find(L"]: ");
					if (text.compare(0, 7, L"Compile") == 0 && p != std::wstring::npos) text = text.substr(p + 3);
					else if (text.compare(0, 6, L"Error:") == 0) text = text.substr(6);
					else if (text.compare(0, 8, L"Warning:") == 0) text = text.substr(8);
					while (!text.empty() && text[0] == L' ') text.erase(0, 1);
					CompileMessage m; m.error = isErr; m.text = text;
					const size_t hash = l.find(L"[#");
					if (hash != std::wstring::npos && l.compare(0, 7, L"Compile") == 0) m.code = _wtoi_compat(l.c_str() + hash + 2);
					splitLocation(text, m);
					res.messages.push_back(m);
					(isErr ? res.errors : res.warnings)++;
				}
				else if (!res.messages.empty() && !l.empty())
				{
					size_t s0 = l.find_first_not_of(L"\t");
					res.messages.back().text += L"\n" + (s0 == std::wstring::npos ? std::wstring() : l.substr(s0));
				}
			}
			if (compiledTexts().size() > textsBefore)
				for (size_t k = textsBefore; k < compiledTexts().size(); ++k)
				{
					const TextEntryInfo& t = compiledTexts()[k];
					CompileText ct; ct.page = t.page; ct.id = t.id; ct.text = t.text; ct.file = t.file; ct.line = t.line;
					res.texts.push_back(ct);
				}
			for (const std::wstring& f : includedFiles()) res.includedFiles.push_back(f);
			if (!ok && res.errors == 0) { CompileMessage m; m.error = true; m.text = L"The script could not be compiled."; res.messages.push_back(m); res.errors = 1; }
			progress(i, total, in, true, res);
		}
		if (!req.extraTexts.empty() && !req.textFile.empty() && !(req.cancel && req.cancel->load()))
		{
			sink(L"Writing " + std::to_wstring(req.extraTexts.size()) + L" additional text(s) ...");
			if (!exportExtraTexts()) { sink(L"FAILED - the additional texts could not be written"); ++failed; }
		}
		clearExtraTexts();
	}
	catch (const std::exception& e)
	{
		const char* w = e.what();
		sink(L"Error: " + std::wstring(w, w + strlen(w)));
		setTextExportFile(std::wstring());
		return -1;
	}
	setTextExportFile(std::wstring());
	return failed;
}

int runDecompile(const DecompileRequest& req, const LineSink& sinkOut, const DecompileProgress& progress)
{
	std::lock_guard<std::mutex> lock(g_runMutex);
	std::vector<std::wstring> cur;
	bool collecting = false;
	const LineSink sink = [&](const std::wstring& l) { if (collecting) cur.push_back(l); sinkOut(l); };
	Capture capture(sink);
	int failed = 0;
	try
	{
		setLogCallback(nullptr);
		sink(L"Loading data file: " + req.dataFile + L" ...");
		if (!loadData(req.dataFile))
		{
			sink(L"FAILED - the data file could not be loaded. If it was built with an older XScript Compiler, rebuild it.");
			return -1;
		}
		sink(L"OK");
		std::wstring outDir = req.outDir;
		if (!outDir.empty() && outDir.back() != L'/' && outDir.back() != L'\\') outDir += L'/';
		const int total = (int)req.files.size();
		for (int i = 0; i < total; ++i)
		{
			const std::wstring& in = req.files[i];
			size_t slash = in.find_last_of(L"/\\");
			std::wstring name = slash == std::wstring::npos ? in : in.substr(slash + 1);
			size_t dot = name.find_last_of(L'.');
			if (dot != std::wstring::npos && dot > 0) name = name.substr(0, dot);
			const std::wstring out = outDir + name + L".xs";
			progress(i, total, in, false, DecompileFileResult());
			DecompileFileResult res;
			res.output = out;
			sink(L"Decompiling script: " + in + L" ...");
			cur.clear();
			bool ok = false;
			std::wstring why;
			collecting = true;
			try { ok = decompileScriptFile(in, out, req.useNamespace); }
			catch (const std::exception& e) { const char* w = e.what(); why = std::wstring(w, w + strlen(w)); }
			collecting = false;
			if (ok) sink(L"\tOK -> " + out);
			else
			{
				sink(L"\tFAILED");
				++failed;
				if (why.empty())
					for (const std::wstring& l : cur)
					{
						if (l.empty()) continue;
						std::wstring t = l;
						while (!t.empty() && (t[0] == L'\t' || t[0] == L' ')) t.erase(0, 1);
						if (!why.empty()) why += L"\n";
						why += t;
					}
				if (why.empty()) why = L"The script could not be decompiled (is it a compiled script, and was the data file made for it?).";
			}
			res.ok = ok;
			res.message = why;
			progress(i, total, in, true, res);
		}
	}
	catch (const std::exception& e)
	{
		const char* w = e.what();
		sink(L"Error: " + std::wstring(w, w + strlen(w)));
		return -1;
	}
	return failed;
}
}

namespace bridge
{
	std::wstring extractGameFile(const std::wstring& gameDir, const std::wstring& addon, const std::wstring& vfsPath, const std::wstring& outPath)
	{
		std::lock_guard<std::mutex> lock(g_runMutex);
		if (!hasGameFileReader()) return std::wstring();
		try { return ::extractGameFile(gameDir, addon, vfsPath, outPath); } catch (...) { return std::wstring(); }
	}

	bool compressPck(const std::wstring& file) { return VFSHelper_CompressPck(file.c_str()); }

	bool readCompiledScript(const std::wstring& file, std::wstring& text)
	{
		std::vector<wchar_t> buf;
		if (!VFSHelper_ReadFile(file.c_str(), buf)) return false;
		size_t n = buf.size();
		while (n > 0 && buf[n - 1] == 0) --n;
		text.assign(buf.data(), n);
		return true;
	}
}

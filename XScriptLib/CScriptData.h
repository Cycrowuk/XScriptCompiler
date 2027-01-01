#pragma once
#include <cstdint>
#include <unordered_map>
#include <unordered_set>

#define MAINTYPE(typecode) (((typecode)>>16) & 0xFF)					/**< Get the maintype from a type code. */
#define SUBTYPE(typecode) ((typecode) & 0xFFFF)							/**< Get the subtype of a type code. */
#define TYPECODE(maintype,subtype) (((maintype)<<16) | (subtype))		/**< Combine \a maintype and \a subtype in one integer. */

#define DATAVERSION 5   // (4 is still read: it has no MESSAGE section)

// Forward declarations
namespace XScript { class ParseArguments; }

namespace XScript
{
	enum class SpecialFunction
	{
		GetArray,
		GetArrayDouble,
		SetArray,
		SetArrayDouble,
		SetArrayFromArray,
	};

	/** A single line in a macro's expansion routine */
	struct MacroRoutineLine
	{
		enum class Type { Expression, StartBlock, EndBlock, BlockCommands };
		Type         type;
		std::wstring text; // for Expression — template with %ARG0%, %ARG1%, $0, $1 etc.

		// Optional function calls whose return values substitute $0, $1 etc.
		struct FuncArg
		{
			unsigned int funcId;   // function to call
			int          argPos;   // which passed macro argument to pass (-1 = none)
		};
		std::vector<FuncArg> funcArgs;
	};

	/** A function macro defined in x3fl.xml — expands to XScript source at compile time */
	struct MacroData
	{
		std::wstring                  name;
		std::vector<std::wstring>     argNames; // positional argument names
		bool                          hasBlock; // true if routine contains <BlockCommands/>
		std::vector<MacroRoutineLine> routine;
	};

	struct GameData
	{
		std::wstring id;
		std::wstring name;
		std::wstring dir;
		unsigned int language;
		std::vector<unsigned int> textPrefixes;
		unsigned int engineMin;
		unsigned int engineMax;
	};

	// A command category (the in-game script editor menu). parent == 0 means top level.
	// Categories are kept in menu order; children follow the XML order.
	struct CategoryData
	{
		unsigned int id = 0;
		unsigned int parent = 0;
		std::wstring name;
	};

	struct RaceData
	{
		unsigned int id;
		std::wstring code;
		std::wstring name;
		std::wstring desc;
	};

	struct CustomDataEntry
	{
		std::wstring code;
		std::wstring desc;
		std::wstring strID;
		int intID = 0;
		std::wstring nsAlias; // optional: extra member name inside the group's namespace (ns::alias)
	};

	struct CustomData
	{
		std::wstring name;
		std::wstring desc;
		bool isStringData = false;
		std::wstring ns;      // optional: namespace for every entry in this group (ns::code, ns::alias)
		DataTypes datatype = DataTypes::Unknown;
		std::map<std::wstring, CustomDataEntry> entries;
		std::vector<std::wstring> strKeys;
		std::vector<int> intKeys;
		std::map<std::wstring, unsigned int> keyMap;
		std::map<std::wstring, std::wstring> strLookup;
		std::map<int, std::wstring> intLookup;
	};
	class ConstantData
	{
	private:
		DataTypes _type;
		DataTypes _subtype;
		std::wstring _name;
		std::wstring _strData;
		unsigned int _id;
		ConstGroup* _pGroup;

	public:
		ConstantData();
		ConstantData(DataTypes type, const std::wstring& name, unsigned int id, ConstGroup* group, DataTypes subtype = DataTypes::Unknown);
		ConstantData(DataTypes type, const std::wstring& name, unsigned int id, DataTypes subtype = DataTypes::Unknown);

		void setGroup(ConstGroup* group);
		void setStrData(const std::wstring& data);

		const std::wstring& strData() const;
		ConstGroup* group() const;

		DataTypes subtype() const;
		DataTypes type() const;
		unsigned int id() const;
	};

	class Properties
	{
	private:
		unsigned int _getter;
		unsigned int _setter;
		std::wstring _description;

	public:
		Properties();
		Properties(unsigned int getter, unsigned int setter, const std::wstring &desc);
		unsigned int getter() const;
		unsigned int setter() const;
		const std::wstring& description() const;
	};

	class CScriptData
	{
		friend class ScriptDataReader;

	public:
		// ── Script definitions — extracted from .xs/.xml files during --builddata ─
		struct ScriptArgDef
		{
			ParDef pardef;
			std::vector<ParDef> altPardefs; // extra accepted types from "Integer|String $x" (pardef is the first)
			std::wstring name; // parameter name (from .xs); may be empty for .xml-sourced
			std::wstring desc; // description (from .xml SetArgument); may be empty
			std::unordered_set<DataTypes> overrideTypes; // from #scriptargs: when not empty these are the accepted types instead of pardef
		};
		struct ScriptDef
		{
			std::wstring name;                           // base filename, e.g. "plugin.myscript"
			std::wstring description;                    // from #DESCRIPTION (.xs) or the xml description field
			bool fromXs = false;                         // true when the definition came from an .xs source file (not a compiled .xml/.pck)
			std::unordered_set<DataTypes> returnTypes;   // empty = unknown (xml-only source)
			std::vector<ScriptArgDef> args;
		};

	private:
		struct DataFileHeaderRaw
		{
			short version;
			short count;
			char header[14];
		};
		struct DataFileHeader
		{
			bool success;
			std::string header;
			unsigned int version;
			unsigned int count;
		};
		struct GameDataFileData
		{
			unsigned short engineMin;
			unsigned short engineMax;
			unsigned short texts;
			unsigned short language;
			unsigned short idSize;
			unsigned short nameSize;
			unsigned short dirSize;
		};
		struct DataTypeFileData
		{
			uint32_t id;
			unsigned char isObject;
			unsigned short idSize;
			unsigned short nameSize;
			unsigned short descSize;
			unsigned short prefixSize;
		};
		struct ParDefFileData
		{
			uint32_t id;
			uint32_t flags;
			unsigned short idSize;
			unsigned short nameSize;
			unsigned short descSize;
			unsigned short datatypes;
		};
		struct WareTypeFileData
		{
			uint32_t id;
			unsigned short idSize;
			unsigned short nameSize;
			unsigned short descSize;
		};
		struct ConstantFileData
		{
			uint32_t id;
			uint32_t subtype;
			unsigned short idSize;
			unsigned short groupSize;
		};
		struct ConstantNamespaceFileData
		{
			unsigned short idSize;
			unsigned short entries;
		};
		struct ConstGroupFileData
		{
			unsigned short idSize;
			unsigned short descSize;
		};
		struct CommandFileData
		{
			uint32_t datatype;
			unsigned short entries;
			unsigned short nameSize;
			unsigned short descSize;
		};
		struct ObjectCommandFileData
		{
			uint32_t id;
			unsigned short idSize;
			unsigned short nameSize;
			unsigned short descSize;
			unsigned short shortSize;
		};
		struct FunctionFileData
		{
			uint32_t id;
			unsigned short idSize;
			unsigned short descSize;
			unsigned short argCount;
			unsigned char flags;  // bit 0 = allowNull, bit 1 = allowNullObject
			unsigned short refObj;
			unsigned short orderCount;
			unsigned short exampleSize;
			unsigned short returnArg;
			unsigned short returnType;
			unsigned short returnCount;
			unsigned char undefinedArgs;
			unsigned short commandTextSize;
		};
		struct FunctionArgFileData
		{
			uint32_t id;
			unsigned short descSize;
			unsigned short groupSize;
			unsigned short flags; // bit 0 = scriptCheck
		};
		struct CategoryFileData
		{
			uint32_t id;
			uint32_t parent;
			unsigned short nameSize;
			unsigned short reserved; // explicit, so the struct is 12 bytes with no hidden padding
		};
		struct CategoryMapFileData
		{
			uint32_t funcId;
			unsigned short count; // followed by count x uint32 category ids
			unsigned short reserved;
		};
		struct SpecialFuncFileData
		{
			unsigned short id;
			unsigned short funcId;
		};
		struct SpecialKeyFileData
		{
			unsigned short id;
			unsigned short idSize;
		};
		struct ObjectTypeFileData
		{
			unsigned short dt;
			unsigned short size;
		};
		struct CustomFileData
		{
			unsigned short entries;
			uint32_t datatype;
			unsigned short nameSize;
			unsigned short descSize;
			unsigned short isString;
		};

		struct CustomEntryFileData
		{
			unsigned short codeSize;
			unsigned short descSize;
			unsigned short idSize;
			short id;
		};
		struct RaceFileData
		{
			unsigned short codeSize;
			unsigned short descSize;
			unsigned short nameSize;
			unsigned short id;
		};
		struct PropertiesData
		{
			unsigned short nameSize;
			unsigned short descSize;
			unsigned short getterID;
			unsigned short setterID;
		};

	private:
		std::map<const std::wstring, InternalFunctions> _internalFunctions;
		std::map<const std::wstring, unsigned int> _globalFunctions;
		std::map<const std::wstring, std::vector<unsigned int>> _functionAliases; // alias name → list of overload function IDs
		std::map<const std::wstring, std::map<const std::wstring, unsigned int>> _namespaceFunctions; // namespace → (alias → functionId)
		std::map<const std::wstring, std::map<const std::wstring, std::vector<unsigned int>>> _namespaceOverloads; // namespace → (alias → every function id using it; several when the alias is shared)
		void _addNamespaceFunction(const std::wstring& ns, const std::wstring& alias, unsigned int id);
		std::map<const std::wstring, MacroData> _macros; // function macros
		std::map<std::string, std::string> _messages;    // localised compiler texts (id -> UTF-8 text), the <Messages> section of the data xml
		std::map<DataTypes, std::map<const std::wstring, unsigned int>> _objectTypeFunctions;
		std::map<const std::wstring, unsigned int> _objectFunctions;
		std::map<const std::wstring, Properties> _objectProperties;
		std::map<const std::wstring, ConstantData> _constData;
		std::map<const std::wstring, unsigned int> _wareTypes;
		std::map<const std::wstring, unsigned int> _dataTypes;
		std::map<SpecialFunction, unsigned int> _specialFunctions;
		std::map<const std::wstring, unsigned int> _specialKeywords;
		std::unordered_map<std::wstring, ScriptDef> _scripts; // base name -> script definition
		std::map<unsigned int, std::wstring> _constants;
		std::map<const std::wstring, ConstGroup> _constantGroups;
		std::map<const std::wstring, std::map<const std::wstring, ConstantData>> _constantNamespaces;
		std::map<const std::wstring, unsigned int> _races;
		std::vector<CategoryData> _categories; // menu order, parents before children

		std::vector<std::wstring> _internalFunctionLookup;
		std::vector<Function> _functionData;
		std::map<unsigned int, WareTypeData> _wareTypesData;
		std::map<unsigned int, RaceData> _raceData;
		std::map<DataTypes, Commands> _commands;

		std::map<const std::wstring, ParDef> _pardefs;
		std::vector<ParDefData> _pardefData;
		std::map<unsigned int, DataTypeData> _dataTypesData;

		std::map<DataTypes, CustomData> _customData;
		// namespace -> (member -> entry code), built lazily from _customData
		mutable std::map<std::wstring, std::map<std::wstring, std::wstring>> _customNsCache;
		mutable bool _customNsDirty = true;
		void _buildCustomNamespaces() const;

		GameData	_gameData;

		unsigned int	_elseCommand;
		unsigned int	_endCommand;
		unsigned int	_returnCommand;
		unsigned int	_continueCommand;
		unsigned int	_expressionCommand;
		unsigned int	_hiddenGotoCommand;
		unsigned int	_breakCommand;
		unsigned int	_defineLabelCommand;
		unsigned int	_gotoCommand;
		unsigned int	_gosubCommand;

	public:
		CScriptData();
		virtual ~CScriptData();

		const GameData& gameData() const;

		InternalFunctions findInternalFunction(const std::wstring& function) const;
		const Function* findGlobalFunction(const std::wstring& function) const;
		const Function* findBestGlobalFunction(const std::wstring& function, int argCount, const ParseArguments* args = nullptr) const;
		// argCount >= 0: when several functions share the alias (array::sort), the one taking that many arguments is returned
		const Function* findNamespaceFunction(const std::wstring& ns, const std::wstring& alias, int argCount = -1) const;
		/** Returns {namespace, alias} for a function ID if it belongs to a namespace, or {"",""} */
		std::pair<std::wstring, std::wstring> findNamespaceForFunction(unsigned int funcId) const;
		/** Returns the macro with the given name, or nullptr */
		const MacroData* findMacro(const std::wstring& name) const;
		const Function* getSpecialGlobalFunction(SpecialFunction func) const;
		const Function* findObjectFunction(const std::wstring& function) const;
		const Function* findBestObjectFunction(const std::wstring& function, int argCount, const ParseArguments* args = nullptr) const;
		const Properties* findObjectProperty(const std::wstring& prop) const;
		const Function* findObjectPropertySetter(const std::wstring& prop) const;
		const Function* findObjectPropertyGetter(const std::wstring& prop) const;
		const Function* findObjectTypeFunction(DataTypes type, const std::wstring& function) const;
		const ParDefData* findParDefData(const std::wstring& pardef) const;
		const ParDefData* findParDefForDataType(DataTypes dt) const; // find narrowest pardef accepting this datatype

		// Script definition registry — populated during --builddata from .xs/.xml files
		void addScript(const ScriptDef& def) { _scripts[def.name] = def; }
		const ScriptDef* findScript(const std::wstring& name) const;
		const std::unordered_map<std::wstring, ScriptDef>& scripts() const { return _scripts; }
		const ConstantData* findConstant(const std::wstring& constant) const;
		const ConstantData* findConstant(const std::wstring& ns, const std::wstring& constant) const;
		const DataTypeData* findDatatypeByPrefix(const std::wstring& name, unsigned int& outId) const;
		unsigned int findSpecialKeyword(const std::wstring& keyword) const;
		const DataTypeData* findDatatype(const std::wstring& datatype) const;
		const DataTypeData* findDatatype(DataTypes datatype) const;
		const Commands* findCommandsList(DataTypes data) const;

		std::wstring getDataTypeName(DataTypes type) const;
		std::wstring getDataTypeCode(DataTypes type) const;
		std::wstring getWareTypeCode(unsigned int waretype) const;
		std::wstring getConstantCode(unsigned int constID) const;
		std::wstring getRaceCode(unsigned int raceID) const;
		const CustomData* getCustomDatatype(DataTypes dt) const;
		/** Works out the primary ns::member an entry is reachable as. The namespace is the group's
		    namespace attribute (else the code's "prefix." part, else the group name); the member is the
		    entry's namespaceAlias (else the code). ns::code is always accepted too. */
		static void resolveCustomNamespace(const CustomData& group, const CustomDataEntry& entry, std::wstring& ns, std::wstring& member);
		const ObjectCommand* getCommand(DataTypes dt, unsigned int cmd) const;
		const ParDefData* getParDefData(ParDef id) const;
		const Function* getFunction(unsigned int id) const;
		const std::vector<CategoryData>& categories() const { return _categories; }
		const CategoryData* findCategory(unsigned int id) const;

		const std::map<const std::wstring, unsigned int>& races() const;
		const std::map<DataTypes, Commands>& commands() const;
		const std::map<const std::wstring, ConstantData>& constantData() const;
		const std::vector<Function>& functionData() const;
		const std::map<const std::wstring, unsigned int>& dataTypes() const;

		// ── read-only views of the loaded data (used by XScript Studio's data viewer) ──
		const std::map<const std::wstring, unsigned int>& globalFunctions() const { return _globalFunctions; }                              // name -> function id
		const std::map<const std::wstring, std::vector<unsigned int>>& functionAliases() const { return _functionAliases; }               // alias -> function ids
		const std::map<const std::wstring, std::map<const std::wstring, unsigned int>>& namespaceFunctions() const { return _namespaceFunctions; } // namespace -> alias -> id
		const std::map<const std::wstring, unsigned int>& objectFunctions() const { return _objectFunctions; }                              // name -> function id
		const std::map<DataTypes, std::map<const std::wstring, unsigned int>>& objectTypeFunctions() const { return _objectTypeFunctions; }
		const std::map<const std::wstring, Properties>& objectProperties() const { return _objectProperties; }
		const std::map<const std::wstring, std::map<const std::wstring, ConstantData>>& constantNamespaces() const { return _constantNamespaces; }
		const std::map<const std::wstring, ConstGroup>& constantGroups() const { return _constantGroups; }
		const std::map<unsigned int, RaceData>& raceData() const { return _raceData; }
		const std::map<unsigned int, WareTypeData>& wareTypesData() const { return _wareTypesData; }
		const std::map<DataTypes, CustomData>& customData() const { return _customData; }
		const std::map<unsigned int, DataTypeData>& dataTypesData() const { return _dataTypesData; }
		const std::vector<ParDefData>& parDefData() const { return _pardefData; }
		const std::map<const std::wstring, MacroData>& macros() const { return _macros; }
		const std::map<std::string, std::string>& messages() const { return _messages; }

		unsigned int elseCommand() const;
		unsigned int endCommand() const;
		unsigned int returnCommand() const;
		unsigned int continueCommand() const;
		unsigned int breakCommand() const;
		unsigned int expressionCommand() const;
		unsigned int hiddenGotoCommand() const;
		unsigned int defineLabelCommand() const;
		unsigned int gotoCommand() const;
		unsigned int gosubCommand() const;

		bool readXMLData(const std::wstring& filename);
		bool saveData(const std::wstring& filename);
		bool loadBinaryData(const std::wstring& filename);
		bool loadData(const std::wstring& filename);
		bool viewData(const std::wstring& filename, const std::vector<std::string>& sections = {}, bool verbose = false) const;
		void resetData();

	private:
		bool _writeHeader(std::ofstream &out, const std::string& name, unsigned int version, unsigned int count);
		DataFileHeader _readHeader(std::ifstream& in, short version);
		bool _writeFunction(std::ofstream& out, const std::wstring& name, unsigned int id);
		bool _readFunction(std::ifstream& in, std::map<const std::wstring, unsigned int> &list);
	};

}


// ============================================================
//  XScript Compiler v1.0 Feature Test
//  Tests: preprocessor, user functions, subs, while loops,
//         continue/break, foreach macro (single, nested,
//         sequential, function/method call as array argument),
//         foreach with continue/break, script calls, arrays,
//         tables, labels/goto, race:: namespace, parameter
//         descriptions, multi-type main arguments,
//         #pragma warning, unused-variable warning,
//         user function calls with call arguments
//  v1.2:  switch, inline arrays and tables, forTable,
//         function calls as macro arguments, foreach inside
//         if inside foreach, T() texts and #text directives
//         (compile with --text <file> to export the texts)
// ============================================================

#DESCRIPTION "XScript v1.0 Feature Test Script"
#VERSION 1
#COMMAND 0

// ── Basic #define ─────────────────────────────────────────────
#define MAX_COUNT 100
#define ADD(a, b) a + b
#define CLAMP(v, lo, hi) (v < lo) ? lo : (v > hi) ? hi : v

// ── Presence-only define for #ifdef ───────────────────────────
#define FEATURE_ENABLED

// ── #ifdef / #ifndef / #elseif / #else / #endif ───────────────
#ifdef FEATURE_ENABLED
    #define PLATFORM_VALUE 1
#elseif MISSING_SYMBOL
    #define PLATFORM_VALUE 2
#else
    #define PLATFORM_VALUE 3
#endif

// ── User-defined functions (v0.8) ─────────────────────────────

// Function with explicit pardef types
function DATATYPE_INT hasSector(VARSECTOR $sector)
{
    if ($sector == NULL)
    {
        return(FALSE);
    }
    return(TRUE);
}

// Function with parameter descriptions (documentation only for non-main
// functions; shown by the VS Code extension on hover / signature help)
function DATATYPE_INT addScaled(DATATYPE_INT $value "Value to scale", DATATYPE_INT $factor "Multiplier")
{
    return($value * $factor);
}

// Function that takes an array (used with a method call as the argument)
function DeleteArray(ARRAY $array "Array whose items are destroyed")
{
    if ($array)
    {
        $n = array::size($array);
        while ($n)
        {
            dec($n);
            $item = $array[$n];
            $item->destruct(TRUE);
        }
    }
}

// Function with no pardef (defaults to VALUE)
function getDoubled($value)
{
    return($value * 2);
}

// Returning a function call, an array read or an expression
function getRandomSector()
{
    return sector::get(0, 0);
}

// Function with multiple parameters, mixed typed and untyped
function DATATYPE_INT clampValue($value, DATATYPE_INT $lo, DATATYPE_INT $hi)
{
    if ($value < $lo)
    {
        return($lo);
    }
    if ($value > $hi)
    {
        return($hi);
    }
    return($value);
}

// void function (no return value used)
function DATATYPE_NULL logValue($value)
{
    $fn.logValue.output = $value;
}

// ── Subs (v0.8 block syntax) ──────────────────────────────────

// Sub before main — should be deferred and emitted after main
sub initCounters()
{
    $initCount = 0;
    $initFlag = TRUE;
}

// ── v1.2: #text directive ─────────────────────────────────────
// Adds texts to the --text export without using them in the script.
// They produce no code.
#text 9100 1 "Text that is only exported"
#text 9100 2 "Quotes \" and <markup> & ampersands are escaped"

// ── v1.2: #datahint directive ─────────────────────────────────
// Tells the compiler what data::get returns for a key. No code is produced.
#datahint "test.hint.table" Table
#datahint "test.hint.number" Integer|String
#datahint "test.hint.page" Integer 9100

// ── v1.2: switch in a user function that is defined before main ──
// Several cases can share a block, there is no fall through, and every
// block (including default) ends with break; which is not written out.
function DATATYPE_STRING describeLevel(DATATYPE_INT $level)
{
    $text = "unknown";
    switch ($level)
    {
        case 0:
        case 1:
            $text = "low";
            break;
        case 2:
            $text = "medium";
            break;
        default:
            $text = "high";
            break;
    }
    // else / else if inside a function defined before main
    if ($level > 10)
    {
        $text = "very high";
    }
    else if ($level < 0)
    {
        $text = "negative";
    }
    else
    {
        $text = $text;
    }
    return($text);
}

// ── main function (required, v0.8) ────────────────────────────
// Parameters carry an optional description string that is written to the
// output script. "NUMBER|STRING" accepts several types for compile-time
// checks and is written out as a single type (VALUE, or the first type
// when compiled with --multitype first).
function main(VARSECTOR $sector "Sector to process", SHIP $ship "Ship to use", NUMBER|STRING $mode "Mode: number or name")
{
    // ── #ifdef inside function body ───────────────────────────
    #ifdef FEATURE_ENABLED
    $debugMode = TRUE;
    #else
    $debugMode = FALSE;
    #endif

    #ifndef MISSING_SYMBOL
    $flag = TRUE;
    #endif

    // ── Multi-type argument: both calls below are valid ───────
    $modeCopy = $mode;

    // ── Basic variables and assignment ────────────────────────
    $count = 0;
    $name = "test ship";
    $empty = NULL;

    // ── Constants ─────────────────────────────────────────────
    $player = PLAYERSHIP;
    $owner  = ThisOwner;
    $raceFlag = Xenon;
    $raceArgon = race::Argon;
    $raceBoron = race::Boron;
    $page = TextPage::MiscVoice;

    // ── User-defined function calls (v0.8) ────────────────────

    // Bare call (no return value)
    logValue($count);

    // Call with return value
    $doubled = getDoubled($count);
    $randomSector = getRandomSector();
    if ($randomSector) { $doubled = $doubled + 0; }

    // Call used in expression context (assignment)
    $clamped = clampValue($count, 0, MAX_COUNT);

    // Call with sector argument
    $sectorExists = hasSector($sector);

    // Call with described parameters
    $scaled = addScaled($count, 3);

    // Call whose argument is itself a method call (must be evaluated first)
    DeleteArray($sector->getSectorCustomObjects());

    // Call inside if condition block
    if ($sectorExists)
    {
        $count += 1;
    }

    // ── Gosub for plain sub (v0.8 block syntax, called before main) ──
    gosub initCounters;
    $count += $initCount;

    // ── Simple if/else if/else ────────────────────────────────
    if ($count > 10)
    {
        $count = 0;
    }
    else if ($count > 5)
    {
        $count = 5;
    }
    else
    {
        $count = 1;
    }

    // ── Nested function calls as arguments ────────────────────
    $result = random($count + 10);

    // ── if with function in condition ─────────────────────────
    if (random($count + 5) > 3)
    {
        $count += 1;
    }

    // ── Compound assignment ───────────────────────────────────
    $count += 10;
    $count -= 3;
    $count *= 2;
    $count /= 4;

    // ── Pre and post increment ────────────────────────────────
    ++$count;
    $count++;
    --$count;
    $count--;

    // ── Arrays ───────────────────────────────────────────────
	$array = array::alloc();
    $array[0] = 100;
    $array[1] = 200;
    $val = $array[0];
    $idx = 1;
    $val = $array[$idx];
    $array[$count] = $result;

    // ── Tables ───────────────────────────────────────────────
	$table = table::alloc();
    $table["key"]  = "value";
    $table[1]      = TRUE;
    $table[$count] = $result;
    $tval = $table["key"];

    // ── Multi-dimensional arrays ──────────────────────────────
	$grid = array::alloc();
    $grid[0][0] = 1;
    $grid[1][2] = $count;
    $gval = $grid[0][0];

    // ── While loop ───────────────────────────────────────────
    $i = 0;
    while ($i < 10)
    {
        $i += 1;
    }

    // ── While with post-increment in condition ────────────────
    $i = 0;
    while ($i++ < 5)
    {
        $result = $i;
    }

    // ── Continue inside while ────────────────────────────────
    $i = 0;
    while ($i < 10)
    {
        $i += 1;
        if ($i == 5)
        {
            continue;
        }
        $result = $i;
    }

    // ── Break inside while ───────────────────────────────────
    $i = 0;
    while ($i < 100)
    {
        if ($i >= 10)
        {
            break;
        }
        $i += 1;
    }

    // ── Single-line while (no braces) ────────────────────────
    $i = 0;
    while ($i < 5) $i += 1;

    // ── Nested while loops ───────────────────────────────────
    $i = 0;
    while ($i < 3)
    {
        $j = 0;
        while ($j < 3)
        {
            $grid[$i][$j] = $i + $j;
            $j += 1;
        }
        $i += 1;
    }

    // ── Plain label/goto/gosub (existing syntax) ─────────────
    gosub doWork;

    $result = $workResult;
    $flag = TRUE;
    goto cleanup;

    cleanup:
        $count = 0;

    // ── Array utility functions ───────────────────────────────
    $size = arraySize($array);
    $keys = tableKeys($table);

    // ── Array with post-increment in subscript ───────────────
    $i = 0;
    $array[$i++] = 10;
    $array[$i++] = 20;

    // ── #define usage ─────────────────────────────────────────
    $limit = MAX_COUNT;
    $sum   = ADD($count, 10);

    // ── Not modifier ─────────────────────────────────────────
    if not ($count > MAX_COUNT)
    {
        $count += 1;
    }

    // ── Conditional compilation with #define ─────────────────
    #ifdef FEATURE_ENABLED
    $count += PLATFORM_VALUE;
    #endif

    // ── v0.9: Script calls (call command) ────────────────────
    // Standard object call — $ship->call("script.name", args...)
    $result = $ship->call("plugin.test.script", $count, $sector);

    // allowNullObject — bare call() without an object, auto-inserts NULL
    $result = call("plugin.test.script", $count, $sector);

    // Return type inference
    $scriptResult = call("plugin.test.script", $count, $sector);

    // Call on explicit NULL object
    $result = NULL->call("plugin.test.script", $count);

    // ── v0.9: Foreach — single loop, simple body ─────────────
	$shipList = array::alloc();
    $shipList[0] = PLAYERSHIP;
    $shipList[1] = PLAYERSHIP;
    $shipList[2] = PLAYERSHIP;

    foreach($currentShip, $shipList)
    {
        $count += 1;
    }

    // ── v0.9: Foreach — continue inside foreach ───────────────
    $result = 0;
    foreach($currentShip, $shipList)
    {
        if ($count > 50)
        {
            continue;
        }
        $result += 1;
    }

    // ── v0.9: Foreach — break inside foreach ─────────────────
    $result = 0;
    foreach($currentShip, $shipList)
    {
        if ($result >= 1)
        {
            break;
        }
        $result += 1;
    }

    // ── v0.9: Foreach — body with if/else/while ───────────────
	$itemList = array::alloc();	
    $itemList[0] = 1;
    $itemList[1] = 2;
    $itemList[2] = 3;

    foreach($currentItem, $itemList)
    {
        $test = $currentItem + 10;
        if ($test > 11)
        {
            $result = $result + $test;
        }
        else
        {
            $result = 0;
        }
        while ($test > 0)
        {
            $test -= 1;
        }
    }

    // ── v0.9: Foreach — sequential (two foreachs in a row) ───
    foreach($currentShip, $shipList)
    {
        $count += 1;
    }
    foreach($currentItem, $itemList)
    {
        $result += $currentItem;
    }

    // ── v0.9: Foreach — nested (inner body simple) ───────────
    foreach($currentItem, $itemList)
    {
        foreach($currentShip, $shipList)
        {
            $result = $currentItem + $count;
        }
    }

    // ── v0.9: Foreach — nested with body after inner foreach ──
    // (tests that outer body content runs AFTER inner while closes)
    foreach($currentItem, $itemList)
    {
        foreach($currentShip, $shipList)
        {
            $result = $currentItem + $count;
        }
        $count += 1;
        $result = $currentItem + $count;
    }

    // ── v0.9: Foreach — nested with continue/break in outer ──
    foreach($currentItem, $itemList)
    {
        foreach($currentShip, $shipList)
        {
            $result = $currentShip + $currentItem;
        }
        if ($count > 10)
        {
            continue;
        }
        $result = $currentItem;
    }

    // ── v0.9: Foreach — nested with if/else/while in outer body
    foreach($currentItem, $itemList)
    {
        foreach($currentShip, $shipList) {
            $result = 10;
        }
        $test = $currentItem + 2;
        $result = $currentItem + $count;
        if ($test > 20)
        {
            $result = $result + 20;
            continue;
        }
        else
        {
            $result = 10;
        }
        while ($test)
        {
            $result = $result + 10;
        }
    }

    // ── v1.0: Foreach — array comes from a function / method call ──
    // The call is evaluated once into a generated variable.
    foreach($wreck, $sector->getWrecks())
    {
        $count += 1;
    }

    // Nested: outer from a method call, inner from a variable
    foreach($wreck, $sector->getWrecks())
    {
        foreach($currentItem, $itemList)
        {
            $result = $wreck + $currentItem;
        }
    }

    // ── v1.0: #pragma warning ────────────────────────────────
    // Calling a script whose argument accepts several types triggers an
    // "Argument datatype mismatch" warning; disable it around the call.
    $tmp = "text";
    #pragma warning disable InvalidDataType
    $result = $ship->call("plugin.test.script", $tmp, 5000);
    #pragma warning restore InvalidDataType

    // Several warnings at once, by name or number, and "all"
    #pragma warning disable InvalidDataType UnusedVariable
    $ignoredValue = 123;
    #pragma warning enable InvalidDataType UnusedVariable

    // ── v1.0: Unused-variable warning ────────────────────────
    // $neverRead is assigned but never used: expect a warning here.
    $neverRead = 99;

    // Suppressed on purpose
    #pragma warning disable UnusedVariable
    $neverReadQuiet = 99;
    #pragma warning enable UnusedVariable

    // ── v0.9: Foreach — deeply nested (3 levels) ─────────────
	$levelList = array::alloc();
    $levelList[0] = 1;
    $levelList[1] = 2;

    foreach($a, $itemList)
    {
        foreach($b, $shipList)
        {
            foreach($c, $levelList)
            {
                $result = $a + $b + $c;
            }
        }
    }


    // ══════════════════════════════════════════════════════════
    //  v1.2 features
    // ══════════════════════════════════════════════════════════

    // (the examples below assign variables without reading them)
    #pragma warning disable UnusedVariable

    // ── switch: strings, constants, expressions, nesting ──────
    $choice = "stop";
    $code = 0;
    switch ($choice)
    {
        case "go":
            $code = 1;
            break;
        case "stop":
        case "halt":
            $code = 2;
            break;
        default:
            $code = -1;
            break;
    }

    // The value can be an expression: it is evaluated once into a generated variable
    switch ($code + 1)
    {
        case 1:
            $code = 10;
            break;
        case 3:
            // nested switch
            switch ($choice)
            {
                case "stop":
                    $code = 30;
                    break;
                case "go":
                    $code = 31;
                    break;
            }
            break;
    }

    // continue is allowed inside a case; a break is only allowed inside a loop in the case
    $spin = 0;
    while ($spin < 5)
    {
        $spin += 1;
        switch ($spin)
        {
            case 2:
                continue;
                break;
            case 4:
                while ($spin < 10)
                {
                    $spin += 1;
                    if ($spin == 8) { break; }
                }
                break;
        }
    }

    // ── Inline arrays: $a = { ... }; ──────────────────────────
    $options = { "option 1", "option 2" };
    $numbers = { 1, $count + 2, random(10) };
    $nestedArray = { { "a", "b" }, { 1 }, "c" };
    $emptyArray = { };
    $multiLine = {
        "line 1",
        "line 2"
    };
    // the old value can be used while building the new one
    $options = { $options[1], $options[0] };

    // ── Inline tables: $t = [ key: value, ... ]; ──────────────
    $settings = [ "name": "test", "count": $count, "roll": random(10) ];
    $mixed = [ "list": { 1, 2, 3 }, "inner": [ "x": 1 ], $count + 1: "computed key" ];
    $emptyTable = [ ];

    // ── forTable macro: key, data, table ──────────────────────
    $tableTotal = 0;
    forTable($tKey, $tData, $settings)
    {
        if ($tKey == "count")
        {
            continue;
        }
        $tableTotal += 1;
    }

    // ── Function call as a macro argument runs inside the if ──
    $guard = 1;
    if ($guard == 1)
    {
        foreach($wreck, $sector->getWrecks())
        {
            $tableTotal += 1;
        }
    }

    // ── foreach inside an if inside a foreach ─────────────────
    foreach($outerWreck, $sector->getWrecks())
    {
        if ($outerWreck == $ship)
        {
            foreach($innerWreck, $sector->getWrecks())
            {
                $tableTotal += 1;
            }
        }
        else
        {
            $tableTotal += 2;
        }
    }

    // ── T(page, id, "default", args...): text lookups ─────────
    // 3 arguments -> readText(page, id)
    // 4 to 8 arguments -> sprintfReadtext(page, id, args...), unused arguments are null
    // The default text is not written to the script; --text exports it.
    $title = T(9100, 10, "Test script title");
    $message = T(9100, 11, "%1 is level %2", $ship->getName(), describeLevel($code));
    $textList = { T(9100, 12, "First"), T(9100, 13, "Second %1", $count) };
    switch (T(9100, 14, "Text as switch value"))
    {
        case T(9100, 15, "Text as case value"):
            $code = 99;
            break;
    }

    // ── #datahint: typed data::get, and a page id read from a hinted key ──
    $hintTable = data::get("test.hint.table");
    $hintPage = data::get("test.hint.page");
    $hintText = T($hintPage, 16, "Text on the page from the data hint");
    $hintCount = $hintTable["count"] + 1;

    // ── Everything together ───────────────────────────────────
    $lookup = [ "levels": { describeLevel(0), describeLevel(5), describeLevel(50) } ];
    $levelNames = $lookup["levels"];
    // Array reads can be used anywhere in an expression: each one is read into a
    // generated variable first ($VarGen.N = $array[i]), also in if/while conditions
    $textCount = arraySize($textList);
    $summary = $title + $message + $levelNames[2] + $options[0] + $textCount + $tableTotal + $numbers[0] + $numbers[1] + $hintText + $hintCount;

    #pragma warning enable UnusedVariable

    return($count);
}

// ── Error cases (uncomment one at a time to check the messages) ──
//   switch ($x) { case 1: $y = 1; case 2: $y = 2; break; }            // case block does not end with break
//   switch ($x) { case 1: $y = 1; break; $z = 1; case 2: break; }     // code between break and next case
//   switch ($x) { default: $y = 1; break; case 1: break; }            // default must be last
//   switch ($x) { case 1: if ($y) { break; } break; }                 // break not inside a loop
//   switch ($x) { case 1: break; case 1: break; }                     // warning: duplicate case value
//   $a = { 1, 2, };                                                   // trailing comma
//   $t = [ "key", 1 ];                                                // table entry needs "key": value
//   $s = T(9100, 1);                                                  // T() needs a default text
//   $s = T(9100, 1, $name);                                           // default text must be a string
//   forTable($k, $table);                                             // macro needs 3 arguments

// ── Sub after main (v0.8 block syntax) ───────────────────────
sub doWork()
{
    $workResult = 42;
    $workResult += 1;
    // early exit via endsub
    if ($workResult > 100)
    {
        endsub;
    }
    $workResult *= 2;
}

// ── Second user function defined after main ───────────────────
// (tests that forward declarations work for calls made before this point)
function DATATYPE_INT tripleValue($value)
{
    $tripled = $value * 3;
    return($tripled);
}

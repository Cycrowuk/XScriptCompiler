Languages of XScript Studio
===========================
Every <code>.json in this folder is a language (en.json, de.json, ...), and <code>.png next to it is its flag (48x24 or similar).
The flag button at the right end of the menu bar lists them; the choice is used from the next start.

A file has three parts:
  "language"  the name shown in the menu
  "studio"    the program's own texts: the English text -> its translation (use "Context|text" as the key to translate a text
              differently in one place; the context is the name of the class)
  "messages"  the compiler's error / warning texts (see the compiler's --exportlanguage); the file of the chosen language is also
              used by the compiler inside Studio (unless a language file is set in Settings > Language)

To start a new language: copy en.json to de.json, change "language", and translate the texts (a text left as English, or empty, is
shown in English). extract_strings.py adds the texts new in a later version to an existing file without touching the translations:
    python3 extract_strings.py de.json

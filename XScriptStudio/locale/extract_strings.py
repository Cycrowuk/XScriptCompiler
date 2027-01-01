#!/usr/bin/env python3
"""Writes (or updates) a language file with every text of XScript Studio's own user interface (the tr("...") texts of ../src).

    python3 extract_strings.py de.json      -> new texts are added to the "studio" part, translations already in the file are kept

Open the json and put the translation as the value of each English text. A text left as it is (or empty) is shown in English.
The "language" name is shown in the language menu; <code>.png next to the file is its flag. Other parts of the file ("messages",
the compiler's texts) are kept as they are."""
import json, os, re, sys

here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(here, '..', 'src')
pat = re.compile(r'(?<![A-Za-z0-9_])tr\(\s*((?:"(?:[^"\\]|\\.)*"\s*)+)')
lit = re.compile(r'"((?:[^"\\]|\\.)*)"')

def unescape(s):
    return re.sub(r'\\(.)', lambda m: {'n': '\n', 't': '\t', 'r': '\r'}.get(m.group(1), m.group(1)), s)

texts = []
for name in sorted(os.listdir(src)):
    if not name.endswith('.cpp'):
        continue
    with open(os.path.join(src, name), encoding='utf-8-sig') as f:
        body = f.read()
    for m in pat.finditer(body):
        t = ''.join(unescape(x) for x in lit.findall(m.group(1)))
        if t.strip() and t not in texts:
            texts.append(t)

out = sys.argv[1] if len(sys.argv) > 1 else 'en.json'
data = {}
if os.path.exists(out):
    with open(out, encoding='utf-8-sig') as f:
        data = json.load(f)
data.setdefault('language', os.path.splitext(os.path.basename(out))[0])
old = data.get('studio', {})
data['studio'] = {t: old.get(t, t) for t in texts}
# the order of a file: language, studio, messages
ordered = {k: data[k] for k in ('language', 'studio', 'messages') if k in data}
ordered.update({k: v for k, v in data.items() if k not in ordered})
with open(out, 'w', encoding='utf-8', newline='\n') as f:
    json.dump(ordered, f, ensure_ascii=False, indent='\t')
    f.write('\n')
print('%s: %d texts' % (out, len(texts)))

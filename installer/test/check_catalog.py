import json, sys
meta = json.load(open(sys.argv[1], encoding='utf-8'))['familyMetadataList']
out = open(sys.argv[2], encoding='latin-1').read().splitlines()
KINDS = ['Sans Serif', 'Serif', 'Display', 'Handwriting', 'Monospace']
LANGS = ['latin','latin-ext','cyrillic','greek','vietnamese','japanese','korean','chinese-simplified','chinese-traditional','chinese-hongkong','arabic','hebrew','thai','devanagari','bengali','tamil']
W = ['Thin','ExtraLight','Light','Regular','Medium','SemiBold','Bold','ExtraBold','Black']
def latin1(s):
    return ''.join(c if ord(c) < 256 else '?' for c in s)
exp = []
for f in meta:
    fam = f['family']
    if not fam or not all(c.isascii() and (c.isalnum() or c == ' ') for c in fam):
        continue
    styles = [(int(k.rstrip('i')), k.endswith('i')) for k in f['fonts'] if 100 <= int(k.rstrip('i')) <= 1000]
    best = min(styles, key=lambda s: (s[1], abs(s[0]-400), s[0])) if styles else (400, False)
    designer = ''
    for d in f['designers']:
        add = (', ' if designer else '') + latin1(d)
        designer = (designer + add)[:63]
    langs = sum(1 << i for i, l in enumerate(LANGS) if l in f['subsets'])
    name = fam.replace(' ', '')
    w = (best[0] + 50) // 100 - 1
    style = W[w] if 0 <= w < 9 else 'Regular'
    file = f"{name}-{'' if w == 3 else style}Italic.ttf" if best[1] else f"{name}-{style}.ttf"
    d = f['dateAdded']
    exp.append([fam[:39], designer, str(KINDS.index(f['category'])), str(min(len(styles),255)), str(best[0]), str(int(best[1])),
                str(f['popularity']), str(f['trending']), d[:4]+d[5:7]+d[8:10], str(f['size']), str(langs), file[:63]])
got = {'json': [], 'tsv': []}
for line in out:
    parts = line.split('\t')
    if parts[0] in got:
        got[parts[0]].append(parts[1:])
    else:
        print('>', line)
for tag in got:
    bad = [(e, g) for e, g in zip(exp, got[tag]) if e != g]
    print(tag, len(got[tag]), 'families, expected', len(exp), '; differing:', len(bad))
    for e, g in bad[:8]:
        print('  expected', e); print('  got     ', g)

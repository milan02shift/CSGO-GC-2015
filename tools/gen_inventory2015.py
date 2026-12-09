# csgo_gc inventory generator for CS:GO 2015 (1.35.1.6). Reads ONLY the 2015 game's own items_game.txt.
# What it makes: everything the 2015 game has + every case / capsule / souvenir package (+ keys); with
# config destroy_used_items 0 stickers, name tags, cases and keys are never used up -> one of each is enough.
#
# usage: python -I gen_inventory2015.py <2015 items_game.txt> <out inventory.txt> [--stattrak] [--no-cases]
#
# What goes in:
#  - every weapon + paint kit pair the 2015 game has an icon for (alternate_icons2/weapon_icons key =
#    (def << 16) | (paint kit << 2) | wear) = guns AND knives, Factory New 0.0, pattern 0
#  - every knife plain (no paint)
#  - every container with "set supply crate series" known by revolving_loot_lists (weapon cases, sticker capsules,
#    autograph capsules, souvenir packages) + its key (associated_items); gifts are not containers -> left out
#  - every sticker kit, music kits 3+ (1 and 2 = the game's default kits), every flair0 item (coins, medals,
#    trophies), 1 name tag
# Rarity: guns = client_loot_lists "[kit]weapon" list suffix, else paint_kits_rarity; knives 6; rest item_rarity.
# Format = csgo_gc inventory.txt: attributes 6 paint kit, 7 seed, 8 wear, 80/81 StatTrak, 113 sticker kit, 166 music.
# Quality 3 = knife star, 4 = unique, 9 = StatTrak.
import sys, os, re, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kv

args = [a for a in sys.argv[1:] if not a.startswith('--')]
SRC, OUT = args[0], args[1]
ST = '--stattrak' in sys.argv
CASES = '--no-cases' not in sys.argv

IG = kv.get(kv.load(SRC), 'items_game')
secs = collections.defaultdict(list)
for k, v in IG:
    if isinstance(v, list): secs[k].extend(v)
prefabs = dict(secs['prefabs']); items = {k: v for k, v in secs['items'] if k.isdigit()}
paints = {k: v for k, v in secs['paint_kits'] if k.isdigit()}; stick = {k: v for k, v in secs['sticker_kits'] if k.isdigit()}

def flat(node, depth=0):
    r = {}
    if depth > 12 or not isinstance(node, list): return r
    pf = kv.get(node, 'prefab')
    if pf:
        for p in pf.split(): r.update(flat(prefabs.get(p), depth + 1))
    for k, v in node: r[k] = v
    return r

RAR = {k: int(kv.get(v, 'value', '0')) for k, v in secs['rarities'] if isinstance(v, list)}
def rar(name, default=1): return RAR.get(name, default) or default
pk_name = {int(i): kv.get(p, 'name') for i, p in paints.items() if isinstance(p, list) and kv.get(p, 'name')}
pk_rar = {k: RAR.get(v, 0) for k, v in secs['paint_kits_rarity'] if isinstance(v, str)}
combo_rar = {}
for lname, lst in secs['client_loot_lists']:
    if not isinstance(lst, list): continue
    suf = lname.rsplit('_', 1)[-1]
    if suf not in RAR: continue
    for e, _ in lst:
        m = re.fullmatch(r'\[([^\]]+)\](\S+)', e)
        if m: combo_rar.setdefault((m.group(1), m.group(2)), RAR[suf])

info = {d: flat(it) for d, it in items.items()}
def is_knife(d): return info[d].get('item_slot') == 'melee' and info[d].get('name', '').startswith(('weapon_bayonet', 'weapon_knife_')) \
    and info[d].get('name') not in ('weapon_knife', 'weapon_knife_t', 'weapon_knifegg')

STA = [('80', 0), ('81', 0)] if ST else []
rows = []   # (def, quality, rarity, attrs)

# plain knives first
knives = sorted((d for d in items if is_knife(d)), key=int)
for d in knives:
    rows.append((d, 3, 6, list(STA)))

# weapon + paint kit pairs from the game's own icon list (wear bucket 0 only)
icons = kv.get(kv.get(IG, 'alternate_icons2'), 'weapon_icons') or []
pairs = []
for key, _ in icons:
    k = int(key)
    if k & 3: continue
    d, pk = str(k >> 16), (k >> 2) & 0x3FFF
    if d not in items or pk == 0: continue
    pairs.append((d, pk))
seen = set()
for d, pk in sorted(pairs, key=lambda p: (not is_knife(p[0]), int(p[0]), p[1])):
    if (d, pk) in seen: continue
    seen.add((d, pk))
    attrs = [('6', float(pk)), ('7', 0.0), ('8', 0.0)]
    if is_knife(d):
        rows.append((d, 3, 6, attrs + STA))
    else:
        cls = info[d].get('name')
        r = combo_rar.get((pk_name.get(pk, ''), cls)) or pk_rar.get(pk_name.get(pk, '')) or 1
        rows.append((d, 9 if ST else 4, r, attrs + STA))
nskins = len(seen)

# containers + keys
revolving = {k for k, v in secs['revolving_loot_lists']}
ncase = 0; keys = []
for d in sorted(items, key=int):
    if not CASES: break
    at = info[d].get('attributes')
    ser = kv.get(kv.get(at, 'set supply crate series'), 'value') if isinstance(at, list) else None
    if not ser or ser not in revolving: continue
    if 'gift' in (info[d].get('name') or '').lower(): continue
    rows.append((d, 4, rar(info[d].get('item_rarity')), [])); ncase += 1
    for kd, _ in kv.get(items[d], 'associated_items') or []:
        if kd in items and kd not in keys: keys.append(kd)
for kd in keys:
    rows.append((kd, 4, rar(info[kd].get('item_rarity')), []))

# stickers
nst = 0
for sid, sk in sorted(stick.items(), key=lambda p: int(p[0])):
    if not isinstance(sk, list) or int(sid) == 0 or not kv.get(sk, 'sticker_material'): continue
    rows.append(('1209', 4, rar(kv.get(sk, 'item_rarity')), [('113', int(sid))])); nst += 1

# music kits (1, 2 = the game's own default kits)
music = [int(m) for m, _ in secs['music_definitions'] if m.isdigit() and int(m) >= 3]
for m in music:
    rows.append(('1314', 4, 3, [('166', m)]))

# coins / medals / trophies (flair slot)
flair = [d for d in sorted(items, key=int) if info[d].get('item_slot') == 'flair0']
for d in flair:
    rows.append((d, 4, rar(info[d].get('item_rarity')), []))

rows.append(('1200', 4, 1, []))   # Name Tag (never used up with destroy_used_items 0)

missing = [r[0] for r in rows if r[0] not in items]
assert not missing, missing[:10]
with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
    f.write('"items"\n{\n')
    for n, (d, q, r, at) in enumerate(rows, 1):
        f.write('\t"%d"\n\t{\n' % n)
        for k, v in (('inventory', n), ('def_index', d), ('level', 1), ('quality', q), ('flags', 0), ('origin', 8), ('in_use', 0), ('rarity', r)):
            f.write('\t\t"%s"\t\t"%s"\n' % (k, v))
        if at:
            f.write('\t\t"attributes"\n\t\t{\n')
            for k, v in at: f.write('\t\t\t"%s"\t\t"%s"\n' % (k, '%f' % v if isinstance(v, float) else v))
            f.write('\t\t}\n')
        f.write('\t}\n')
    f.write('}\n')
print('items', len(rows), '| knives plain', len(knives), '| painted', nskins, '| containers', ncase, '| keys', len(keys),
      '| stickers', nst, '| music', len(music), '| coins/medals', len(flair), '| name tag 1 | bytes', os.path.getsize(OUT))

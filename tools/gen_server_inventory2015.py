# csgo_gc server inventory settings for CS:GO 2015 (1.35.1.6). Reads ONLY the 2015 game's own items_game.txt.
# Server config "inventory_mode" "1" = the server keeps every player's inventory; this tool writes
# csgo_gc/server_inventory.txt (what every player always has + what drops at the end of a match).
#
# usage: python -I gen_server_inventory2015.py <2015 items_game.txt> <out server_inventory.txt>
#
# What goes in:
#  - permanent: every key a container of the game points at (associated_items) + the Name Tag (1200)
#  - cases: every weapon case (container with a loot list of weapons, no tournament event, not a gift), weight 1
#  - stickers: every sticker of every sticker capsule; weight = like opening a random capsule: each capsule counts 1
#    (the autograph capsules of one tournament together count 1), inside a capsule the real grade odds
#    High Grade 80 / Remarkable 16 / Exotic 3.2 / Extraordinary 0.64 (only the grades the capsule has)
#  - maps: map -> its collection (item set) + its souvenir packages (all events, weight 1)
import sys, os, re, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kv

SRC, OUT = sys.argv[1], sys.argv[2]

IG = kv.get(kv.load(SRC), 'items_game')
secs = collections.defaultdict(list)
for k, v in IG:
    if isinstance(v, list): secs[k].extend(v)
prefabs = dict(secs['prefabs'])
items = {k: v for k, v in secs['items'] if k.isdigit()}
cll = dict(secs['client_loot_lists'])
rev = dict(secs['revolving_loot_lists'])
sets = dict(secs['item_sets'])
sticker_id = {kv.get(v, 'name'): int(k) for k, v in secs['sticker_kits'] if k.isdigit() and isinstance(v, list) and kv.get(v, 'name')}
sticker_rarity = {int(k): kv.get(v, 'item_rarity') for k, v in secs['sticker_kits'] if k.isdigit() and isinstance(v, list)}

def flat(node, depth=0):
    r = {}
    if depth > 12 or not isinstance(node, list): return r
    pf = kv.get(node, 'prefab')
    if pf:
        for p in pf.split(): r.update(flat(prefabs.get(p), depth + 1))
    for k, v in node: r[k] = v
    return r

info = {d: flat(it) for d, it in items.items()}

def attr(d, name):
    at = info[d].get('attributes')
    return kv.get(kv.get(at, name), 'value') if isinstance(at, list) else None

GRADES = ('common', 'uncommon', 'rare', 'mythical', 'legendary', 'ancient', 'immortal')

def expand(name, grade=None, seen=None):
    """(entry, grade) of a loot list, sub lists followed; grade = last list name suffix"""
    seen = seen or set()
    if name in seen: return []
    seen.add(name)
    suf = name.rsplit('_', 1)[-1]
    if suf in GRADES: grade = suf
    out = []
    for entry, _ in cll.get(name, []):
        if entry in sets: out.append(('set:' + entry, grade))     # a collection (souvenir packages)
        elif entry in cll: out += expand(entry, grade, seen)
        else: out.append((entry, grade))
    return out

# containers
weapon_cases, capsules, souvenirs = [], [], []   # capsules: (def, [(kit, grade)], event)
keys = []
for d in sorted(items, key=int):
    ser = attr(d, 'set supply crate series')
    if not ser or ser not in rev: continue
    nm = info[d].get('name') or ''
    if 'gift' in nm.lower(): continue
    lst = rev[ser]
    if lst not in cll: continue            # csgo_gc can't open it either (e.g. crate_dhw13_promo)
    entries = expand(lst)
    if not entries: continue
    event = attr(d, 'tournament event id')
    for kd, _ in kv.get(items[d], 'associated_items') or []:
        if kd in items and kd not in keys: keys.append(kd)
    stick = [(m.group(1), g) for e, g in entries for m in [re.fullmatch(r'\[([^\]]+)\]sticker', e)] if m]
    setrefs = [e[4:] for e, g in entries if e.startswith('set:')]
    if setrefs:
        m = re.search(r'_promo_(\w+)$', nm)
        if m: souvenirs.append((d, m.group(1), setrefs[0], event))
    elif stick and len(stick) == len(entries):
        capsules.append((d, nm, stick, event))
    elif not stick and not event:
        weapon_cases.append(d)

# sticker weights: random capsule, real grade odds inside it
ODDS = {'rare': 80.0, 'mythical': 16.0, 'legendary': 3.2, 'ancient': 0.64}
groups = collections.defaultdict(list)   # capsule group -> capsules
for d, nm, stick, event in capsules:
    g = ('sig', event) if nm.startswith('crate_signature_pack_') else ('cap', d)
    groups[g].append(stick)
weights = collections.defaultdict(float)
missing = set()
for g, caps in groups.items():
    for stick in caps:
        capw = 1.0 / len(caps)
        bygrade = collections.defaultdict(list)
        for name, grade in stick:
            kit = sticker_id.get(name)
            if not kit: missing.add(name); continue
            grade = grade if grade in ODDS else (sticker_rarity.get(kit) if sticker_rarity.get(kit) in ODDS else 'rare')
            bygrade[grade].append(kit)
        total = sum(ODDS[gr] for gr in bygrade)
        for gr, kits in bygrade.items():
            for kit in kits:
                weights[kit] += capw * ODDS[gr] / total / len(kits)

# maps
SET_MAP = {'set_dust': 'de_dust', 'set_aztec': 'de_aztec', 'set_vertigo': 'de_vertigo', 'set_inferno': 'de_inferno',
           'set_militia': 'cs_militia', 'set_nuke': 'de_nuke', 'set_office': 'cs_office', 'set_assault': 'cs_assault',
           'set_dust_2': 'de_dust2', 'set_train': 'de_train', 'set_mirage': 'de_mirage', 'set_italy': 'cs_italy',
           'set_lake': 'de_lake', 'set_safehouse': 'de_safehouse', 'set_bank': 'de_bank', 'set_overpass': 'de_overpass',
           'set_cobblestone': 'de_cbble', 'set_baggage': 'ar_baggage', 'set_cache': 'de_cache'}
maps = collections.OrderedDict()
for s, m in SET_MAP.items():
    if s in sets: maps[m] = {'collection': s, 'souvenirs': []}
for d, m, s, event in souvenirs:
    maps.setdefault(m, {'collection': s, 'souvenirs': []})['souvenirs'].append(d)

def q(s): return '"%s"' % s
L = []
w = L.append
w('// csgo_gc server inventory (config.txt "inventory_mode" "1") - made by tools/gen_server_inventory2015.py from the')
w('// CS:GO 2015 items_game.txt. Edit by hand if you want: numbers in "" , // starts a comment.')
w('"server_inventory"')
w('{')
w('\t// one file per player: <players_folder>/<steam id 64>.txt (relative to the server folder)')
w('\t"players_folder"\t\t"csgo_gc/players"')
w('\t// most items a player can have; a full inventory gets no drops (more items = the game lags on every StatTrak kill)')
w('\t"max_items"\t\t\t"1000"')
w('\t// 1 = ESC -> Inventory also works while alive and in competitive (the 2015 game normally blocks it)')
w('\t"inventory_in_game"\t"1"')
w('')
w('\t// every player always has these: never used up, can not be deleted, can not be traded')
w('\t"permanent"')
w('\t{')
for k in keys + ['1200']:
    w('\t\t%s\t\t%s' % (q(k), q(info[k].get('name') if k != '1200' else 'Name Tag')))
w('\t}')
w('')
w('\t// end of the match (the game says who gets drops; nobody listed = every player of the server)')
w('\t"match_end"')
w('\t{')
w('\t\t"every_player"')
w('\t\t{')
w('\t\t\t"cases"\t\t"2"\t\t// random cases from "cases"')
w('\t\t\t"stickers"\t"2"\t\t// random stickers from "stickers"')
w('\t\t}')
w('\t\t"random_players"')
w('\t\t{')
w('\t\t\t"players"\t\t\t"1"\t\t// how many random players get map items')
w('\t\t\t"items"\t\t\t\t"1"\t\t// map items each of them gets')
w('\t\t\t"souvenir_chance"\t"50"\t// percent: souvenir package of the map instead of a collection skin (Cannot Be Traded)')
w('\t\t}')
w('\t}')
w('')
w('\t// def index + weight (bigger = drops more often)')
w('\t"cases"')
w('\t{')
for d in weapon_cases:
    w('\t\t%s\t\t"1"\t\t// %s' % (q(d), info[d].get('name')))
w('\t}')
w('')
w('\t// sticker kit id + weight (like opening a random sticker capsule)')
w('\t"stickers"')
w('\t{')
for kit in sorted(weights):
    name = next((n for n, i in sticker_id.items() if i == kit), '')
    w('\t\t%s\t\t%s\t\t// %s' % (q(kit), q('%.6f' % weights[kit]), name))
w('\t}')
w('')
w('\t// map -> its collection (skin grade odds = config.txt rarity weights) + its souvenir packages (def index + weight).')
w('\t// A map that is not here uses "default" if you add one; without "default" those maps give no map items.')
w('\t"maps"')
w('\t{')
for m, e in maps.items():
    w('\t\t%s' % q(m))
    w('\t\t{')
    w('\t\t\t"collection"\t%s' % q(e['collection']))
    if e['souvenirs']:
        w('\t\t\t"souvenirs"')
        w('\t\t\t{')
        for d in e['souvenirs']:
            w('\t\t\t\t%s\t"1"\t\t// %s' % (q(d), info[d].get('name')))
        w('\t\t\t}')
    w('\t\t}')
w('\t}')
w('}')
open(OUT, 'w', encoding='utf-8', newline='\n').write('\n'.join(L) + '\n')
print('keys', len(keys), '| cases', len(weapon_cases), '| capsules', len(capsules), '| stickers', len(weights),
      '| maps', len(maps), 'with souvenirs', sum(1 for e in maps.values() if e['souvenirs']), '| souvenir packages', len(souvenirs),
      '| unknown sticker names', len(missing))

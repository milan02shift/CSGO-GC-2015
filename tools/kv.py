# minimal Valve KeyValues parser -> list of (key, value|list) pairs (keeps duplicates/order)
import re
_tok = re.compile(r'"((?:[^"\\]|\\.)*)"|([{}])|(//[^\n]*)|([^\s"{}]+)')

def parse(text):
    stack = [[]]
    pend = None
    for m in _tok.finditer(text):
        s, br, com, bare = m.groups()
        if com is not None:
            continue
        if br == '{':
            node = []
            stack[-1].append((pend, node)); stack.append(node); pend = None
        elif br == '}':
            if len(stack) > 1: stack.pop()
            pend = None
        else:
            v = s if s is not None else bare
            if v.startswith('[$') and pend is None and stack[-1]:
                continue  # conditional tag like [$WIN32] after a value
            if pend is None:
                pend = v
            else:
                stack[-1].append((pend, v)); pend = None
    return stack[0]

def get(node, key, default=None):
    if not isinstance(node, list): return default
    for k, v in node:
        if k is not None and k.lower() == key.lower(): return v
    return default

def load(path):
    raw = open(path, 'rb').read()
    for enc in ('utf-8-sig', 'utf-16', 'latin-1'):
        try: return parse(raw.decode(enc))
        except UnicodeDecodeError: pass

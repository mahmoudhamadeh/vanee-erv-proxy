import re
TOK = re.compile(r'\s*(?:(\()|(\))|("(?:[^"\\]|\\.)*")|([^\s()"]+))')
class Sym(str): pass
def parse(text):
    pos = 0; stack = [[]]
    while True:
        m = TOK.match(text, pos)
        if not m or m.end() == pos: break
        pos = m.end()
        if m.group(1): stack.append([])
        elif m.group(2):
            l = stack.pop(); stack[-1].append(l)
        elif m.group(3): stack[-1].append(m.group(3)[1:-1].replace('\\"','"').replace('\\\\','\\'))
        else: stack[-1].append(Sym(m.group(4)))
    return stack[0]
def dump(x, ind=0):
    if isinstance(x, list):
        if not x: return '()'
        simple = all(not isinstance(e, list) for e in x)
        if simple:
            return '(' + ' '.join(dump(e) for e in x) + ')'
        s = '('
        first = True
        for e in x:
            if isinstance(e, list):
                s += '\n' + '  '*(ind+1) + dump(e, ind+1)
            else:
                s += ('' if first else ' ') + dump(e)
            first = False
        return s + ')'
    if isinstance(x, Sym): return str(x)
    if isinstance(x, (int,)): return str(x)
    if isinstance(x, float): return ('%.4f' % x).rstrip('0').rstrip('.') if x != int(x) else str(int(x))
    return '"' + str(x).replace('\\','\\\\').replace('"','\\"') + '"'
def find(lst, key):
    return [e for e in lst if isinstance(e, list) and e and e[0] == key]

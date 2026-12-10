# Confere se todo texto do app tem traducao:  python testes\idioma.py
import re, os, sys
raiz = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src')
ler = lambda f: open(os.path.join(raiz, f), encoding='utf-8').read()
idi = ler('idioma.h'); ui, ps = idi.split('TEXTOS_PS[]')[:2]
par = re.compile(r'\{ "((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)" \}')
tab = dict(par.findall(ui)); tabps = [(a.replace('\\"', '"'), b) for a, b in par.findall(ps)]
ruim = 0
for f in sorted(os.listdir(raiz)):
    if f in ('idioma.h', 'scripts.h'): continue
    for n, l in enumerate(ler(f).split('\n'), 1):
        if l.lstrip().startswith('//'): continue
        sem = re.sub(r'\s//(?=[^"]*$).*', '', l)
        for m in re.finditer(r'TRW?\((?:I_\w+\s+)?L?"((?:[^"\\]|\\.)*)"\)', sem):
            k = m.group(1)
            if k not in tab and k.lstrip(' ') not in tab: print(f'{f}:{n} sem traducao: {k}'); ruim += 1
        # texto com cara de portugues que ficou fora do TR()
        resto = re.sub(r'TRW?\((?:I_\w+\s+)?L?"(?:[^"\\]|\\.)*"\)', '', sem)
        for k in re.findall(r'"((?:[^"\\]|\\.)*)"', resto):
            if re.search(r'[à-üÀ-Ü]|\b(de|do|da|para|perfil|senha|abrir|erro|nao|clique|fechar)\b', k, re.I) and not re.match(r'perfil\.$|^Português$|^Automático$', k): print(f'{f}:{n} fora do TR: {k}')
s = ler('scripts.h')
for a, b in tabps:
    if a not in s: print('script mudou, traducao orfa:', a); ruim += 1
    s = s.replace(a, b)
for n, l in enumerate(s.split('\n'), 1):
    for k in re.findall(r"(?:Say|throw) ('[^']*'|\"[^\"]*)", l):
        if re.search(r'\b(nao|de|da|para|sua|perfil|conta|ja|configurac\w*|erro|aviso|versao)\b', k, re.I): print(f'scripts.h:{n} ainda em portugues: {k}'); ruim += 1
print(len(tab), 'textos +', len(tabps), 'mensagens do log;', ruim, 'problemas'); sys.exit(ruim > 0)

"""Az androidos indító fordítói sablonjai (a PC-s launcher a sajátját maga írja): lang_template.txt az indító szövegeiből (a Java
forrásokban lévő, a lang/hu.txt-ben fordított szövegek), lang_template_game.txt a port játékbeli üzeneteiből (src/launcher.c game_messages).
Használat: lang_templates.py <kimeneti mappa>"""
import glob
import os
import re
import sys

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
out = sys.argv[1]


def write(name, kind, keys, extra=''):
    with open(os.path.join(out, name), 'w', encoding='utf-8', newline='\r\n') as f:
        f.write('# texts: %s\n# Write the translations after the arrows, save it as UTF-8, name it after the language (de-%s.txt, fr-%s.txt ...)\n'
                '# and load it with the launcher\'s button. A line without a translation stays English.\n%slanguage => \n\n' % (kind, kind, kind, extra))
        for k in dict.fromkeys(keys):
            f.write(k + ' => \n')


translated = [l.split('=>')[0].strip() for l in open(os.path.join(R, 'lang', 'hu.txt'), encoding='utf-8') if '=>' in l and l[0] != '#']
src = ''.join(open(f, encoding='utf-8').read() for f in glob.glob(os.path.join(R, 'android/app/java/org/**/*.java'), recursive=True))
used = [s for s in re.findall(r'"((?:[^"\\]|\\.)*)"', src) if s in translated]
write('lang_template.txt', 'launcher', used)
c = open(os.path.join(R, 'src', 'launcher.c'), encoding='utf-8').read()
game = re.findall(r'"([^"]+)"', c[c.index('game_messages[] = {'):].split('};')[0])
write('lang_template_game.txt', 'game', game, '# The game\'s own menus are pictures in the original data: they cannot be translated here. These are the texts the port writes.\n')

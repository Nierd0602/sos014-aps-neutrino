#!/usr/bin/env python3
"""extract_csv.py - достаёт CSV из журнала терминала платы (PuTTY и т. п.).
Использование: python3 extract_csv.py <журнал.log> [каталог_вывода]
Ищет блоки между строками '=== BEGIN <имя>' и '=== END <имя>', убирает символы CR и управляющие
последовательности терминала, сохраняет каждый блок в файл <имя> (при повторе имени добавляет _2, _3, ...).
Остальной журнал не изменяется: исходный файл журнала нужно сохранить как есть (сырые данные)."""
import os, re, sys

ANSI = re.compile(r'\x1b\[[0-9;?]*[A-Za-z]')

def main():
    src = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) > 2 else '.'
    os.makedirs(out, exist_ok=True)
    text = open(src, 'rb').read().decode('utf-8', errors='replace')
    text = ANSI.sub('', text).replace('\r', '')
    cur, buf, n = None, [], 0
    for line in text.split('\n'):
        s = line.strip()
        if s.startswith('=== BEGIN '):
            cur, buf = s[len('=== BEGIN '):].strip(), []
        elif s.startswith('=== END ') and cur is not None:
            name, k = cur, 1
            while os.path.exists(os.path.join(out, name)):
                k += 1
                base, ext = os.path.splitext(cur)
                name = '%s_%d%s' % (base, k, ext)
            with open(os.path.join(out, name), 'w', encoding='utf-8') as f:
                f.write('\n'.join(buf) + ('\n' if buf else ''))
            print('записан %s (%d строк)' % (name, len(buf)))
            cur, n = None, n + 1
        elif cur is not None and s:
            buf.append(s)
    if n == 0:
        print('блоки === BEGIN ... === END не найдены')

if __name__ == '__main__':
    main()

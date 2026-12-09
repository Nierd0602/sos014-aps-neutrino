#!/usr/bin/env python3
"""analyze_trace.py - разбор трассы critobs (CRITOBS_TRACE) по эпизодам банкротства.
Использование: python3 analyze_trace.py trace_E5.csv [deadline_us] [period_ms]
Трасса: строки '#run mode=... period_ms=... deadline_us=... count=...', затем 'слот,задержка_мкс,критическое_время_мс,банкрот_сейчас'.
Для каждого запуска печатает: выполнено слотов, пропущено, число эпизодов банкротства (серии подряд идущих замеров с признаком),
медианную длину эпизода и медианное время возврата к выполнению в срок (от начала эпизода до первого выполненного в срок слота без признака банкротства)."""
import sys, statistics as st

def load(path):
    runs, cur = [], None
    for line in open(path, encoding='utf-8'):
        line = line.strip()
        if line.startswith('#run'):
            d = dict(kv.split('=') for kv in line.split()[1:])
            cur = {'hdr': d, 'rows': []}
            runs.append(cur)
        elif line and cur is not None:
            k, l, c, b = line.split(',')
            cur['rows'].append((int(k), float(l), float(c), int(b)))
    return runs

def main():
    path = sys.argv[1]
    dl = float(sys.argv[2]) if len(sys.argv) > 2 else None
    pm = float(sys.argv[3]) if len(sys.argv) > 3 else None
    for n, r in enumerate(load(path), 1):
        h = r['hdr']; rows = r['rows']
        d = dl if dl is not None else float(h['deadline_us'])
        p = pm if pm is not None else float(h['period_ms'])
        count = int(h['count'])
        skipped = count - len(rows)
        episodes, rec = [], []
        i = 0
        while i < len(rows):
            if rows[i][3]:
                j = i
                while j + 1 < len(rows) and rows[j + 1][3]:
                    j += 1
                episodes.append((rows[j][0] - rows[i][0] + 1) * p)
                t0 = rows[i][0]
                for q in range(j + 1, len(rows)):
                    if rows[q][3] == 0 and rows[q][1] <= d:
                        rec.append((rows[q][0] - t0) * p)
                        break
                i = j + 1
            else:
                i += 1
        med = lambda x: ('%.0f' % st.median(x)) if x else '-'
        print('запуск %d %s: выполнено %d, пропущено %d, эпизодов банкротства %d, длина эпизода (мс, мед.) %s, возврат в срок (мс, мед.) %s'
              % (n, h['mode'], len(rows), skipped, len(episodes), med(episodes), med(rec)))

if __name__ == '__main__':
    main()

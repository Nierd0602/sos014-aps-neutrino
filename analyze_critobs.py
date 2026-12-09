#!/usr/bin/env python3
"""Обработка результатов critobs / run_series.sh (черновик).

Вход: один или несколько файлов res_*.csv со столбцами
  метка, запуск, режим, period_ms, deadline_us, count, prio, work_us, ok, p50_us, p95_us, p99_us, max_us
  [, partition_id, max_crit_ms, bankrupt_now_seen, was_bankrupt]   (последние четыре есть у critobs редакции 2)
  [, was_bankrupt_at_start, skipped_slots]                          (ещё два есть у critobs редакции 3)
Для каждой пары (метка, режим): число запусков, доля успешных циклов по запускам (медиана, IQR, мин, макс, CV),
сводный доверительный интервал Уилсона (по сумме циклов, только иллюстрация: циклы внутри запуска зависимы),
медианы p50/p95/p99/max задержки по запускам. Для каждой метки с режимами normal и critical:
разность медиан доли успеха (critical минус normal) в процентных пунктах и bootstrap 95 % интервал разности
по запускам (запуски считаются независимыми сериями), проверка критерия «разность не менее 10 п.п.».
Только стандартная библиотека Python 3.
"""
import csv, math, random, statistics, sys
from collections import defaultdict

def wilson(k, n, z=1.96):
    if n == 0:
        return (float('nan'), float('nan'))
    p = k / n
    d = 1 + z * z / n
    c = (p + z * z / (2 * n)) / d
    h = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / d
    return (c - h, c + h)

def quart(xs):
    if len(xs) < 2:
        return (xs[0], xs[0]) if xs else (float('nan'), float('nan'))
    q = statistics.quantiles(xs, n=4, method='inclusive')
    return (q[0], q[2])

def boot_diff(a, b, iters=10000, seed=1):
    rnd = random.Random(seed)
    ds = []
    for _ in range(iters):
        ra = [rnd.choice(a) for _ in a]
        rb = [rnd.choice(b) for _ in b]
        ds.append(statistics.median(rb) - statistics.median(ra))
    ds.sort()
    return ds[int(0.025 * iters)], ds[int(0.975 * iters)]

def main(paths):
    rows = []
    for p in paths:
        with open(p, newline='', encoding='utf-8') as f:
            for r in csv.reader(f):
                if len(r) < 13 or not r[1].strip().isdigit():
                    continue
                d = dict(label=r[0], run=int(r[1]), mode=r[2], period=float(r[3]), deadline=float(r[4]),
                         count=int(r[5]), ok=int(r[8]), p50=float(r[9]), p95=float(r[10]),
                         p99=float(r[11]), mx=float(r[12]), crit=None, bnow=None, was=None, part=None, ws=None, sk=None,
                         early=None, zerol=None, busy=None)
                if len(r) >= 17:
                    d['part'] = int(r[13]); d['crit'] = float(r[14])
                    d['bnow'] = int(r[15]); d['was'] = int(r[16])
                if len(r) >= 19:
                    d['ws'] = int(r[17]); d['sk'] = int(r[18])
                if len(r) >= 22:
                    d['early'] = int(r[19]); d['zerol'] = int(r[20]); d['busy'] = float(r[21])
                rows.append(d)
    groups = defaultdict(list)
    for r in rows:
        groups[(r['label'], r['mode'])].append(r)
    print('| метка | режим | запусков | успех, медиана % | IQR, п.п. | мин–макс % | CV % | Уилсон 95 % (сводно) | p95 мкс (мед.) | p99 мкс (мед.) | max мкс (мед.) |')
    print('|---|---|---|---|---|---|---|---|---|---|---|')
    succ = {}
    for (label, mode), rs in sorted(groups.items()):
        s = [100.0 * r['ok'] / r['count'] for r in rs]
        succ[(label, mode)] = s
        q1, q3 = quart(s)
        mean = statistics.mean(s)
        cv = (statistics.pstdev(s) / mean * 100) if mean > 0 and len(s) > 1 else float('nan')
        k = sum(r['ok'] for r in rs); n = sum(r['count'] for r in rs)
        lo, hi = wilson(k, n)
        print('| %s | %s | %d | %.2f | %.2f | %.2f–%.2f | %.1f | %.2f–%.2f | %.0f | %.0f | %.0f |' % (
            label, mode, len(rs), statistics.median(s), q3 - q1, min(s), max(s), cv, 100 * lo, 100 * hi,
            statistics.median([r['p95'] for r in rs]), statistics.median([r['p99'] for r in rs]),
            statistics.median([r['mx'] for r in rs])))
    print()
    if any(r['crit'] is not None for r in rows):
        print('Данные планировщика (SCHED_APS_PARTITION_STATS партиции наблюдателя):')
        print('| метка | режим | запусков | макс. крит. время за окно, мс (мед. по запускам) | запусков с признаком банкротства |')
        print('|---|---|---|---|---|')
        for (label, mode), rs in sorted(groups.items()):
            cs = [r['crit'] for r in rs if r['crit'] is not None]
            if not cs:
                continue
            # банкротство в самом запуске: замечено сейчас, либо флаг WAS появился в ходе запуска (если известен флаг в начале)
            nb = sum(1 for r in rs if r['bnow'] or (r['ws'] is not None and r['was'] and not r['ws']))
            sks = [r['sk'] for r in rs if r['sk'] is not None]
            sk = ('; пропущено слотов (мед.) %d' % statistics.median(sks)) if sks else ''
            print('| %s | %s | %d | %.3f | %d из %d%s |' % (label, mode, len(rs), statistics.median(cs), nb, len(cs), sk))
        print()
    if any(r.get('busy') is not None for r in rows):
        print('Фактическая длительность работы в слоте (busy_us_p50 по запускам; задано work_us):')
        print('| метка | режим | мин. | макс. | запусков вне 170-260 мкс |')
        print('|---|---|---|---|---|')
        for (label, mode), rs in sorted(groups.items()):
            bs = [r['busy'] for r in rs if r.get('busy') is not None]
            if bs:
                out = sum(1 for b in bs if b < 170 or b > 260)
                print('| %s | %s | %.1f | %.1f | %d из %d |' % (label, mode, min(bs), max(bs), out, len(bs)))
        print()
    for label in sorted({l for l, _ in groups}):
        a = succ.get((label, 'normal')); b = succ.get((label, 'critical'))
        if a and b:
            diff = statistics.median(b) - statistics.median(a)
            lo, hi = boot_diff(a, b)
            print('Метка %s: разность медиан доли успеха (critical минус normal) = %.2f п.п.; bootstrap 95 %%: %.2f..%.2f; '
                  'запусков %d и %d; критерий «не менее 10 п.п.»: %s' % (
                      label, diff, lo, hi, len(a), len(b), 'выполнен' if abs(diff) >= 10 else 'не выполнен'))
            if min(len(a), len(b)) < 10:
                print('  Внимание: запусков меньше 10, результат предварительный.')

if __name__ == '__main__':
    if len(sys.argv) < 2:
        print('Использование: analyze_critobs.py res_E.csv [res_D.csv ...]')
        sys.exit(1)
    main(sys.argv[1:])

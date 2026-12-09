#!/usr/bin/env python3
"""stats_series.py - сводка по сериям critobs: медиана, IQR, размах, CV и разность режимов (bootstrap по запускам).
Использование: python3 stats_series.py AB.csv C.csv DE.csv F.csv
Формат строк: метка,запуск,режим,period,deadline,count,prio,work,ok,p50,p95,p99,max,part,crit,bnow,was,ws,skipped[,early,zero,busy]."""
import csv, sys, random, statistics as st

def pct(v, q):
    v = sorted(v); k = (len(v) - 1) * q; f = int(k); c = min(f + 1, len(v) - 1)
    return v[f] + (v[c] - v[f]) * (k - f)

def load(path):
    out = {}
    for r in csv.reader(open(path, encoding='utf-8')):
        if len(r) < 19:
            continue
        if int(r[5]) < 500:      # строки дымовых тестов (count < 500) пропускаются
            continue
        out.setdefault(r[2], []).append(int(r[8]) / int(r[5]) * 100)
    return out

def boot(a, b, n=10000, seed=1):
    rnd = random.Random(seed); d = []
    for _ in range(n):
        ra = [rnd.choice(a) for _ in a]; rb = [rnd.choice(b) for _ in b]
        d.append(st.median(rb) - st.median(ra))
    d.sort(); return d[int(0.025 * n)], d[int(0.975 * n)]

for p in sys.argv[1:]:
    g = load(p)
    print('== %s' % p)
    for m in ('normal', 'critical'):
        v = g.get(m, [])
        if not v:
            continue
        mean = st.mean(v); sd = st.stdev(v) if len(v) > 1 else 0.0
        print('  %-8s n=%d медиана %.1f  IQR %.1f (Q1 %.1f, Q3 %.1f)  мин-макс %.1f-%.1f  CV %.1f%%' %
              (m, len(v), st.median(v), pct(v, .75) - pct(v, .25), pct(v, .25), pct(v, .75), min(v), max(v), (sd / mean * 100) if mean else 0.0))
    if g.get('normal') and g.get('critical'):
        lo, hi = boot(g['normal'], g['critical'])
        print('  разность медиан (critical - normal): %.1f п.п., 95%% bootstrap [%.1f; %.1f]' %
              (st.median(g['critical']) - st.median(g['normal']), lo, hi))

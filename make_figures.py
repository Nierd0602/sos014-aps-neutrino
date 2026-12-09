#!/usr/bin/env python3
"""make_figures.py - рисунки для статьи. Использование: python3 make_figures.py AB.csv C.csv DE.csv F.csv trace_F.csv
Создаёт fig_series.png (доли в срок по запускам) и fig_trace.png (трасса критического запуска серии F, первые 300 слотов)."""
import csv, sys, statistics as st
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt

files = sys.argv[1:5]; trace = sys.argv[5]
labels = ['AB\n(нет конкуренции)', 'C\n(бюджет Test доступен)',
          'DE\n(обычный бюджет исчерпан,\nрезерв 20 мс)', 'F\n(резерв 1 мс,\nбанкротство)']
fig, ax = plt.subplots(figsize=(8.5, 4.6))
for i, f in enumerate(files):
    rows = [r for r in csv.reader(open(f, encoding='utf-8')) if len(r) >= 19 and int(r[5]) >= 500]
    for m, col, off in (('normal', '#c0504d', -0.17), ('critical', '#1f77b4', 0.17)):
        v = [int(r[8]) / int(r[5]) * 100 for r in rows if r[2] == m]
        x = [i + off + (k - (len(v) - 1) / 2) * 0.018 for k in range(len(v))]
        ax.scatter(x, v, s=22, color=col, alpha=0.8, zorder=3,
                   label=('обычный поток' if m == 'normal' else 'критический поток') if i == 0 else None)
        ax.hlines(st.median(v), i + off - 0.12, i + off + 0.12, color='k', lw=1.6, zorder=4)
ax.set_xticks(range(4)); ax.set_xticklabels(labels, fontsize=8.5)
ax.set_ylabel('Доля слотов в срок, %'); ax.set_ylim(-3, 105); ax.grid(axis='y', alpha=0.3); ax.legend(loc='center left', fontsize=9)
pass
plt.tight_layout(); plt.savefig('fig_series.png', dpi=170); plt.close()

runs = []; cur = None
for line in open(trace, encoding='utf-8'):
    line = line.strip()
    if line.startswith('#run'):
        cur = {'mode': line.split()[1].split('=')[1], 'rows': []}; runs.append(cur)
    elif line and cur is not None:
        k, l, c, b = line.split(','); cur['rows'].append((int(k), float(l), float(c), int(b)))
rows = [r for r in [x for x in runs if x['mode'] == 'critical'][2]['rows'] if r[0] < 300]
fig, (a1, a2) = plt.subplots(2, 1, figsize=(8.5, 5.2), sharex=True, gridspec_kw={'height_ratios': [1, 1.2]})
a1.plot([r[0] for r in rows], [r[2] for r in rows], color='#1f77b4', lw=1)
a1.axhline(1.0, color='k', ls='--', lw=0.9); a1.set_ylabel('Критическое время\nза окно, мс', fontsize=9)
for r in rows:
    if r[3] == 1:
        a1.axvspan(r[0] - 0.5, r[0] + 0.5, color='#f4b6b6', alpha=0.6, lw=0)
pass
a2.vlines([r[0] for r in rows], 0, [r[1] / 1000 for r in rows], color='#1f77b4', lw=1.2)
a2.axhline(5, color='k', ls='--', lw=0.9); a2.set_ylabel('Задержка старта слота, мс', fontsize=9)
a2.set_xlabel('Номер слота (период 10 мс)', fontsize=9)
plt.tight_layout(); plt.savefig('fig_trace.png', dpi=170); plt.close()
print('ok')

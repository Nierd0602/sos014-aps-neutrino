/*
 * tickinfo.c (редакция 2) - сведения о таймере для калибровки на плате (SOS-014).
 * Печатает:
 *  - clock_getres(CLOCK_MONOTONIC);
 *  - на QNX: период системного таймера ClockPeriod();
 *  - наблюдаемое разрешение clock_gettime: из 100000 подряд идущих вызовов доля нулевых разностей и
 *    минимальная ненулевая разность (если время обновляется только по тикам, разность будет 0 или около 1 мс);
 *  - на QNX: то же для ClockCycles() (в циклах);
 *  - фактическую длительность 200 вызовов clock_nanosleep(100 мкс): min, p50, max;
 *  - проверку абсолютного сна: 200 раз ожидание до момента now+3 мс по CLOCK_MONOTONIC (TIMER_ABSTIME) и знаковая
 *    разность "время пробуждения минус цель": min, p50, max (отрицательные значения = ранние пробуждения);
 *  - среднюю стоимость вызова clock_gettime.
 * Сборка: ntoarmv7-gcc -Wall -o tickinfo tickinfo.c
 */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <stdint.h>
#ifdef __QNXNTO__
#include <sys/neutrino.h>
#endif

static long long now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000000000LL + t.tv_nsec;
}

static int cmp(const void *a, const void *b)
{
    long long x = *(const long long *)a, y = *(const long long *)b;
    return (x > y) - (x < y);
}

int main(void)
{
    struct timespec res, req;
    long long d[200], t0, t1, prev, cur, dlt, minpos;
    long zero;
    int i, n;

    clock_getres(CLOCK_MONOTONIC, &res);
    printf("clock_getres(CLOCK_MONOTONIC) = %ld нс\n", (long)(res.tv_sec * 1000000000L + res.tv_nsec));
#ifdef __QNXNTO__
    {
        struct _clockperiod cp;
        if (ClockPeriod(CLOCK_REALTIME, NULL, &cp, 0) == 0) {
            printf("ClockPeriod (тик системного таймера) = %lu нс\n", (unsigned long)cp.nsec);
        } else {
            printf("ClockPeriod: вызов не удался\n");
        }
    }
#endif
    /* разрешение clock_gettime */
    n = 100000;
    zero = 0;
    minpos = 0;
    prev = now_ns();
    for (i = 0; i < n; i++) {
        cur = now_ns();
        dlt = cur - prev;
        if (dlt == 0) {
            zero++;
        } else if (dlt > 0 && (minpos == 0 || dlt < minpos)) {
            minpos = dlt;
        }
        prev = cur;
    }
    printf("clock_gettime: из %d подряд идущих вызовов нулевая разность в %ld, минимальная ненулевая разность %lld нс\n",
           n, zero, minpos);
#ifdef __QNXNTO__
    {
        uint64_t c0, c1, cmin = 0;
        long cz = 0;
        c0 = ClockCycles();
        for (i = 0; i < n; i++) {
            c1 = ClockCycles();
            if (c1 == c0) {
                cz++;
            } else if (c1 > c0 && (cmin == 0 || (c1 - c0) < cmin)) {
                cmin = c1 - c0;
            }
            c0 = c1;
        }
        printf("ClockCycles: нулевая разность в %ld из %d, минимальная ненулевая разность %llu циклов\n",
               cz, n, (unsigned long long)cmin);
    }
#endif
    /* относительный сон */
    req.tv_sec = 0;
    req.tv_nsec = 100000;
    for (i = 0; i < 200; i++) {
        t0 = now_ns();
        clock_nanosleep(CLOCK_MONOTONIC, 0, &req, NULL);
        t1 = now_ns();
        d[i] = t1 - t0;
    }
    qsort(d, 200, sizeof d[0], cmp);
    printf("clock_nanosleep(100 мкс), 200 вызовов: min=%.1f p50=%.1f max=%.1f мкс\n",
           d[0] / 1000.0, d[100] / 1000.0, d[199] / 1000.0);
    /* абсолютный сон: знаковая разность */
    {
        long early = 0;
        for (i = 0; i < 200; i++) {
            struct timespec tgt;
            long long target = now_ns() + 3000000LL + (i % 7) * 137000LL; /* разные фазы относительно тика */
            tgt.tv_sec = (time_t)(target / 1000000000LL);
            tgt.tv_nsec = (long)(target % 1000000000LL);
            clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &tgt, NULL);
            d[i] = now_ns() - target;
            if (d[i] < 0) {
                early++;
            }
        }
        qsort(d, 200, sizeof d[0], cmp);
        printf("абсолютный сон (цель now+3 мс..), 200 вызовов, пробуждение минус цель: min=%.1f p50=%.1f max=%.1f мкс; ранних пробуждений: %ld\n",
               d[0] / 1000.0, d[100] / 1000.0, d[199] / 1000.0, early);
    }
    t0 = now_ns();
    for (i = 0; i < 100000; i++) {
        (void)now_ns();
    }
    t1 = now_ns();
    printf("стоимость clock_gettime: %.1f нс на вызов\n", (double)(t1 - t0) / 100000.0);
    return 0;
}

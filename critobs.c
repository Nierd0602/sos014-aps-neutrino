/*
 * critobs.c (редакция 3.5) - программа-наблюдатель для эксперимента SOS-014 [NEU-013].
 * НА QNX НЕ СОБИРАЛАСЬ. Имена структур и полей сверены с sched_aps.h комплекта 17.11; логика SchedCtl по документации QNX 6.6 (SchedCtl),
 * (это не документация нашей версии). Заголовок комплекта:
 * /opt/kpda2021a/target/neutrino/usr/include/sys/sched_aps.h.
 *
 * Периодическая задача: каждые period_ms мс поток просыпается по абсолютному таймеру,
 * фиксируется задержка старта относительно расписания, затем выполняется
 * фиксированная вычислительная работа work_us мкс.
 * Редакция 3: слоты, которые к концу предыдущей работы уже прошли целиком (опоздание не меньше периода),
 * пропускаются и считаются сорванными. Раньше такие слоты выполнялись подряд, и опоздание накапливалось
 * (задержки в секунды в серии D были артефактом накопления, а не временем ожидания процессора).
 * Редакция 3.3: на плате часы CLOCK_MONOTONIC обновляются только по тикам (1 мс): все задержки получались кратными
 * 1 мс (нулевые у критического потока), а цикл работы длился до целого тика вместо заданных микросекунд.
 * Редакция 3.4: привязка ClockCycles к CLOCK_MONOTONIC давала на плате огромное смещение (задержки порядка -1e15 мкс),
 * поэтому абсолютные значения ClockCycles не используются. Время слотов и задержки берутся из CLOCK_MONOTONIC
 * (разрешение = тик, 1 мс). Цикл работы выполняется фиксированным числом итераций, число подбирается калибровкой
 * при старте; фактическая длительность работы контролируется по разности ClockCycles (малые интервалы).
 * Редакция 3.5: калибровка длительности работы устойчива к нагрузке (минимум по многим блокам по ClockCycles).
 * Если задана переменная окружения CRITOBS_TRACE=<файл>, в него дописывается трасса: номер слота,
 * задержка, критическое время за окно, признак банкротства.
 *
 * Режимы normal и critical отличаются ТОЛЬКО вызовом SchedCtl(SCHED_APS_MARK_CRITICAL, ...).
 * После него статус проверяется через SCHED_APS_QUERY_THREAD: в режиме critical должен стоять
 * флаг APS_QCRIT_PERM_CRITICAL, в режиме normal его быть не должно; иначе запуск прерывается.
 * Партиция задаётся при запуске командой:
 *     on -Xaps=Test ./critobs critical 10 2000 1000 20 200
 *
 * После каждой активации (вне измеряемого интервала, одинаково в обоих режимах) читается
 * SCHED_APS_PARTITION_STATS своей партиции: максимум критического времени за окно усреднения
 * и признаки банкротства (SCHED_APS_PSTATS_IS_BANKRUPT_NOW, SCHED_APS_PSTATS_WAS_BANKRUPT).
 * Так состояние партиции в сериях D, E, F, G подтверждается данными самого планировщика.
 *
 * Параметры: <normal|critical> <period_ms> <deadline_us> <count> <prio> <work_us>
 * Пилотные значения (предложены, не являются характеристиками Нейтрино или Orange Pi):
 *     period_ms = 10, deadline_us = 2000, count >= 1000.
 *
 * Проверка логики на Linux без QNX: cc -o critobs_mock critobs.c
 * (используются заглушки SchedCtl; MOCK_CRIT=0 имитирует отказ назначения критичности).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>
#include <time.h>
#include <pthread.h>
#include <sched.h>

#ifdef __QNXNTO__
#include <sys/neutrino.h>
#include <sys/sched_aps.h>
#else
/* ---- заглушки для проверки на Linux (структуры повторяют документацию QNX 6.6) ---- */
#define SCHED_APS_QUERY_PARMS      1
#define SCHED_APS_PARTITION_STATS  2
#define SCHED_APS_MARK_CRITICAL    3
#define SCHED_APS_QUERY_THREAD     4
#define APS_QCRIT_PERM_CRITICAL    0x1
#define APS_QCRIT_RUNNING_CRITICAL 0x2
#define APS_QCRIT_BILL_AS_CRITICAL 0x4
#define SCHED_APS_PSTATS_IS_BANKRUPT_NOW 0x1
#define SCHED_APS_PSTATS_WAS_BANKRUPT    0x2
#define APS_INIT_DATA(p) memset((p), 0, sizeof(*(p)))
#ifndef EOK
#define EOK 0
#endif
typedef struct { int32_t pid; int32_t tid; int32_t reserved1; } sched_aps_mark_crit_parms;
typedef struct { int32_t pid; int32_t tid; int16_t id; int16_t inherited_id; uint32_t crit_state_flags;
                 int32_t reserved1; int32_t reserved2; } sched_aps_query_thread_parms;
typedef struct { uint64_t cycles_per_ms; uint64_t windowsize_cycles; uint64_t windowsize2_cycles;
                 uint64_t windowsize3_cycles; uint32_t scheduling_policy_flags; uint32_t sec_flags;
                 uint32_t bankruptcy_policy; uint16_t num_partitions; uint16_t max_partitions;
                 uint64_t reserved1; uint64_t reserved2; } sched_aps_info;
typedef struct { uint64_t run_time_cycles; uint64_t critical_time_cycles; uint64_t run_time_cycles_w2;
                 uint64_t critical_time_cycles_w2; uint64_t run_time_cycles_w3;
                 uint64_t critical_time_cycles_w3; uint32_t stats_flags; uint32_t reserved1;
                 uint64_t reserved2; uint64_t reserved3; int16_t id; } sched_aps_partition_stats;
static unsigned long long ClockCycles(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000000000ULL + (unsigned long long)t.tv_nsec;
}
static int mock_marked = 0;
static long mock_calls = 0;
static int SchedCtl(int cmd, void *data, int length)
{
    (void)length;
    if (cmd == SCHED_APS_MARK_CRITICAL) {
        const char *e = getenv("MOCK_CRIT");
        if (e && e[0] == '0') { errno = EPERM; return -1; }
        mock_marked = 1;
        return EOK;
    }
    if (cmd == SCHED_APS_QUERY_THREAD) {
        sched_aps_query_thread_parms *q = data;
        q->id = 1; q->inherited_id = 1;
        q->crit_state_flags = mock_marked ? APS_QCRIT_PERM_CRITICAL : 0;
        return EOK;
    }
    if (cmd == SCHED_APS_QUERY_PARMS) {
        sched_aps_info *p = data;
        p->cycles_per_ms = 1000000;
        p->windowsize_cycles = 100000000ULL;
        return EOK;
    }
    if (cmd == SCHED_APS_PARTITION_STATS) {
        sched_aps_partition_stats *s = data;
        mock_calls++;
        s->critical_time_cycles = mock_marked ? (uint64_t)(mock_calls % 50) * 100000 : 0;
        s->stats_flags = (mock_marked && mock_calls > 900) ? SCHED_APS_PSTATS_IS_BANKRUPT_NOW : 0;
        return EOK;
    }
    errno = ENOSYS;
    return -1;
}
#endif

#define NS_PER_US 1000LL
#define NS_PER_MS 1000000LL
#define NS_PER_SEC 1000000000LL

static long long ts_to_ns(const struct timespec *t)
{
    return (long long)t->tv_sec * NS_PER_SEC + t->tv_nsec;
}

static void ns_to_ts(long long ns, struct timespec *t)
{
    t->tv_sec = (time_t)(ns / NS_PER_SEC);
    t->tv_nsec = (long)(ns % NS_PER_SEC);
}

static unsigned long long cps = 0;       /* циклов ClockCycles в секунду (только для малых разностей) */
static volatile unsigned long long burn_sink = 1;
static double iters_per_us = 0.0;        /* итераций цикла работы на микросекунду (калибровка) */

static long long mono_raw(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
#ifndef __QNXNTO__
    if (getenv("MOCK_COARSE")) { /* имитация часов, обновляемых раз в 1 мс */
        t.tv_nsec = (t.tv_nsec / 1000000L) * 1000000L;
    }
#endif
    return ts_to_ns(&t);
}

/* Перевод РАЗНОСТИ счётчика циклов в наносекунды (абсолютные значения ClockCycles не используются). */
static long long cyc_to_ns(unsigned long long c)
{
    return (long long)((c / cps) * 1000000000ULL + ((c % cps) * 1000000000ULL) / cps);
}

static long long now_ns(void)
{
    return mono_raw();
}

/* Цикл работы фиксированным числом итераций, не зависит от разрешения часов. */
static void burn(unsigned long long n)
{
    unsigned long long a = burn_sink, i;
    for (i = 0; i < n; i++) {
        a = a * 6364136223846793005ULL + 1442695040888963407ULL;
    }
    burn_sink = a;
}

/* Минимальная длительность блока из blk итераций по разности ClockCycles за samples замеров, нс (0 при ошибке).
   Минимум устойчив к вытеснению и нехватке бюджета: берётся самый быстрый (непрерванный) блок. */
static long long min_block_ns(unsigned long long blk, int samples)
{
    long long best = 0, d;
    unsigned long long c0, c1;
    int i;
    for (i = 0; i < samples; i++) {
        c0 = ClockCycles();
        burn(blk);
        c1 = ClockCycles();
        if (c1 < c0) {
            continue;
        }
        d = cyc_to_ns(c1 - c0);
        if (d > 0 && (best == 0 || d < best)) {
            best = d;
        }
    }
    return best;
}

/* Калибровка числа итераций на микросекунду. Редакция 3.5: калибровка устойчива к нагрузке (минимум по многим блокам);
   в редакции 3.4 цикл измерялся по CLOCK_MONOTONIC за один проход, и под нагрузкой (при исчерпанном бюджете партиции)
   получалось число итераций, различавшееся в разы между запусками (длительность работы от 14 до 266 мкс). */
static void calibrate_burn(void)
{
    unsigned long long blk = 2000;
    long long best;
    if (cps == 0) { /* нет ClockCycles: прежний способ по CLOCK_MONOTONIC */
        unsigned long long n = 20000;
        long long a, b, bst = 0;
        int r;
        for (;;) {
            a = mono_raw();
            burn(n);
            b = mono_raw();
            if (b - a >= 40000000LL) {
                break;
            }
            n *= 2;
        }
        for (r = 0; r < 5; r++) {
            a = mono_raw();
            burn(n);
            b = mono_raw();
            if (bst == 0 || (b - a) < bst) {
                bst = b - a;
            }
        }
        iters_per_us = (double)n / ((double)bst / 1000.0);
        return;
    }
    for (;;) {
        best = min_block_ns(blk, 200);
        if (best >= 40000 || blk > (1ULL << 30)) {
            break;
        }
        blk *= 2;
    }
    best = min_block_ns(blk, 3000);
    if (best <= 0) {
        best = 1;
    }
    iters_per_us = (double)blk / ((double)best / 1000.0);
}

static int cmp_ll(const void *a, const void *b)
{
    long long x = *(const long long *)a;
    long long y = *(const long long *)b;
    return (x > y) - (x < y);
}

/* Назначает вызывающему потоку критический статус. 0 при успехе (EOK), иначе -1. */
static int mark_critical(void)
{
    sched_aps_mark_crit_parms m;
    int rc;
    APS_INIT_DATA(&m);
    m.pid = 0; /* 0 = вызывающий процесс */
    m.tid = 0; /* 0 = вызывающий поток */
    errno = 0;
    rc = SchedCtl(SCHED_APS_MARK_CRITICAL, &m, sizeof(m));
    fprintf(stderr, "SchedCtl(MARK_CRITICAL): rc=%d errno=%d (%s)\n", rc, errno, strerror(errno));
    return rc;
}

/* Читает статус потока. Возвращает 0 при успехе. */
static int query_thread(int *part_id, int *inherited_id, unsigned *flags)
{
    sched_aps_query_thread_parms q;
    int rc;
    APS_INIT_DATA(&q);
    q.pid = 0;
    q.tid = 0;
    errno = 0;
    rc = SchedCtl(SCHED_APS_QUERY_THREAD, &q, sizeof(q));
    if (rc != 0) {
        fprintf(stderr, "SchedCtl(QUERY_THREAD): rc=%d errno=%d (%s)\n", rc, errno, strerror(errno));
        return -1;
    }
    *part_id = q.id;
    *inherited_id = q.inherited_id;
    *flags = (unsigned)q.crit_state_flags;
    return 0;
}

static void usage(const char *prog)
{
    fprintf(stderr,
            "Использование: %s <normal|critical> <period_ms> <deadline_us> <count> <prio> <work_us>\n"
            "Пример (пилот): on -Xaps=Test %s critical 10 2000 1000 20 200\n",
            prog, prog);
}

int main(int argc, char **argv)
{
    int critical, prio, rc, part_id = -1, inh_id = -1;
    unsigned flags = 0;
    long period_ms, deadline_us, count, work_us, k, ok = 0, executed = 0, skipped = 0;
    long long period, t0, *lat, *sorted, *bus, min_signed = 0;
    unsigned long long c0, c1;
    long early = 0, zero_lat = 0;
    double busy_p50 = 0.0, busy_max = 0.0;
    double p50 = 0.0, p95 = 0.0, p99 = 0.0, pmax = 0.0;
    int was_start = 0;
    FILE *trace = NULL;
    double cycles_per_ms = 0.0, max_crit_ms = 0.0;
    int bankrupt_now_seen = 0, was_bankrupt = 0, stats_ok = 1;
    struct sched_param sp;
    sched_aps_info info;

    if (argc != 7) {
        usage(argv[0]);
        return 1;
    }
    if (strcmp(argv[1], "normal") == 0) {
        critical = 0;
    } else if (strcmp(argv[1], "critical") == 0) {
        critical = 1;
    } else {
        usage(argv[0]);
        return 1;
    }
    period_ms = atol(argv[2]);
    deadline_us = atol(argv[3]);
    count = atol(argv[4]);
    prio = atoi(argv[5]);
    work_us = atol(argv[6]);
    if (period_ms <= 0 || deadline_us < 0 || count <= 0 || prio <= 0 || work_us < 0) {
        usage(argv[0]);
        return 1;
    }

    memset(&sp, 0, sizeof sp);
    sp.sched_priority = prio;
    rc = pthread_setschedparam(pthread_self(), SCHED_RR, &sp);
    if (rc != 0) {
        fprintf(stderr, "pthread_setschedparam: %s\n", strerror(rc));
        return 2;
    }

    /* Единственное различие режимов: вызов MARK_CRITICAL. */
    if (critical && mark_critical() != 0) {
        fprintf(stderr, "Критический статус не назначен, запуск прерван\n");
        return 2;
    }

    /* Фактический статус потока. */
    if (query_thread(&part_id, &inh_id, &flags) != 0) {
        fprintf(stderr, "Статус потока не прочитан, запуск прерван\n");
        return 2;
    }
    fprintf(stderr, "Статус потока: партиция id=%d (унаследованная id=%d), crit_state_flags=0x%x"
            " [PERM=%d RUNNING=%d BILL=%d]\n", part_id, inh_id, flags,
            !!(flags & APS_QCRIT_PERM_CRITICAL), !!(flags & APS_QCRIT_RUNNING_CRITICAL),
            !!(flags & APS_QCRIT_BILL_AS_CRITICAL));
    if (critical && !(flags & APS_QCRIT_PERM_CRITICAL)) {
        fprintf(stderr, "SchedCtl вернул успех, но флаг PERM_CRITICAL не установлен: запуск прерван\n");
        return 2;
    }
    if (!critical && (flags & APS_QCRIT_PERM_CRITICAL)) {
        fprintf(stderr, "В режиме normal поток уже критический: запуск прерван\n");
        return 2;
    }
    if (part_id == 0) {
        fprintf(stderr, "ВНИМАНИЕ: поток в партиции System (id 0); для опытов запускать через on -Xaps=Test\n");
    }

    APS_INIT_DATA(&info);
    if (SchedCtl(SCHED_APS_QUERY_PARMS, &info, sizeof(info)) == 0 && info.cycles_per_ms > 0) {
        cycles_per_ms = (double)info.cycles_per_ms;
        cps = (unsigned long long)(cycles_per_ms * 1000.0 + 0.5);
        fprintf(stderr, "Параметры APS: окно усреднения %.1f мс, scheduling_policy_flags=0x%x, sec_flags=0x%x,"
                " bankruptcy_policy=0x%x, cycles_per_ms=%llu\n",
                (double)info.windowsize_cycles / cycles_per_ms, (unsigned)info.scheduling_policy_flags,
                (unsigned)info.sec_flags, (unsigned)info.bankruptcy_policy,
                (unsigned long long)info.cycles_per_ms);
    } else {
        fprintf(stderr, "SCHED_APS_QUERY_PARMS не прочитан: критическое время в мс считаться не будет\n");
        stats_ok = 0;
    }

    lat = calloc((size_t)count, sizeof *lat);
    sorted = calloc((size_t)count, sizeof *sorted);
    bus = calloc((size_t)count, sizeof *bus);
    if (!lat || !sorted || !bus) {
        fprintf(stderr, "Нет памяти\n");
        return 3;
    }
    calibrate_burn();
    fprintf(stderr, "Время слотов: CLOCK_MONOTONIC (разрешение равно периоду тика); работа: %.3f итераций/мкс (калибровка), "
            "фактическая длительность работы измеряется по разности ClockCycles (циклов в секунду %llu)\n",
            iters_per_us, cps);

    /* Состояние WAS_BANKRUPT до начала измерений (флаг хранится «с последнего перезапуска»). */
    if (stats_ok) {
        sched_aps_partition_stats st0;
        APS_INIT_DATA(&st0);
        st0.id = (int16_t)part_id;
        if (SchedCtl(SCHED_APS_PARTITION_STATS, &st0, sizeof(st0)) == 0) {
            was_start = (st0.stats_flags & SCHED_APS_PSTATS_WAS_BANKRUPT) ? 1 : 0;
        }
    }
    {
        const char *trn = getenv("CRITOBS_TRACE");
        if (trn && trn[0]) {
            trace = fopen(trn, "a");
            if (trace) {
                fprintf(trace, "#run mode=%s period_ms=%ld deadline_us=%ld count=%ld\n",
                        argv[1], period_ms, deadline_us, count);
            }
        }
    }

    period = (long long)period_ms * NS_PER_MS;
    t0 = now_ns() + 100 * NS_PER_MS; /* запас до первого срабатывания */

    k = 0;
    while (k < count) {
        struct timespec t;
        long long sched = t0 + (long long)k * period, start, end, l;
        double crit_now = 0.0;
        int bnow = 0;
        ns_to_ts(sched, &t);
        while ((rc = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL)) == EINTR) {
        }
        if (rc != 0) {
            fprintf(stderr, "clock_nanosleep: %s\n", strerror(rc));
            return 4;
        }
        start = now_ns();
        l = start - sched;
        if (executed == 0 || l < min_signed) {
            min_signed = l;
        }
        if (l < 0) {
            early++;
            l = 0;
        }
        if (l == 0) {
            zero_lat++;
        }
        lat[executed++] = l;
        if (l <= (long long)deadline_us * NS_PER_US) {
            ok++;
        }
        c0 = cps ? ClockCycles() : 0;
        burn((unsigned long long)(iters_per_us * (double)work_us));
        c1 = cps ? ClockCycles() : 0;
        bus[executed - 1] = (cps && c1 >= c0) ? cyc_to_ns(c1 - c0) : 0;

        /* Статистика своей партиции (одинаково в обоих режимах, вне измеряемого интервала). */
        if (stats_ok) {
            sched_aps_partition_stats st;
            APS_INIT_DATA(&st);
            st.id = (int16_t)part_id;
            if (SchedCtl(SCHED_APS_PARTITION_STATS, &st, sizeof(st)) == 0) {
                crit_now = (double)st.critical_time_cycles / cycles_per_ms;
                if (crit_now > max_crit_ms) {
                    max_crit_ms = crit_now;
                }
                if (st.stats_flags & SCHED_APS_PSTATS_IS_BANKRUPT_NOW) {
                    bankrupt_now_seen = 1;
                    bnow = 1;
                }
                if (st.stats_flags & SCHED_APS_PSTATS_WAS_BANKRUPT) {
                    was_bankrupt = 1;
                }
            } else {
                fprintf(stderr, "SchedCtl(PARTITION_STATS): errno=%d (%s), чтение статистики отключено\n",
                        errno, strerror(errno));
                stats_ok = 0;
            }
        }
        if (trace) {
            fprintf(trace, "%ld,%.1f,%.3f,%d\n", k, l / 1000.0, crit_now, bnow);
        }

        /* Пропуск слотов, прошедших целиком, пока выполнялась работа и ожидание. */
        end = now_ns();
        k++;
        while (k < count && t0 + (long long)(k + 1) * period <= end) {
            skipped++;
            k++;
        }
    }
    if (trace) {
        fclose(trace);
    }

    memcpy(sorted, lat, (size_t)executed * sizeof *lat);
    qsort(sorted, (size_t)executed, sizeof *sorted, cmp_ll);
    if (executed > 0) {
        qsort(bus, (size_t)executed, sizeof *bus, cmp_ll);
        busy_p50 = bus[executed / 2] / 1000.0;
        busy_max = bus[executed - 1] / 1000.0;
        p50 = sorted[executed / 2] / 1000.0;
        p95 = sorted[(executed * 95) / 100] / 1000.0;
        p99 = sorted[(executed * 99) / 100] / 1000.0;
        pmax = sorted[executed - 1] / 1000.0;
    }

    printf("mode=%s period_ms=%ld deadline_us=%ld count=%ld prio=%d work_us=%ld partition_id=%d\n",
           argv[1], period_ms, deadline_us, count, prio, work_us, part_id);
    printf("on_time=%ld/%ld (%.2f%%) missed=%ld (выполнено %ld, пропущено слотов %ld)\n",
           ok, count, 100.0 * ok / count, count - ok, executed, skipped);
    printf("latency_us (только выполненные) p50=%.1f p95=%.1f p99=%.1f max=%.1f\n", p50, p95, p99, pmax);
    printf("timing_check: min_signed_latency_us=%.1f early_wakeups=%ld zero_latency_after_clip=%ld busy_us_p50=%.1f busy_us_max=%.1f (nominal work_us=%ld)\n",
           min_signed / 1000.0, early, zero_lat, busy_p50, busy_max, work_us);
    printf("partition_stats: stats_ok=%d max_critical_ms_in_window=%.3f bankrupt_now_seen=%d was_bankrupt=%d was_bankrupt_at_start=%d\n",
           stats_ok, max_crit_ms, bankrupt_now_seen, was_bankrupt, was_start);
    /* Столбцы CSV: режим, период, предел, число слотов, приоритет, работа, успехи, p50, p95, p99, max (по выполненным),
       партиция, макс. критическое время за окно (мс), банкротство замечено сейчас, WAS_BANKRUPT в конце,
       WAS_BANKRUPT в начале, пропущено слотов, ранние пробуждения (задержка < 0), слоты с нулевой задержкой
       после обрезки, медиана фактической длительности работы (мкс). */
    printf("CSV,%s,%ld,%ld,%ld,%d,%ld,%ld,%.1f,%.1f,%.1f,%.1f,%d,%.3f,%d,%d,%d,%ld,%ld,%ld,%.1f\n",
           argv[1], period_ms, deadline_us, count, prio, work_us, ok,
           p50, p95, p99, pmax, part_id, max_crit_ms, bankrupt_now_seen, was_bankrupt, was_start, skipped,
           early, zero_lat, busy_p50);

    free(lat);
    free(sorted);
    free(bus);
    return 0;
}

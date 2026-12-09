/*
 * hog.c - самозавершающаяся загрузка процессора (ЧЕРНОВИК, на QNX не проверялась).
 * Использование: hog <seconds> [prio]
 * Занимает один процессор занятым циклом seconds секунд и завершается сама.
 * prio = 0 или не задан: приоритет и политика остаются по умолчанию (как у запустившей оболочки).
 * Партицию задаёт запуск:  on -Xaps=Test ./hog 20 &     или просто  ./hog 20 &  (партиция System).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <sched.h>

static long long now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000000000LL + t.tv_nsec;
}

int main(int argc, char **argv)
{
    long sec;
    int prio = 0;
    long long end;

    if (argc < 2 || argc > 3) {
        fprintf(stderr, "Использование: %s <seconds> [prio]\n", argv[0]);
        return 1;
    }
    sec = atol(argv[1]);
    if (argc == 3) {
        prio = atoi(argv[2]);
    }
    if (sec <= 0 || prio < 0) {
        fprintf(stderr, "Неверные параметры\n");
        return 1;
    }
    if (prio > 0) {
        struct sched_param sp;
        int rc;
        memset(&sp, 0, sizeof sp);
        sp.sched_priority = prio;
        rc = pthread_setschedparam(pthread_self(), SCHED_RR, &sp);
        if (rc != 0) {
            fprintf(stderr, "pthread_setschedparam: %s\n", strerror(rc));
            return 2;
        }
    }
    end = now_ns() + (long long)sec * 1000000000LL;
    while (now_ns() < end) {
        /* занятый цикл */
    }
    return 0;
}

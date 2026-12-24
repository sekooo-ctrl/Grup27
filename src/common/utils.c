/* utils.c - Zaman ölçümü, milisaniyelik bekleme ve thread güvenli loglama */
#include "utils.h"

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>

static struct timespec baslangic;                              /* Programın başladığı an */
static pthread_mutex_t log_kilidi = PTHREAD_MUTEX_INITIALIZER; /* Log satırları karışmasın */

void utils_init(void)
{
    clock_gettime(CLOCK_MONOTONIC, &baslangic);
}

long now_ms(void)
{
    struct timespec simdi;
    clock_gettime(CLOCK_MONOTONIC, &simdi);
    return (simdi.tv_sec - baslangic.tv_sec) * 1000L
         + (simdi.tv_nsec - baslangic.tv_nsec) / 1000000L;
}

void sleep_ms(int ms)
{
    struct timespec sure = { ms / 1000, (long)(ms % 1000) * 1000000L };
    /* Bir sinyal uykuyu bölerse kalan süre kadar uyumaya devam et */
    while (nanosleep(&sure, &sure) == -1 && errno == EINTR) {}
}

void log_event(const char *bicim, ...)
{
    va_list arg;
    va_start(arg, bicim);
    pthread_mutex_lock(&log_kilidi);
    printf("[%6ld ms] ", now_ms());
    vprintf(bicim, arg);
    printf("\n");
    fflush(stdout); /* Çıktı dosyaya yönlendirildiğinde de satırlar hemen yazılsın */
    pthread_mutex_unlock(&log_kilidi);
    va_end(arg);
}

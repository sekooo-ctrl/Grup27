/*
 * metrics.c - Performans ölçüm modülü
 *
 * Her thread'in kendi sayaç kaydı vardır. Kayıtlar tek bir mutex ile
 * korunur; güncellemeler çok kısa sürdüğü için bu kilit ölçümleri
 * belirgin biçimde etkilemez.
 */
#include "metrics.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

/* Bir thread'in sayaçları */
typedef struct {
    char   id[CONFIG_NAME_LEN];
    long   produced;
    long   consumed;
    long   wait_count;    /* tampon dolu/boş diye kaç kez beklendi */
    double wait_total;    /* ms */
    long   block_count;   /* kaç kez kilit beklendi */
    double block_total;   /* ms */
} ThreadMetrics;

static ThreadMetrics  *records = NULL;
static int             record_count = 0;
static long            deadlock_count = 0;
static double          start_ms = 0;
static double          start_cpu_ms = 0;
static pthread_mutex_t metrics_lock = PTHREAD_MUTEX_INITIALIZER;

/* Monoton saatten milisaniye */
double metrics_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

/* Sürecin harcadığı CPU zamanı (kullanıcı + çekirdek), ms */
static double cpu_ms(void)
{
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
    return (r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1000.0
         + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1000.0;
}

void metrics_init(const Config *cfg)
{
    record_count = cfg->thread_count;
    records = calloc((size_t)record_count, sizeof(ThreadMetrics));
    if (!records) {
        perror("metrics: bellek ayrılamadı");
        exit(EXIT_FAILURE);
    }
    for (int i = 0; i < record_count; i++)
        snprintf(records[i].id, CONFIG_NAME_LEN, "%s", cfg->threads[i].id);
    deadlock_count = 0;
    start_ms = metrics_now_ms();
    start_cpu_ms = cpu_ms();
}

/* Kimliğe ("P1", "C2") ait kaydı bulur; yoksa NULL (bilinmeyen kimlik yok sayılır) */
static ThreadMetrics *find_record(const char *id)
{
    for (int i = 0; i < record_count; i++)
        if (strcmp(records[i].id, id) == 0) return &records[i];
    return NULL;
}

void metrics_add_item(const char *thread_id, MetricItem kind)
{
    ThreadMetrics *r = find_record(thread_id);
    if (!r) return;
    pthread_mutex_lock(&metrics_lock);
    if (kind == METRIC_PRODUCED) r->produced++;
    else                         r->consumed++;
    pthread_mutex_unlock(&metrics_lock);
}

void metrics_add_wait(const char *thread_id, double ms)
{
    ThreadMetrics *r = find_record(thread_id);
    if (!r) return;
    pthread_mutex_lock(&metrics_lock);
    r->wait_count++;
    r->wait_total += ms;
    pthread_mutex_unlock(&metrics_lock);
}

void metrics_add_block(const char *thread_id, double ms)
{
    ThreadMetrics *r = find_record(thread_id);
    if (!r) return;
    pthread_mutex_lock(&metrics_lock);
    r->block_count++;
    r->block_total += ms;
    pthread_mutex_unlock(&metrics_lock);
}

void metrics_add_deadlock(void)
{
    pthread_mutex_lock(&metrics_lock);
    deadlock_count++;
    pthread_mutex_unlock(&metrics_lock);
}

/* Bölme sıfıra karşı korumalı ortalama */
static double avg(double total, long count)
{
    return count ? total / count : 0.0;
}

void metrics_report(void)
{
    pthread_mutex_lock(&metrics_lock);

    double elapsed_ms = metrics_now_ms() - start_ms;
    double elapsed_s = elapsed_ms / 1000.0;
    double cpu = cpu_ms() - start_cpu_ms;

    long produced = 0, consumed = 0, waits = 0, blocks = 0;
    double wait_total = 0, block_total = 0;

    printf("\n=============== PERFORMANS ÖLÇÜMLERİ ===============\n");
    printf("%-5s %9s %9s %10s %14s %14s\n", "ID", "Üretilen", "Tüketilen", "Bekleme", "Ort.bekl.(ms)", "Ort.bloke(ms)");
    for (int i = 0; i < record_count; i++) {
        ThreadMetrics *r = &records[i];
        printf("%-5s %9ld %9ld %10ld %14.3f %14.4f\n", r->id, r->produced, r->consumed, r->wait_count,
               avg(r->wait_total, r->wait_count), avg(r->block_total, r->block_count));
        produced += r->produced;
        consumed += r->consumed;
        waits += r->wait_count;
        blocks += r->block_count;
        wait_total += r->wait_total;
        block_total += r->block_total;
    }
    printf("----------------------------------------------------\n");
    printf("Çalışma süresi           : %.2f sn\n", elapsed_s);
    printf("Toplam üretilen          : %ld\n", produced);
    printf("Toplam tüketilen         : %ld\n", consumed);
    printf("Verim                    : %.2f öğe/sn\n", elapsed_s > 0 ? consumed / elapsed_s : 0.0);
    printf("Ortalama bekleme süresi  : %.3f ms (%ld bekleme)\n", avg(wait_total, waits), waits);
    printf("Bekleme oranı            : %%%.1f (thread başına)\n",
           (record_count && elapsed_ms > 0) ? 100.0 * wait_total / record_count / elapsed_ms : 0.0);
    printf("Ortalama bloke süresi    : %.4f ms (%ld kilit alma)\n", avg(block_total, blocks), blocks);
    printf("Kilitlenme sayısı        : %ld (%.2f / dk)\n", deadlock_count,
           elapsed_s > 0 ? deadlock_count * 60.0 / elapsed_s : 0.0);
    printf("CPU kullanımı            : %%%.1f\n", elapsed_ms > 0 ? 100.0 * cpu / elapsed_ms : 0.0);
    printf("====================================================\n");
    fflush(stdout);

    pthread_mutex_unlock(&metrics_lock);
}

void metrics_free(void)
{
    free(records);
    records = NULL;
    record_count = 0;
}

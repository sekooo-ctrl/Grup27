/*
 * main.c - Programın giriş noktası
 *
 * Akış:
 *   argümanı kontrol et -> yapılandırmayı oku -> tamponları, metrikleri ve
 *   kilitlenme izleyicisini başlat -> thread'leri oluştur -> t saniye bekle
 *   -> çalışma bayrağını kapatıp bekleyenleri uyandır -> join, metrik raporu,
 *   temizlik.
 *
 * Kilitlenme deneyinde thread'ler mutex üzerinde kalıcı olarak takılabilir.
 * pthread_join ile körü körüne beklenirse program asılı kalır. Bu yüzden her
 * thread bittiğinde kendi "bitti" bayrağını kaldırır; main en fazla
 * SHUTDOWN_GRACE_MS kadar bekler, takılan thread'leri listeler, metrikleri
 * basar ve çıkar (süreç bitince işletim sistemi kalan thread'leri sonlandırır).
 *
 * Kullanım: ./proje <yapılandırma_dosyası>
 */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

#include "buffer.h"
#include "common/utils.h"
#include "config.h"
#include "consumer.h"
#include "deadlock.h"
#include "metrics.h"
#include "producer.h"
#include "runtime.h"

#define SHUTDOWN_GRACE_MS 2000

atomic_int g_running = 1;

/* Her thread için main'in tuttuğu kayıt */
typedef struct {
    WorkerArgs args;
    pthread_t  tid;
    int        started;
    atomic_int finished;
} Worker;

/* Asıl thread fonksiyonunu çağırıp bittiğini işaretleyen sarmalayıcı */
static void *worker_main(void *p)
{
    Worker *w = p;
    if (w->args.cfg->type == THREAD_PRODUCER)
        producer_thread(&w->args);
    else
        consumer_thread(&w->args);
    atomic_store(&w->finished, 1);
    return NULL;
}

/* Kapatma thread'inin argümanı */
typedef struct {
    Buffer *buffers;
    int     count;
} ShutdownArgs;

/*
 * Tamponları kapatıp bekleyenleri uyandırır. buffer_shutdown tamponun kilidini
 * alır; kilitlenmede o kilit sonsuza kadar tutulabileceği için bu iş ayrı bir
 * thread'de yapılır, main ise beklemeden kapanma süresini saymaya devam eder.
 */
static void *shutdown_buffers(void *p)
{
    ShutdownArgs *s = p;
    for (int i = 0; i < s->count; i++)
        buffer_shutdown(&s->buffers[i]);
    return NULL;
}

/* Henüz bitmemiş thread sayısı */
static int running_workers(const Worker *workers, int n)
{
    int count = 0;
    for (int i = 0; i < n; i++)
        if (workers[i].started && !atomic_load(&workers[i].finished)) count++;
    return count;
}

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "Kullanım: %s <yapılandırma_dosyası>\n", argv[0]);
        return EXIT_FAILURE;
    }

    utils_init(); /* log zaman damgaları buradan başlar */

    Config cfg;
    if (config_load(argv[1], &cfg) != 0) {
        config_free(&cfg);
        return EXIT_FAILURE;
    }
    config_print(&cfg);

    /* Tamponlar */
    Buffer *buffers = calloc((size_t)cfg.buffer_count, sizeof(Buffer));
    Worker *workers = calloc((size_t)cfg.thread_count, sizeof(Worker));
    if (!buffers || !workers) {
        perror("main: bellek ayrılamadı");
        return EXIT_FAILURE;
    }
    for (int i = 0; i < cfg.buffer_count; i++) {
        if (buffer_init(&buffers[i], cfg.buffers[i].name[0], cfg.buffers[i].size) != 0) {
            fprintf(stderr, "[HATA] %s tamponu oluşturulamadı\n", cfg.buffers[i].name);
            return EXIT_FAILURE;
        }
    }

    /* Metrikler ve kilitlenme izleyicisi */
    metrics_init(&cfg);
    dl_init(&cfg);
    dl_monitor_start();

    /* Thread'ler */
    int started = 0;
    for (int i = 0; i < cfg.thread_count; i++) {
        workers[i].args = (WorkerArgs){ .cfg = &cfg.threads[i], .buffers = buffers, .config = &cfg };
        if (pthread_create(&workers[i].tid, NULL, worker_main, &workers[i]) != 0) {
            fprintf(stderr, "[HATA] %s thread'i başlatılamadı\n", cfg.threads[i].id);
            continue;
        }
        workers[i].started = 1;
        started++;
    }
    log_event("[MAIN] %d thread başlatıldı, %d sn çalışılacak", started, cfg.duration_s);

    /* t saniye çalış */
    sleep_ms(cfg.duration_s * 1000);

    /* Düzgün kapatma: bayrağı kapat, tamponlarda bekleyenleri uyandır */
    log_event("[MAIN] Süre doldu, thread'ler durduruluyor");
    atomic_store(&g_running, 0);
    ShutdownArgs shutdown_args = { buffers, cfg.buffer_count };
    pthread_t closer;
    int closer_started = pthread_create(&closer, NULL, shutdown_buffers, &shutdown_args) == 0;
    if (!closer_started)
        shutdown_buffers(&shutdown_args); /* thread açılamazsa doğrudan dene */

    long deadline = now_ms() + SHUTDOWN_GRACE_MS;
    while (running_workers(workers, cfg.thread_count) > 0 && now_ms() < deadline)
        sleep_ms(20);

    dl_monitor_stop();

    int stuck = running_workers(workers, cfg.thread_count);
    if (stuck == 0) {
        if (closer_started) pthread_join(closer, NULL);
        for (int i = 0; i < cfg.thread_count; i++)
            if (workers[i].started) pthread_join(workers[i].tid, NULL);
        log_event("[MAIN] Tüm thread'ler düzgünce sonlandı");
    } else {
        printf("[MAIN] %d thread %d ms içinde sonlanmadı (kilitlenmiş olabilir):", stuck, SHUTDOWN_GRACE_MS);
        for (int i = 0; i < cfg.thread_count; i++)
            if (workers[i].started && !atomic_load(&workers[i].finished)) printf(" %s", cfg.threads[i].id);
        printf("\n");
    }

    metrics_report();

    /* Takılı thread varken kilitleri yok etmek tanımsız davranış; o durumda bellek süreçle birlikte bırakılır */
    if (stuck == 0) {
        for (int i = 0; i < cfg.buffer_count; i++)
            buffer_destroy(&buffers[i]);
        free(buffers);
        free(workers);
        metrics_free();
        config_free(&cfg);
    }
    return EXIT_SUCCESS;
}

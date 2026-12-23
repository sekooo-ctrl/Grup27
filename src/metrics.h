/*
 * metrics.h - Performans ölçüm modülü
 *
 * Ölçülen metrikler (ödev metni Bölüm 2.c):
 *   - Verim: saniyede tüketilen öğe sayısı
 *   - Bekleme süresi: tampon dolu (üretici) / boş (tüketici) olduğu için beklenen süre
 *   - Bloke olma süresi: bir kilidi (mutex) almak için beklenen süre
 *   - Kilitlenme sıklığı: deadlock modülünün bildirdiği kilitlenme sayısı / dakika
 *   - CPU kullanımı (isteğe bağlı): getrusage ile
 *
 * thread_id: thread'in yapılandırmadaki kimliğidir ("P1", "C3").
 * Ekleme fonksiyonları thread güvenlidir.
 *
 * Örnek kullanım (buffer_put içinde):
 *   if (sem_trywait(&b->bos_yer) != 0) {               // sadece gerçekten beklenirse
 *       double t0 = metrics_now_ms();
 *       sem_wait(&b->bos_yer);
 *       metrics_add_wait(thread_id, metrics_now_ms() - t0);  // tampon dolu bekleme
 *   }
 *   double t1 = metrics_now_ms();
 *   pthread_mutex_lock(&b->kilit);
 *   metrics_add_block(thread_id, metrics_now_ms() - t1);     // kilit bekleme
 *   ...
 *   metrics_add_item(thread_id, METRIC_PRODUCED);
 */
#ifndef METRICS_H
#define METRICS_H

#include "config.h"

/* metrics_add_item'a verilen olay türü */
typedef enum {
    METRIC_PRODUCED, /* tampona öğe eklendi */
    METRIC_CONSUMED  /* tampondan öğe alındı */
} MetricItem;

/* Her thread için sayaç açar ve ölçüm süresini başlatır; thread'ler başlamadan çağrılır */
void metrics_init(const Config *cfg);

/*
 * Ölçüm için hassas saat (ms, ondalıklı). Kilit beklemeleri çoğunlukla 1 ms'den
 * kısa olduğu için tam sayı döndüren now_ms() bunlara yetmez.
 */
double metrics_now_ms(void);

/* Üretilen veya tüketilen bir öğeyi sayar */
void metrics_add_item(const char *thread_id, MetricItem kind);

/*
 * Tampon dolu/boş olduğu için beklenen süreyi (ms) ekler ve bekleme sayısını
 * bir artırır. Sadece thread gerçekten beklemeye girdiğinde çağrılır.
 */
void metrics_add_wait(const char *thread_id, double ms);

/* Kilit beklenen süreyi (ms) ekler */
void metrics_add_block(const char *thread_id, double ms);

/* Tespit edilen bir kilitlenmeyi sayar (deadlock modülü çağırır) */
void metrics_add_deadlock(void);

/* Sonuç tablosunu ekrana basar; program sonunda bir kez çağrılır */
void metrics_report(void);

/* Belleği bırakır */
void metrics_free(void);

#endif /* METRICS_H */

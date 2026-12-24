/* buffer.h - Thread'ler arası paylaşılan sınırlı tampon (mutex + 2 semafor) */
#ifndef BUFFER_H
#define BUFFER_H

#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>

typedef struct {
    char ad;                 /* Tampon adı (A, B...) */
    int *veri;               /* Öğe dizisi */
    int kapasite;            /* Maksimum öğe sayısı */
    int bas;                 /* Çıkarılacak öğenin indeksi */
    int son;                 /* Eklenecek konumun indeksi */
    int sayi;                /* Mevcut öğe sayısı */
    pthread_mutex_t kilit;   /* Kritik bölge kilidi */
    sem_t bos_yer;           /* Boş yer sayısı */
    sem_t dolu_yer;          /* Dolu yer sayısı */
    atomic_int kapaniyor;    /* Kapanma bayrağı (thread'ler arası güvenli okuma/yazma) */
} Buffer;

int  buffer_init(Buffer *b, char ad, int kapasite);              /* 0: başarı, -1: hata */
void buffer_destroy(Buffer *b);                                  /* Kaynakları serbest bırakır */
int  buffer_put(Buffer *b, int deger, const char *thread_id);    /* Doluysa bekler; -1: kapanış */
int  buffer_get(Buffer *b, int *deger, const char *thread_id);   /* Boşsa bekler; -1: kapanış */
void buffer_shutdown(Buffer *b);                                 /* Bekleyenleri uyandırır */
int  buffer_is_full(Buffer *b);                                  /* Doluysa 1 */
int  buffer_is_empty(Buffer *b);                                 /* Boşsa 1 */

/* Tamponun kilidini loglayarak ve kilitlenme modülüne bildirerek alır/bırakır (Deney 3) */
void buffer_lock(Buffer *b, const char *thread_id);
void buffer_unlock(Buffer *b, const char *thread_id);

#endif

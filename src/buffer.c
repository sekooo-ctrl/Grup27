/*
 * buffer.c - Sınırlı tampon
 *
 * Klasik üretici-tüketici çözümü:
 *   ekleme : sem_wait(bos_yer)  -> kilit -> diziye yaz -> kilidi bırak -> sem_post(dolu_yer)
 *   çıkarma: sem_wait(dolu_yer) -> kilit -> diziden al -> kilidi bırak -> sem_post(bos_yer)
 * Semaforlar tampon dolu/boşken beklemeyi, mutex ise dizi ve indekslere
 * aynı anda tek thread'in erişmesini (karşılıklı dışlama) sağlar.
 */
#include "buffer.h"

#include <errno.h>
#include <stdlib.h>

#include "common/utils.h"
#include "deadlock.h"
#include "metrics.h"

int buffer_init(Buffer *b, char ad, int kapasite)
{
    if (kapasite <= 0) return -1;
    b->veri = malloc((size_t)kapasite * sizeof(int));
    if (!b->veri) return -1;
    b->ad = ad;
    b->kapasite = kapasite;
    b->bas = b->son = b->sayi = 0;
    atomic_init(&b->kapaniyor, 0);
    pthread_mutex_init(&b->kilit, NULL);
    sem_init(&b->bos_yer, 0, (unsigned)kapasite); /* Başta tüm yerler boş */
    sem_init(&b->dolu_yer, 0, 0);                 /* Başta hiç öğe yok */
    return 0;
}

void buffer_destroy(Buffer *b)
{
    free(b->veri);
    b->veri = NULL;
    pthread_mutex_destroy(&b->kilit);
    sem_destroy(&b->bos_yer);
    sem_destroy(&b->dolu_yer);
}

void buffer_lock(Buffer *b, const char *thread_id)
{
    dl_request(thread_id, b->ad);
    double t0 = metrics_now_ms();
    pthread_mutex_lock(&b->kilit);
    metrics_add_block(thread_id, metrics_now_ms() - t0); /* Kilit için beklenen süre */
    dl_acquire(thread_id, b->ad);
    log_event("%s, %c kilidini aldı", thread_id, b->ad);
}

void buffer_unlock(Buffer *b, const char *thread_id)
{
    log_event("%s, %c kilidini bıraktı", thread_id, b->ad);
    dl_release(thread_id, b->ad);
    pthread_mutex_unlock(&b->kilit);
}

/*
 * Semaforda bekler. Önce beklemeden dener; tampon dolu/boşsa bunu loglar,
 * kilitlenme modülüne bildirir ve bekleme süresini ölçer.
 * Kapanış başladıysa sıradaki bekleyen de uyansın diye semaforu geri verir ve -1 döner.
 */
static int semafor_bekle(Buffer *b, sem_t *s, const char *thread_id, DlWaitKind tur)
{
    if (sem_trywait(s) != 0) {
        log_event("%s bekliyor: %c %s", thread_id, b->ad, tur == DL_WAIT_FULL ? "dolu" : "boş");
        dl_wait_buffer(thread_id, b->ad, tur);
        double t0 = metrics_now_ms();
        while (sem_wait(s) == -1 && errno == EINTR) {}
        metrics_add_wait(thread_id, metrics_now_ms() - t0);
        dl_wait_done(thread_id);
    }
    if (atomic_load(&b->kapaniyor)) {
        sem_post(s); /* Zincirleme uyandırma */
        return -1;
    }
    return 0;
}

int buffer_put(Buffer *b, int deger, const char *thread_id)
{
    if (atomic_load(&b->kapaniyor)) return -1;
    if (semafor_bekle(b, &b->bos_yer, thread_id, DL_WAIT_FULL) != 0) return -1;

    buffer_lock(b, thread_id);           /* --- kritik bölge başı --- */
    b->veri[b->son] = deger;
    b->son = (b->son + 1) % b->kapasite; /* Dairesel kuyruk: sona gelince başa dön */
    b->sayi++;
    int sayi = b->sayi;
    buffer_unlock(b, thread_id);         /* --- kritik bölge sonu --- */

    sem_post(&b->dolu_yer);              /* Bekleyen bir tüketiciyi uyandır */
    metrics_add_item(thread_id, METRIC_PRODUCED);
    log_event("%s → %c: %d üretti (%c: %d/%d)", thread_id, b->ad, deger, b->ad, sayi, b->kapasite);
    return 0;
}

int buffer_get(Buffer *b, int *deger, const char *thread_id)
{
    if (atomic_load(&b->kapaniyor)) return -1;
    if (semafor_bekle(b, &b->dolu_yer, thread_id, DL_WAIT_EMPTY) != 0) return -1;

    buffer_lock(b, thread_id);           /* --- kritik bölge başı --- */
    *deger = b->veri[b->bas];            /* Öğe alınır ve tampondan silinir */
    b->bas = (b->bas + 1) % b->kapasite;
    b->sayi--;
    int sayi = b->sayi;
    buffer_unlock(b, thread_id);         /* --- kritik bölge sonu --- */

    sem_post(&b->bos_yer);               /* Bekleyen bir üreticiyi uyandır */
    metrics_add_item(thread_id, METRIC_CONSUMED);
    log_event("%s ← %c: %d tüketti (%c: %d/%d)", thread_id, b->ad, *deger, b->ad, sayi, b->kapasite);
    return 0;
}

void buffer_shutdown(Buffer *b)
{
    /* Kilit alınmaz: kilitlenmede kilit hiç bırakılmayabilir, kapanış yine de ilerlemeli */
    atomic_store(&b->kapaniyor, 1);
    sem_post(&b->bos_yer);  /* Dolu tamponda bekleyen üreticileri uyandır */
    sem_post(&b->dolu_yer); /* Boş tamponda bekleyen tüketicileri uyandır */
}

int buffer_is_full(Buffer *b)
{
    pthread_mutex_lock(&b->kilit);
    int dolu = b->sayi == b->kapasite;
    pthread_mutex_unlock(&b->kilit);
    return dolu;
}

int buffer_is_empty(Buffer *b)
{
    pthread_mutex_lock(&b->kilit);
    int bos = b->sayi == 0;
    pthread_mutex_unlock(&b->kilit);
    return bos;
}

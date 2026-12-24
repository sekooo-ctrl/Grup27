/* consumer.c - Tüketici thread (zincirleme tüketici ve Deney 3 kilit sırası dahil) */
#include "consumer.h"

#include "common/utils.h"

/*
 * Deney 3: iki tamponun kilidini yapılandırmadaki sırayla alır.
 * C1 önce A sonra B, C2 önce B sonra A alırsa ve aradaki beklemede ikisi de ilk
 * kilidini almış olursa, her biri diğerinin tuttuğu kilidi bekler: döngüsel bekleme.
 */
static void iki_kilidi_al(WorkerArgs *args)
{
    const ThreadConfig *c = args->cfg;
    Buffer *ilk = &args->buffers[c->lock_order[0]];
    Buffer *ikinci = &args->buffers[c->lock_order[1]];

    buffer_lock(ilk, c->id);
    sleep_ms(c->interval_ms);  /* Diğer thread'in de ilk kilidini alabilmesi için */
    buffer_lock(ikinci, c->id);
    log_event("%s, %c ve %c kilitlerinin ikisini de aldı", c->id, ilk->ad, ikinci->ad);
    buffer_unlock(ikinci, c->id);
    buffer_unlock(ilk, c->id);
}

void consumer_thread(WorkerArgs *args)
{
    const ThreadConfig *c = args->cfg;
    Buffer *giris = &args->buffers[c->in_buffer];
    Buffer *cikis = c->out_buffer != CONFIG_NO_BUFFER ? &args->buffers[c->out_buffer] : NULL;
    int kilit_sirasi = c->lock_order[0] != CONFIG_NO_BUFFER && c->lock_order[1] != CONFIG_NO_BUFFER;
    int tuketilen = 0;

    if (cikis)
        log_event("[%s] başladı: %c tamponundan tüketip %c tamponuna üretecek, her %d ms",
                  c->id, giris->ad, cikis->ad, c->interval_ms);
    else
        log_event("[%s] başladı: %c tamponundan tüketecek, her %d ms", c->id, giris->ad, c->interval_ms);
    while (app_running()) {
        int deger;
        if (buffer_get(giris, &deger, c->id) != 0) break; /* Kapanış */
        tuketilen++;
        sleep_ms(c->interval_ms);          /* Hesaplama simülasyonu */

        if (kilit_sirasi) iki_kilidi_al(args);

        if (cikis) {
            int islenmis = deger + 1;      /* İşleme: değer 1 artırılıp sonraki tampona aktarılır */
            if (buffer_put(cikis, islenmis, c->id) != 0) break;
        }
    }
    log_event("[%s] sonlandı, %d öğe tüketti", c->id, tuketilen);
}

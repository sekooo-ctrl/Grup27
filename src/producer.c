/* producer.c - Üretici thread */
#include "producer.h"

#include "common/utils.h"

void producer_thread(WorkerArgs *args)
{
    const ThreadConfig *c = args->cfg;
    Buffer *cikis = &args->buffers[c->out_buffer];
    int uretilen = 0;

    log_event("[%s] başladı: %c tamponuna her %d ms'de üretecek", c->id, cikis->ad, c->interval_ms);
    while (app_running()) {
        /* Üretilen değer: thread numarası * 100000 + sıra no (hangi üreticiden geldiği okunabilsin) */
        int deger = (c->index + 1) * 100000 + uretilen + 1;
        if (buffer_put(cikis, deger, c->id) != 0) break; /* Kapanış */
        uretilen++;
        sleep_ms(c->interval_ms);
    }
    log_event("[%s] sonlandı, %d öğe üretti", c->id, uretilen);
}

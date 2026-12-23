/*
 * deadlock.h - Kilitlenme tespit modülü
 * thread_id: yapılandırmadaki kimlik ("P1", "C3"); tampon: Buffer.ad ('A', 'B')
 */
#ifndef DEADLOCK_H
#define DEADLOCK_H

#include "config.h"

typedef enum {
    DL_WAIT_FULL,  /* üretici dolu tamponda bekliyor */
    DL_WAIT_EMPTY  /* tüketici boş tamponda bekliyor */
} DlWaitKind;

/* main.c çağırır */
void dl_init(const Config *cfg);
void dl_monitor_start(void);
void dl_monitor_stop(void);

/* Kilit bildirimleri (buffer.c ve consumer.c çağırır) */
void dl_request(const char *thread_id, char tampon); /* kilidi istemeden önce */
void dl_acquire(const char *thread_id, char tampon); /* kilidi aldıktan sonra */
void dl_release(const char *thread_id, char tampon); /* bırakmadan hemen önce */

/* Semaforda (dolu/boş tampon) beklemeye girerken ve çıkarken */
void dl_wait_buffer(const char *thread_id, char tampon, DlWaitKind tur);
void dl_wait_done(const char *thread_id);

#endif /* DEADLOCK_H */

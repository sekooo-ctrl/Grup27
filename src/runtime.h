/*
 * runtime.h - main.c ile üretici/tüketici thread'leri arasındaki ortak bilgiler
 *
 * main her thread'e bir WorkerArgs verir ve süre dolunca g_running'i 0 yapar.
 * Üretici ve tüketici döngüleri her turda app_running() ile kontrol eder.
 */
#ifndef RUNTIME_H
#define RUNTIME_H

#include <stdatomic.h>

#include "buffer.h"
#include "config.h"

/* Program çalıştığı sürece 1; main, t saniye dolunca 0 yapar */
extern atomic_int g_running;

static inline int app_running(void)
{
    return atomic_load(&g_running);
}

/* pthread_create ile her thread'e verilen argüman */
typedef struct {
    const ThreadConfig *cfg;     /* kimlik, giriş/çıkış tamponu, aralık, kilit sırası */
    Buffer             *buffers; /* tüm tamponlar; indeks = BufferConfig sırası */
    const Config       *config;  /* tüm yapılandırma (tampon adları vb.) */
} WorkerArgs;

#endif /* RUNTIME_H */

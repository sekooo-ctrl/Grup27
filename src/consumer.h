/* consumer.h - Tüketici thread */
#ifndef CONSUMER_H
#define CONSUMER_H

#include "runtime.h"

/*
 * Giriş tamponundan öğe alır ve interval_ms kadar hesaplama yapıyormuş gibi bekler.
 * Çıkış tamponu varsa (B>C3>A) işlediği öğeyi oraya ekler.
 * Kilit sırası verilmişse (C1=A,B) iki kilidi o sırayla alır (Deney 3).
 */
void consumer_thread(WorkerArgs *args);

#endif

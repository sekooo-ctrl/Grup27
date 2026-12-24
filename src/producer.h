/* producer.h - Üretici thread */
#ifndef PRODUCER_H
#define PRODUCER_H

#include "runtime.h"

/* Program çalıştığı sürece her interval_ms'de bir tamsayı üretip çıkış tamponuna ekler */
void producer_thread(WorkerArgs *args);

#endif

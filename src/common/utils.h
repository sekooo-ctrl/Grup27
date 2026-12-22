/*
 * utils.h
 * Projenin tüm modüllerinin kullandığı ortak yardımcı fonksiyonlar:
 * zaman ölçümü, milisaniyelik bekleme ve thread güvenli loglama.
 */
#ifndef UTILS_H
#define UTILS_H

/* Programın başlangıç zamanını kaydeder. main() en başta bir kez çağırır. */
void utils_init(void);

/* Program başladığından bu yana geçen süreyi milisaniye cinsinden döndürür. */
long now_ms(void);

/* Çağıran thread'i verilen milisaniye kadar uyutur. */
void sleep_ms(int ms);

/*
 * printf gibi çalışır; satırın başına "[  12 ms]" zaman damgası ekler.
 * İçeride mutex kullanır, böylece aynı anda yazan thread'lerin
 * satırları birbirine karışmaz.
 */
void log_event(const char *bicim, ...);

#endif /* UTILS_H */

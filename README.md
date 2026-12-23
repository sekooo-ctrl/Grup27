# İşletim Sistemleri Dönem Projesi — Grup 27

Sınırlı tamponlar üzerinde eşzamanlı çalışan üretici ve tüketici thread'leri,
mutex/semafor ile senkronizasyon, kilitlenme tespiti ve performans ölçümü.

**Grup üyeleri:** Ayşe Ayyıldız, Zeynep Yılmaz, Serkan Osman Çakmak

## Derleme ve çalıştırma (Linux)

```bash
make                          # ./proje oluşturulur
./proje configs/ornek.txt     # ödevdeki örnek yapılandırma ile çalıştırır
make deneyler                 # 5 deneyi 60'ar sn çalıştırır, çıktılar ciktilar/ altında
make clean
```

Gerekenler: `gcc`, `make` ve POSIX thread desteği (Ubuntu'da `sudo apt install build-essential`).

## Yapılandırma dosyası

| Satır     | Anlamı                                                   |
|-----------|----------------------------------------------------------|
| `A[22]`   | A tamponunun boyutu 22                                   |
| `t:20`    | Program 20 sn çalışır                                    |
| `P1>A`    | P1 üreticisi A tamponuna üretir                          |
| `A>C1`    | C1 tüketicisi A tamponundan tüketir                      |
| `B>C3>A`  | C3, B'den tüketir ve A'ya üretir (zincirleme tüketici)   |
| `P1:2`    | P1 her 2 ms'de bir çalışır                               |
| `C1=A,B`  | C1 önce A'nın, sonra B'nin kilidini alır (Deney 3)       |
| `// ...`  | Yorum; boş satırlar da atlanır                           |

Kurallar: en az 3 thread, her kimlik bir kez bağlanır, kullanılan tamponlar tanımlı
olmalı ve her thread'in zamanlaması verilmelidir. Hatalı satırlar satır numarasıyla
raporlanır ve program başlatılmaz.

## Dizin yapısı

```
Makefile, README.md
src/
  main.c            program akışı, thread başlatma ve kapatma
  config.c/h        yapılandırma ayrıştırıcısı
  metrics.c/h       verim, bekleme, bloke olma, kilitlenme ölçümü
  runtime.h         main ile thread'lerin ortak bilgileri
  buffer.c/h        sınırlı tampon
  producer.c/h      üretici thread
  consumer.c/h      tüketici thread
  deadlock.c/h      kilitlenme tespiti
  common/utils.c/h  thread güvenli loglama, zaman fonksiyonları
configs/            örnek ve deney yapılandırmaları
ciktilar/           deneylerin terminal çıktıları
docs/REPORT.pdf
```

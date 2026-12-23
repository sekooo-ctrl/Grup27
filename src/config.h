/*
 * config.h - Yapılandırma dosyası ayrıştırıcısı
 *
 * Desteklenen satırlar (ödev metni Bölüm 2.a):
 *   A[22]    A tamponunun boyutu 22
 *   t:20     program 20 saniye çalışır
 *   P1>A     P1 üreticisi A tamponuna üretir
 *   A>C1     C1 tüketicisi A tamponundan tüketir
 *   B>C3>A   C3, B'den tüketir ve A'ya üretir (zincirleme tüketici)
 *   P1:2     P1 her 2 ms'de bir çalışır
 *   //...    yorum; boş satırlar da atlanır
 *
 * Deney 3 için ek satır (TASLAK - Zeynep ile netleştirilecek):
 *   C1=A,B   C1 önce A'nın sonra B'nin kilidini alır (kilit sırası)
 *   C2=B,A   C2 önce B'nin sonra A'nın kilidini alır -> zıt sıra, kilitlenme
 *
 * Bu dosyadaki yapılar tüm modüllerin ortak girdisidir.
 */
#ifndef CONFIG_H
#define CONFIG_H

#define CONFIG_NAME_LEN 16   /* tampon adı / thread kimliği için en fazla karakter */
#define CONFIG_NO_BUFFER (-1) /* giriş/çıkış tamponu yoksa kullanılan indeks */

/* Thread türü: kimlik P ile başlıyorsa üretici, C ile başlıyorsa tüketici */
typedef enum {
    THREAD_PRODUCER,
    THREAD_CONSUMER
} ThreadType;

/* Tek bir paylaşılan tamponun ayarı */
typedef struct {
    char name[CONFIG_NAME_LEN]; /* örn. "A" */
    int  size;                  /* kapasite */
} BufferConfig;

/* Tek bir thread'in ayarı */
typedef struct {
    int        index;                /* threads dizisindeki sırası; deadlock bu numarayı kullanabilir */
    char       id[CONFIG_NAME_LEN];  /* örn. "P1", "C3" */
    ThreadType type;
    int        in_buffer;            /* tükettiği tamponun indeksi (üreticide CONFIG_NO_BUFFER) */
    int        out_buffer;           /* ürettiği tamponun indeksi (yoksa CONFIG_NO_BUFFER) */
    int        interval_ms;          /* üretim aralığı / tüketim süresi (ms) */
    int        lock_order[2];        /* Deney 3: sırayla alınacak iki kilit; yoksa ikisi de CONFIG_NO_BUFFER */
} ThreadConfig;

/* Yapılandırmanın tamamı */
typedef struct {
    BufferConfig *buffers;
    int           buffer_count;
    ThreadConfig *threads;
    int           thread_count;
    int           duration_s;        /* t değeri (sn) */
} Config;

/*
 * Dosyayı okuyup cfg'yi doldurur. Hatalı her satır için satır numarasıyla
 * Türkçe hata mesajı basar; dosyanın tamamını okuduktan sonra doğrulama yapar.
 * Dönüş: 0 başarılı, -1 hata (cfg kullanılmamalı, yine de config_free çağrılabilir).
 */
int config_load(const char *path, Config *cfg);

/* Okunan yapılandırmayı ekrana basar */
void config_print(const Config *cfg);

/* config_load'un ayırdığı belleği bırakır */
void config_free(Config *cfg);

/* Tampon adından indeks bulur; yoksa CONFIG_NO_BUFFER */
int config_find_buffer(const Config *cfg, const char *name);

#endif /* CONFIG_H */

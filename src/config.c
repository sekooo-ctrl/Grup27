/*
 * config.c - Yapılandırma dosyası ayrıştırıcısı
 *
 * Ayrıştırma iki aşamalıdır:
 *   1) Satırlar tek tek okunur. Bağlantı satırlarındaki tampon adları önce
 *      metin olarak saklanır, çünkü bir tampon kullanıldığı satırdan sonra
 *      tanımlanmış olabilir. Biçim hatası olan satır için hata basılır.
 *   2) Dosya bitince adlar indekslere çevrilir ve kurallar doğrulanır:
 *      en az 3 thread, tekrarsız kimlikler, tanımlı tamponlar, her thread'in
 *      zamanlaması ve bağlantısı var.
 * Hatalar ilk hatada durmadan hepsi birden raporlanır; kullanıcı dosyayı
 * tek seferde düzeltebilsin diye.
 */
#include "config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LINE_LEN 256
#define MIN_THREADS 3

/* Ayrıştırma sırasında bir thread hakkında toplanan bilgiler */
typedef struct {
    ThreadConfig cfg;
    char in_name[CONFIG_NAME_LEN];
    char out_name[CONFIG_NAME_LEN];
    char lock_names[2][CONFIG_NAME_LEN];
    int  link_line;     /* bağlantının tanımlandığı satır (0: tanımlanmadı) */
    int  timing_line;   /* zamanlamanın tanımlandığı satır */
    int  lock_line;     /* kilit sırasının tanımlandığı satır */
} ThreadDraft;

/* Ayrıştırıcının durumu */
typedef struct {
    const char   *path;
    int           errors;
    BufferConfig *buffers;
    int           buffer_count, buffer_cap;
    ThreadDraft  *drafts;
    int           draft_count, draft_cap;
    int           duration_s;
    int           duration_line;
} Parser;

/* Satır numaralı Türkçe hata mesajı */
static void line_error(Parser *p, int line, const char *text, const char *reason)
{
    fprintf(stderr, "[HATA] %s:%d: \"%s\" -> %s\n", p->path, line, text, reason);
    p->errors++;
}

/* Satıra bağlı olmayan (doğrulama) hatası */
static void check_error(Parser *p, const char *fmt, const char *a, const char *b)
{
    fprintf(stderr, "[HATA] %s: ", p->path);
    fprintf(stderr, fmt, a, b);
    fputc('\n', stderr);
    p->errors++;
}

/* Satır sonundaki "//" yorumunu siler, baştaki ve sondaki boşlukları kırpar */
static char *trim_line(char *s)
{
    char *comment = strstr(s, "//");
    if (comment) *comment = '\0';
    while (isspace((unsigned char)*s)) s++;
    char *end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) end--;
    *end = '\0';
    return s;
}

/* "P1 > A" gibi boşluklu yazımlara tolerans için tüm boşlukları siler */
static void remove_spaces(char *s)
{
    char *w = s;
    for (char *r = s; *r; r++)
        if (!isspace((unsigned char)*r)) *w++ = *r;
    *w = '\0';
}

/* Pozitif tamsayıya çevirir; geçersizse -1 */
static int parse_positive(const char *s)
{
    if (*s == '\0' || strlen(s) > 7) return -1;
    for (const char *c = s; *c; c++)
        if (!isdigit((unsigned char)*c)) return -1;
    int v = atoi(s);
    return v > 0 ? v : -1;
}

/* P<sayı> veya C<sayı> biçiminde thread kimliği mi? */
static int is_thread_id(const char *s)
{
    if ((s[0] != 'P' && s[0] != 'C') || s[1] == '\0' || strlen(s) >= CONFIG_NAME_LEN) return 0;
    for (const char *c = s + 1; *c; c++)
        if (!isdigit((unsigned char)*c)) return 0;
    return 1;
}

/* Geçerli tampon adı mı? Harfle başlar, harf/rakam/_ içerir, thread kimliği değildir */
static int is_buffer_name(const char *s)
{
    if (!isalpha((unsigned char)s[0]) || strlen(s) >= CONFIG_NAME_LEN) return 0;
    for (const char *c = s; *c; c++)
        if (!isalnum((unsigned char)*c) && *c != '_') return 0;
    return !is_thread_id(s);
}

/* Dinamik diziyi gerekirse iki katına büyütür */
static void *grow(void *arr, int *cap, size_t elem)
{
    int new_cap = *cap ? *cap * 2 : 8;
    void *n = realloc(arr, (size_t)new_cap * elem);
    if (!n) {
        perror("config: bellek ayrılamadı");
        exit(EXIT_FAILURE);
    }
    *cap = new_cap;
    return n;
}

/* Kimliğe göre taslağı bulur, yoksa yenisini açar */
static ThreadDraft *draft_for(Parser *p, const char *id)
{
    for (int i = 0; i < p->draft_count; i++)
        if (strcmp(p->drafts[i].cfg.id, id) == 0) return &p->drafts[i];

    if (p->draft_count == p->draft_cap)
        p->drafts = grow(p->drafts, &p->draft_cap, sizeof(ThreadDraft));
    ThreadDraft *d = &p->drafts[p->draft_count++];
    memset(d, 0, sizeof(*d));
    snprintf(d->cfg.id, CONFIG_NAME_LEN, "%s", id);
    d->cfg.type = (id[0] == 'P') ? THREAD_PRODUCER : THREAD_CONSUMER;
    return d;
}

/* "A[22]" satırı */
static void parse_buffer(Parser *p, char *s, int line, const char *raw)
{
    char *open = strchr(s, '[');
    char *close = strchr(s, ']');
    if (!close || close < open || close[1] != '\0') {
        line_error(p, line, raw, "tampon tanımı A[boyut] biçiminde olmalı");
        return;
    }
    *open = '\0';
    *close = '\0';
    if (!is_buffer_name(s)) { line_error(p, line, raw, "geçersiz tampon adı"); return; }
    int size = parse_positive(open + 1);
    if (size < 0) { line_error(p, line, raw, "tampon boyutu pozitif bir tamsayı olmalı"); return; }

    for (int i = 0; i < p->buffer_count; i++)
        if (strcmp(p->buffers[i].name, s) == 0) {
            line_error(p, line, raw, "bu tampon daha önce tanımlanmış");
            return;
        }

    if (p->buffer_count == p->buffer_cap)
        p->buffers = grow(p->buffers, &p->buffer_cap, sizeof(BufferConfig));
    BufferConfig *b = &p->buffers[p->buffer_count++];
    snprintf(b->name, CONFIG_NAME_LEN, "%s", s);
    b->size = size;
}

/* "t:20" veya "P1:2" satırı */
static void parse_timing(Parser *p, char *s, int line, const char *raw)
{
    char *colon = strchr(s, ':');
    *colon = '\0';
    int value = parse_positive(colon + 1);
    if (value < 0) { line_error(p, line, raw, "değer pozitif bir tamsayı olmalı"); return; }

    if (strcmp(s, "t") == 0) {
        if (p->duration_line) { line_error(p, line, raw, "çalışma süresi (t) birden fazla kez verilmiş"); return; }
        p->duration_line = line;
        p->duration_s = value;
        return;
    }
    if (!is_thread_id(s)) { line_error(p, line, raw, "bilinmeyen anahtar (t, P<no> veya C<no> bekleniyor)"); return; }

    ThreadDraft *d = draft_for(p, s);
    if (d->timing_line) { line_error(p, line, raw, "bu thread'in zamanlaması daha önce verilmiş"); return; }
    d->timing_line = line;
    d->cfg.interval_ms = value;
}

/* "P1>A", "A>C1" veya "B>C3>A" satırı */
static void parse_link(Parser *p, char *s, int line, const char *raw)
{
    char *part[3];
    int count = 0, arrows = 0;
    for (const char *c = s; *c; c++)
        if (*c == '>') arrows++;
    if (arrows > 2) { line_error(p, line, raw, "en fazla iki '>' olabilir (X>C<no>>Y)"); return; }

    for (char *tok = strtok(s, ">"); tok && count < 3; tok = strtok(NULL, ">"))
        part[count++] = tok;
    if (count != arrows + 1) { line_error(p, line, raw, "'>' işaretlerinin arasında boş parça var"); return; }

    ThreadDraft *d;
    if (count == 2 && is_thread_id(part[0]) && part[0][0] == 'P' && is_buffer_name(part[1])) {
        d = draft_for(p, part[0]);                                   /* üretici: P1>A */
        if (d->link_line) { line_error(p, line, raw, "bu kimliğin bağlantısı daha önce tanımlanmış (kimlikler tekrarsız olmalı)"); return; }
        snprintf(d->out_name, CONFIG_NAME_LEN, "%s", part[1]);
    } else if (count >= 2 && is_buffer_name(part[0]) && is_thread_id(part[1]) && part[1][0] == 'C'
               && (count == 2 || is_buffer_name(part[2]))) {
        d = draft_for(p, part[1]);                                   /* tüketici: A>C1 / B>C3>A */
        if (d->link_line) { line_error(p, line, raw, "bu kimliğin bağlantısı daha önce tanımlanmış (kimlikler tekrarsız olmalı)"); return; }
        snprintf(d->in_name, CONFIG_NAME_LEN, "%s", part[0]);
        if (count == 3) snprintf(d->out_name, CONFIG_NAME_LEN, "%s", part[2]);
    } else {
        line_error(p, line, raw, "bağlantı biçimi tanınmadı (P<no>>X, X>C<no> veya X>C<no>>Y bekleniyor)");
        return;
    }
    d->link_line = line;
}

/* Deney 3 için "C1=A,B" satırı (kilit sırası) */
static void parse_lock_order(Parser *p, char *s, int line, const char *raw)
{
    char *eq = strchr(s, '=');
    *eq = '\0';
    char *first = eq + 1;
    char *comma = strchr(first, ',');
    if (!is_thread_id(s) || !comma) { line_error(p, line, raw, "kilit sırası C<no>=X,Y biçiminde olmalı"); return; }
    *comma = '\0';
    char *second = comma + 1;
    if (!is_buffer_name(first) || !is_buffer_name(second) || strcmp(first, second) == 0) {
        line_error(p, line, raw, "kilit sırası iki farklı tampon adı içermeli");
        return;
    }
    ThreadDraft *d = draft_for(p, s);
    if (d->lock_line) { line_error(p, line, raw, "bu thread'in kilit sırası daha önce verilmiş"); return; }
    d->lock_line = line;
    snprintf(d->lock_names[0], CONFIG_NAME_LEN, "%s", first);
    snprintf(d->lock_names[1], CONFIG_NAME_LEN, "%s", second);
}

/* Tampon adını indekse çevirir; ad boşsa CONFIG_NO_BUFFER döner */
static int resolve(Parser *p, const Config *cfg, const char *id, const char *name)
{
    if (name[0] == '\0') return CONFIG_NO_BUFFER;
    int i = config_find_buffer(cfg, name);
    if (i == CONFIG_NO_BUFFER) check_error(p, "%s: '%s' tamponu tanımlanmamış", id, name);
    return i;
}

/* 2. aşama: taslakları Config'e aktarır ve kuralları doğrular */
static void build_and_validate(Parser *p, Config *cfg)
{
    cfg->buffers = p->buffers;
    cfg->buffer_count = p->buffer_count;
    cfg->duration_s = p->duration_s;
    cfg->thread_count = p->draft_count;
    cfg->threads = p->draft_count ? calloc((size_t)p->draft_count, sizeof(ThreadConfig)) : NULL;
    if (p->draft_count && !cfg->threads) {
        perror("config: bellek ayrılamadı");
        exit(EXIT_FAILURE);
    }

    if (!p->duration_line) check_error(p, "çalışma süresi (t:<sn>) %s%s", "tanımlanmamış", "");
    if (p->buffer_count == 0) check_error(p, "hiç tampon %s%s", "tanımlanmamış", "");

    for (int i = 0; i < p->draft_count; i++) {
        ThreadDraft *d = &p->drafts[i];
        ThreadConfig *t = &cfg->threads[i];
        *t = d->cfg;
        t->index = i;
        t->in_buffer = resolve(p, cfg, t->id, d->in_name);
        t->out_buffer = resolve(p, cfg, t->id, d->out_name);
        t->lock_order[0] = resolve(p, cfg, t->id, d->lock_names[0]);
        t->lock_order[1] = resolve(p, cfg, t->id, d->lock_names[1]);

        if (!d->link_line) check_error(p, "%s: bağlantı satırı yok (ör. P1>A, A>C1 veya B>C3>A)%s", t->id, "");
        if (!d->timing_line) check_error(p, "%s: zamanlama satırı yok (ör. %s:10)", t->id, t->id);
    }
    if (p->draft_count < MIN_THREADS) {
        char n[16];
        snprintf(n, sizeof n, "%d", p->draft_count);
        check_error(p, "en az 3 thread tanımlanmalı, bulunan: %s%s", n, "");
    }
}

int config_load(const char *path, Config *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "[HATA] %s açılamadı: ", path);
        perror(NULL);
        return -1;
    }

    Parser p;
    memset(&p, 0, sizeof p);
    p.path = path;

    char buf[LINE_LEN];
    int line = 0;
    while (fgets(buf, sizeof buf, f)) {
        line++;
        char *s = trim_line(buf);
        if (*s == '\0') continue;      /* boş satır veya sadece yorum */
        remove_spaces(s);

        char raw[LINE_LEN];            /* hata mesajında göstermek için bozulmamış kopya */
        snprintf(raw, sizeof raw, "%s", s);

        if (strchr(s, '['))      parse_buffer(&p, s, line, raw);
        else if (strchr(s, '=')) parse_lock_order(&p, s, line, raw);
        else if (strchr(s, '>')) parse_link(&p, s, line, raw);
        else if (strchr(s, ':')) parse_timing(&p, s, line, raw);
        else                     line_error(&p, line, raw, "tanınmayan satır");
    }
    fclose(f);

    build_and_validate(&p, cfg);
    free(p.drafts);

    if (p.errors) {
        fprintf(stderr, "[HATA] %s içinde %d hata bulundu, program başlatılmadı.\n", path, p.errors);
        return -1;
    }
    return 0;
}

int config_find_buffer(const Config *cfg, const char *name)
{
    for (int i = 0; i < cfg->buffer_count; i++)
        if (strcmp(cfg->buffers[i].name, name) == 0) return i;
    return CONFIG_NO_BUFFER;
}

/* İndeksin tampon adını, yoksa "-" döndürür */
static const char *buffer_name(const Config *cfg, int i)
{
    return i == CONFIG_NO_BUFFER ? "-" : cfg->buffers[i].name;
}

void config_print(const Config *cfg)
{
    printf("=== Yapılandırma ===\n");
    printf("Çalışma süresi : %d sn\n", cfg->duration_s);
    printf("Tamponlar      :");
    for (int i = 0; i < cfg->buffer_count; i++)
        printf(" %s[%d]", cfg->buffers[i].name, cfg->buffers[i].size);
    printf("\n");
    for (int i = 0; i < cfg->thread_count; i++) {
        const ThreadConfig *t = &cfg->threads[i];
        printf("  %-4s %-8s giriş:%-2s çıkış:%-2s her %d ms",
               t->id, t->type == THREAD_PRODUCER ? "üretici" : "tüketici",
               buffer_name(cfg, t->in_buffer), buffer_name(cfg, t->out_buffer), t->interval_ms);
        if (t->lock_order[0] != CONFIG_NO_BUFFER)
            printf("  kilit sırası: %s -> %s", buffer_name(cfg, t->lock_order[0]), buffer_name(cfg, t->lock_order[1]));
        printf("\n");
    }
    printf("====================\n");
}

void config_free(Config *cfg)
{
    free(cfg->buffers);
    free(cfg->threads);
    memset(cfg, 0, sizeof(*cfg));
}

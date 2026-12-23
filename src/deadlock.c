/*
 * deadlock.c - Kilitlenme tespiti
 *
 * Diğer modüller her kilit ve bekleme olayını bildirir; bir izleyici thread
 * bu tabloyu düzenli tarar. Kilitlenme kuralı: bloke thread kümesindeki her
 * üyeyi uyandırabilecek herkes de aynı kümedeyse, küme artık ilerleyemez.
 */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/utils.h"
#include "deadlock.h"
#include "metrics.h"

#define MAX_T 128
#define MAX_R 26          /* tampon adları 'A'..'Z' */
#define SCAN_MS 200       /* tarama aralığı */
#define MIN_BLOCK_MS 1000 /* anlık beklemeler yanlış alarm vermesin */
#define STUCK_MS 2000     /* "uzun süredir bloke" eşiği */

typedef struct {
    int lock_wait;  /* beklenen kilit, yoksa -1 */
    int sem_wait;   /* beklenen tampon, yoksa -1 */
    DlWaitKind kind;
    long since;     /* beklemenin başladığı an (ms) */
    int warned;     /* uzun bekleme bir kez yazılsın */
    int counted;    /* bu beklemedeki kilit döngüsü sayıldı */
    int grouped;    /* bu beklemedeki tampon grubu sayıldı */
} State;

static const Config *g_cfg;
static State st[MAX_T];
static int owner[MAX_R];     /* kilidi tutan thread, yoksa -1 */
static int contention[MAX_R];
static int max_waiters[MAX_R]; /* aynı anda en çok kaç thread bekledi */
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_t monitor;
static int monitor_started;
static atomic_int active;

static int find_thread(const char *id)
{
    for (int i = 0; i < g_cfg->thread_count && i < MAX_T; i++)
        if (strcmp(g_cfg->threads[i].id, id) == 0) return i;
    return -1;
}

static int res_index(char name)
{
    return (name >= 'A' && name <= 'Z') ? name - 'A' : -1;
}

void dl_init(const Config *cfg)
{
    g_cfg = cfg;
    for (int i = 0; i < MAX_T; i++) st[i] = (State){ .lock_wait = -1, .sem_wait = -1 };
    for (int r = 0; r < MAX_R; r++) { owner[r] = -1; contention[r] = 0; max_waiters[r] = 0; }
    /* Takip edemeyeceği yapılandırmayla program başlatılmaz */
    for (int i = 0; i < cfg->buffer_count; i++)
        if (strlen(cfg->buffers[i].name) != 1 || res_index(cfg->buffers[i].name[0]) < 0) {
            fprintf(stderr, "[HATA] tampon adı tek büyük harf (A-Z) olmalı: %s\n", cfg->buffers[i].name);
            exit(EXIT_FAILURE);
        }
    if (cfg->thread_count > MAX_T) {
        fprintf(stderr, "[HATA] en fazla %d thread desteklenir\n", MAX_T);
        exit(EXIT_FAILURE);
    }
}

void dl_request(const char *thread_id, char tampon)
{
    int t = find_thread(thread_id), r = res_index(tampon);
    if (t < 0 || r < 0) return;
    pthread_mutex_lock(&mtx);
    st[t].lock_wait = r;
    st[t].since = now_ms();
    if (owner[r] >= 0 && owner[r] != t) {
        contention[r]++;
        int waiting = 0;
        for (int u = 0; u < MAX_T; u++) waiting += st[u].lock_wait == r;
        if (waiting > max_waiters[r]) max_waiters[r] = waiting;
    }
    pthread_mutex_unlock(&mtx);
}

void dl_acquire(const char *thread_id, char tampon)
{
    int t = find_thread(thread_id), r = res_index(tampon);
    if (t < 0 || r < 0) return;
    pthread_mutex_lock(&mtx);
    st[t].lock_wait = -1;
    st[t].warned = st[t].counted = st[t].grouped = 0;
    owner[r] = t;
    pthread_mutex_unlock(&mtx);
}

void dl_release(const char *thread_id, char tampon)
{
    int t = find_thread(thread_id), r = res_index(tampon);
    if (t < 0 || r < 0) return;
    pthread_mutex_lock(&mtx);
    if (owner[r] == t) owner[r] = -1;
    pthread_mutex_unlock(&mtx);
}

void dl_wait_buffer(const char *thread_id, char tampon, DlWaitKind tur)
{
    int t = find_thread(thread_id), r = res_index(tampon);
    if (t < 0 || r < 0) return;
    pthread_mutex_lock(&mtx);
    st[t].sem_wait = r;
    st[t].kind = tur;
    st[t].since = now_ms();
    pthread_mutex_unlock(&mtx);
}

void dl_wait_done(const char *thread_id)
{
    int t = find_thread(thread_id);
    if (t < 0) return;
    pthread_mutex_lock(&mtx);
    st[t].sem_wait = -1;
    st[t].warned = st[t].counted = st[t].grouped = 0;
    pthread_mutex_unlock(&mtx);
}

/* t'nin ilerlemesi u'ya bağlı mı? (bekleme grafiğindeki t -> u kenarı) */
static int depends(int t, int u)
{
    if (st[t].lock_wait >= 0) return owner[st[t].lock_wait] == u;
    if (st[t].sem_wait < 0) return 0;
    const ThreadConfig *c = &g_cfg->threads[u];
    int b = st[t].kind == DL_WAIT_FULL ? c->in_buffer : c->out_buffer;
    return b >= 0 && res_index(g_cfg->buffers[b].name[0]) == st[t].sem_wait;
}

/* t'yi uyandırabilecek biri kümenin dışındaysa (ilerleyebilirse) 1 döner */
static int can_progress(int t, const int *in_set, int n)
{
    int wakers = 0;
    for (int u = 0; u < n; u++) {
        if (!depends(t, u)) continue;
        if (!in_set[u]) return 1;
        wakers++;
    }
    /* Uyandıran yoksa: kilit boşta demektir ya da döngüsel bekleme değildir */
    return wakers == 0;
}

/* Kilit bekleme grafiğinde DFS. color: 0 gezilmedi, 1 yolda, 2 bitti.
 * Yoldaki bir düğüme geri dönülürse döngü vardır. */
static void dfs(int t, int n, int *color, int *path, int depth, int *in_cycle)
{
    color[t] = 1;
    path[depth] = t;
    for (int u = 0; u < n; u++) {
        if (st[t].lock_wait < 0 || !depends(t, u)) continue;
        if (color[u] == 0) {
            dfs(u, n, color, path, depth + 1, in_cycle);
        } else if (color[u] == 1) {
            int start = depth, seen = 1;
            while (path[start] != u) start--;
            for (int i = start; i <= depth; i++) {
                seen &= st[path[i]].counted; /* yeni bir üye varsa yeni döngü */
                in_cycle[path[i]] = 1;
            }
            if (seen) continue; /* bu döngü daha önce sayıldı */
            char chain[MAX_T * 24] = "";
            size_t len = 0;
            for (int i = start; i <= depth; i++)
                len += (size_t)snprintf(chain + len, sizeof chain - len, "%s → ",
                                        g_cfg->threads[path[i]].id);
            log_event("!!! KİLİTLENME TESPİT EDİLDİ (döngüsel bekleme): %s%s",
                      chain, g_cfg->threads[u].id);
            for (int i = start; i <= depth; i++) {
                int v = path[i], r = st[v].lock_wait;
                log_event("    %s, %c kilidini bekliyor; tutan: %s", g_cfg->threads[v].id,
                          'A' + r, g_cfg->threads[owner[r]].id);
                st[v].counted = 1;
            }
            metrics_add_deadlock();
        }
    }
    color[t] = 2;
}

/* t, küme içindeki kenarları izleyerek kendine dönebiliyorsa döngünün parçasıdır.
 * Döngüye yalnızca arkadan bağlı bekleyenler olay kimliğine katılmaz. */
static int on_cycle(int t, const int *in_set, int n)
{
    int queue[MAX_T], seen[MAX_T] = {0}, head = 0, tail = 0;
    queue[tail++] = t;
    while (head < tail) {
        int x = queue[head++];
        for (int u = 0; u < n; u++) {
            if (!in_set[u] || !depends(x, u)) continue;
            if (u == t) return 1;
            if (!seen[u]) { seen[u] = 1; queue[tail++] = u; }
        }
    }
    return 0;
}

/* Tampon beklemelerinden doğan, birbirinden bağımsız grupları ayrı sayar */
static void report_groups(const int *in_set, const int *in_cycle, int n)
{
    int visited[MAX_T] = {0};
    for (int s = 0; s < n; s++) {
        if (!in_set[s] || visited[s]) continue;
        int group[MAX_T], size = 0, known = 0;
        group[size++] = s;
        visited[s] = 1;
        for (int i = 0; i < size; i++) {
            int t = group[i];
            known |= st[t].grouped | in_cycle[t];
            for (int u = 0; u < n; u++)
                if (in_set[u] && !visited[u] && (depends(t, u) || depends(u, t))) {
                    visited[u] = 1;
                    group[size++] = u;
                }
        }
        if (!known) {
            log_event("!!! KİLİTLENME TESPİT EDİLDİ (dolu/boş tampon beklemesi):");
            for (int i = 0; i < size; i++)
                log_event("    %s ilerleyemiyor", g_cfg->threads[group[i]].id);
            metrics_add_deadlock();
        }
        for (int i = 0; i < size; i++)
            if (on_cycle(group[i], in_set, n)) st[group[i]].grouped = 1;
    }
}

/* Her kaynak için şu anki bekleyenleri ve toplam çekişmeyi yazar */
static void report_waiters(int n)
{
    for (int r = 0; r < MAX_R; r++) {
        int lock = 0, buf = 0;
        for (int t = 0; t < n; t++) {
            lock += st[t].lock_wait == r;
            buf += st[t].sem_wait == r;
        }
        if (lock || buf)
            log_event("[İZLEYİCİ] %c: kilitte %d, dolu/boş tamponda %d bekleyen, %d çekişme",
                      'A' + r, lock, buf, contention[r]);
    }
}

static void scan(void)
{
    int n = g_cfg->thread_count < MAX_T ? g_cfg->thread_count : MAX_T;
    int color[MAX_T] = {0}, path[MAX_T], in_cycle[MAX_T] = {0}, in_set[MAX_T] = {0};
    long now = now_ms();

    pthread_mutex_lock(&mtx);
    /* 1) Kilit döngüleri: süre şartı olmadan hemen tespit edilir */
    for (int t = 0; t < n; t++)
        if (!color[t]) dfs(t, n, color, path, 0, in_cycle);

    for (int t = 0; t < n; t++) {
        int blocked = st[t].lock_wait >= 0 || st[t].sem_wait >= 0;
        long age = now - st[t].since;
        in_set[t] = in_cycle[t] || (blocked && age >= MIN_BLOCK_MS);
        if (blocked && age >= STUCK_MS && !st[t].warned) {
            int r = st[t].lock_wait >= 0 ? st[t].lock_wait : st[t].sem_wait;
            log_event("[İZLEYİCİ] %s %ld ms'dir bloke (%c %s)", g_cfg->threads[t].id, age, 'A' + r,
                      st[t].lock_wait >= 0 ? "kilidi" : "tamponu");
            st[t].warned = 1;
        }
    }
    /* 2) İlerleyebilecekleri, küme değişmeyene kadar çıkar */
    for (int changed = 1; changed;) {
        changed = 0;
        for (int t = 0; t < n; t++)
            if (in_set[t] && can_progress(t, in_set, n)) { in_set[t] = 0; changed = 1; }
    }
    report_groups(in_set, in_cycle, n);
    static long last_report;
    if (now - last_report >= STUCK_MS) {
        report_waiters(n);
        last_report = now;
    }
    pthread_mutex_unlock(&mtx);
}

static void *monitor_main(void *arg)
{
    (void)arg;
    while (atomic_load(&active)) {
        sleep_ms(SCAN_MS);
        if (atomic_load(&active)) scan();
    }
    return NULL;
}

void dl_monitor_start(void)
{
    atomic_store(&active, 1);
    monitor_started = pthread_create(&monitor, NULL, monitor_main, NULL) == 0;
    if (!monitor_started) fprintf(stderr, "[HATA] izleyici thread'i başlatılamadı\n");
}

void dl_monitor_stop(void)
{
    atomic_store(&active, 0);
    if (monitor_started) pthread_join(monitor, NULL);
    monitor_started = 0;
    pthread_mutex_lock(&mtx);
    for (int r = 0; r < MAX_R; r++)
        if (contention[r] > 0)
            log_event("[İZLEYİCİ] %c kilidi: %d çekişme, aynı anda en çok %d bekleyen",
                      'A' + r, contention[r], max_waiters[r]);
    pthread_mutex_unlock(&mtx);
}

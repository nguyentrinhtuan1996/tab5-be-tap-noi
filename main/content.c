#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "bsp/esp-bsp.h"
#include "content.h"

static const char *TAG = "content";
#define ROOT BSP_SD_MOUNT_POINT "/hocnoi"

static hn_topic_t s_topics[HN_MAX_TOPICS];
static int s_count;
static bool s_sd_ok;

static void trim(char *s)
{
    /* strip UTF-8 BOM, trailing CR/LF/spaces, leading spaces */
    if ((unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) {
        memmove(s, s + 3, strlen(s + 3) + 1);
    }
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ')) s[--n] = 0;
    size_t k = 0;
    while (s[k] == ' ') k++;
    if (k) memmove(s, s + k, n - k + 1);
}

static int cmp_dir(const void *a, const void *b)
{
    return strcmp(((const hn_topic_t *)a)->dir, ((const hn_topic_t *)b)->dir);
}

static int cmp_card(const void *a, const void *b)
{
    return strcmp(((const hn_card_t *)a)->id, ((const hn_card_t *)b)->id);
}

static void load_cards_from_list(hn_topic_t *t, FILE *f)
{
    char line[160];
    while (t->count < HN_MAX_CARDS && fgets(line, sizeof(line), f)) {
        trim(line);
        if (!line[0] || line[0] == '#') continue;
        char *bar = strchr(line, '|');
        hn_card_t *c = &t->cards[t->count];
        if (bar) {
            *bar = 0;
            strlcpy(c->id, line, sizeof(c->id));
            strlcpy(c->label, bar + 1, sizeof(c->label));
            trim(c->label);
        } else {
            strlcpy(c->id, line, sizeof(c->id));
            strlcpy(c->label, line, sizeof(c->label));
        }
        trim(c->id);
        if (c->id[0]) t->count++;
    }
}

/* Fallback when there is no cards.txt: every *.jpg (except thumbnails) is a card
 * and its file name is the label. */
static void load_cards_from_dir(hn_topic_t *t, const char *path)
{
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *e;
    while (t->count < HN_MAX_CARDS && (e = readdir(d))) {
        size_t n = strlen(e->d_name);
        if (n < 5) continue;
        const char *ext = e->d_name + n - 4;
        if (strcasecmp(ext, ".jpg")) continue;
        if (n > 6 && !strncasecmp(e->d_name + n - 6, "_s", 2)) continue;
        hn_card_t *c = &t->cards[t->count];
        size_t len = n - 4 < sizeof(c->id) - 1 ? n - 4 : sizeof(c->id) - 1;
        memcpy(c->id, e->d_name, len);
        c->id[len] = 0;
        strlcpy(c->label, c->id, sizeof(c->label));
        t->count++;
    }
    closedir(d);
    qsort(t->cards, t->count, sizeof(hn_card_t), cmp_card);
}

int content_load(void)
{
    if (!s_sd_ok) {
        s_sd_ok = bsp_sdcard_mount() == ESP_OK;
        if (!s_sd_ok) { ESP_LOGE(TAG, "no SD card"); return 0; }
    }
    for (int i = 0; i < s_count; i++) free(s_topics[i].cards);
    s_count = 0;

    DIR *d = opendir(ROOT);
    if (!d) { ESP_LOGW(TAG, "%s not found", ROOT); return 0; }
    struct dirent *e;
    while (s_count < HN_MAX_TOPICS && (e = readdir(d))) {
        if (e->d_name[0] == '.' || e->d_type != DT_DIR) continue;
        hn_topic_t *t = &s_topics[s_count];
        memset(t, 0, sizeof(*t));
        strlcpy(t->dir, e->d_name, sizeof(t->dir));
        strlcpy(t->name, e->d_name, sizeof(t->name));
        t->cards = heap_caps_calloc(HN_MAX_CARDS, sizeof(hn_card_t), MALLOC_CAP_SPIRAM);
        if (!t->cards) break;
        s_count++;
    }
    closedir(d);

    char path[160];
    for (int i = 0; i < s_count; i++) {
        hn_topic_t *t = &s_topics[i];
        snprintf(path, sizeof(path), ROOT "/%s/topic.txt", t->dir);
        FILE *f = fopen(path, "r");
        if (f) {
            char line[96];
            if (fgets(line, sizeof(line), f)) { trim(line); if (line[0]) strlcpy(t->name, line, sizeof(t->name)); }
            fclose(f);
        }
        snprintf(path, sizeof(path), ROOT "/%s/cards.txt", t->dir);
        f = fopen(path, "r");
        if (f) { load_cards_from_list(t, f); fclose(f); }
        else {
            snprintf(path, sizeof(path), ROOT "/%s", t->dir);
            load_cards_from_dir(t, path);
        }
        ESP_LOGI(TAG, "topic '%s' (%s): %d cards", t->name, t->dir, t->count);
    }
    /* drop empty topics, sort by folder name so "01_...", "02_..." controls order */
    int k = 0;
    for (int i = 0; i < s_count; i++) {
        if (s_topics[i].count) s_topics[k++] = s_topics[i];
        else free(s_topics[i].cards);
    }
    s_count = k;
    qsort(s_topics, s_count, sizeof(hn_topic_t), cmp_dir);
    return s_count;
}

bool content_sd_ok(void) { return s_sd_ok; }
int content_topic_count(void) { return s_count; }
const hn_topic_t *content_topic(int i) { return (i >= 0 && i < s_count) ? &s_topics[i] : NULL; }

void content_path(char *out, size_t n, const hn_topic_t *t, const hn_card_t *c, const char *suffix)
{
    snprintf(out, n, ROOT "/%s/%s%s", t->dir, c->id, suffix);
}

bool content_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

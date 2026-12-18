#pragma once
#include <stdbool.h>
#include <stddef.h>

/* Layout on the microSD card:
 *
 *   /hocnoi/<topic folder>/topic.txt     first line = topic name shown on screen
 *   /hocnoi/<topic folder>/cards.txt     one card per line:  id|Label shown on screen
 *   /hocnoi/<topic folder>/<id>.jpg      picture, 600x600 baseline JPEG
 *   /hocnoi/<topic folder>/<id>_s.jpg    thumbnail, 200x200 baseline JPEG
 *   /hocnoi/<topic folder>/<id>.wav      parent's voice (optional; can be recorded on the device)
 *
 * tools/chuan_bi_the.py builds this from ordinary photos named after the word.
 */

#define HN_MAX_TOPICS  24
#define HN_MAX_CARDS   120

typedef struct {
    char id[24];
    char label[64];
} hn_card_t;

typedef struct {
    char dir[48];
    char name[64];
    int count;
    hn_card_t *cards;
} hn_topic_t;

bool content_sd_ok(void);
int  content_load(void);                    /* returns number of topics */
int  content_topic_count(void);
const hn_topic_t *content_topic(int i);

/* Builds "<root>/<topic>/<id><suffix>". suffix: ".jpg", "_s.jpg", ".wav" */
void content_path(char *out, size_t n, const hn_topic_t *t, const hn_card_t *c, const char *suffix);
bool content_exists(const char *path);

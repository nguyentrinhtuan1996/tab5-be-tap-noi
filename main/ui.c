/*
 * Screens (portrait, 720 x 1280):
 *   Home   - grid of topics
 *   Topic  - grid of picture cards
 *   Card   - big picture + word, buttons: Nghe (listen), Bé nói (child speaks), Nghe lại (replay child)
 *
 * Parent tricks:
 *   - Hold "Nghe" for 2 seconds to record your own voice for this card.
 *   - Hold the title on the home screen for 2 seconds to reload the SD card.
 */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "lvgl.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "content.h"
#include "audio.h"
#include "ui.h"

LV_FONT_DECLARE(font_vi_32);
LV_FONT_DECLARE(font_vi_44);
LV_FONT_DECLARE(font_vi_72);
LV_FONT_DECLARE(font_icons_56);
LV_FONT_DECLARE(font_icons_96);

/* Font Awesome code points (UTF-8) */
#define ICON_MIC    "\xEF\x84\xB0"   /* f130 */
#define ICON_VOLUME "\xEF\x80\xA8"   /* f028 */
#define ICON_EAR    "\xEF\x8A\xA2"   /* f2a2 */
#define ICON_STAR   "\xEF\x80\x85"   /* f005 */
#define ICON_PREV   "\xEF\x81\x93"   /* f053 */
#define ICON_NEXT   "\xEF\x81\x94"   /* f054 */
#define ICON_HOME   "\xEF\x80\x95"   /* f015 */
#define ICON_BACK   "\xEF\x81\xA0"   /* f060 */
#define ICON_STOP   "\xEF\x81\x8D"   /* f04d */

#define COL_BG      lv_color_hex(0xFFF6E5)
#define COL_TEXT    lv_color_hex(0x3D2C1E)
#define COL_LISTEN  lv_color_hex(0x3B82F6)
#define COL_SPEAK   lv_color_hex(0xEF4444)
#define COL_REPLAY  lv_color_hex(0x22C55E)
#define COL_PARENT  lv_color_hex(0xF59E0B)
#define COL_STAR    lv_color_hex(0xFACC15)

static const uint32_t TILE_COLORS[] = { 0xFFD6A5, 0xCAFFBF, 0x9BF6FF, 0xBDB2FF, 0xFFC6FF, 0xFDFFB6, 0xA0C4FF, 0xFFADAD };

#define DIM_AFTER_MS   (3 * 60 * 1000)
#define BRIGHT_NORMAL  80
#define BRIGHT_DIM     10

typedef enum { MODE_IDLE, MODE_LISTEN, MODE_CHILD_REC, MODE_CHILD_PLAY, MODE_PARENT_REC, MODE_PARENT_PLAY } mode_t_;

static struct {
    int topic, card;
    mode_t_ mode;
    bool long_pressed;
    lv_obj_t *img, *label, *counter, *bar, *feedback, *hint;
    lv_obj_t *btn_listen, *btn_speak, *btn_replay;
    lv_timer_t *autoplay;
    QueueHandle_t evq;
    bool dimmed;
} s;

typedef struct { audio_event_t ev; int value; } ui_ev_t;

static void show_home(void);
static void show_topic(int topic);
static void show_card(int topic, int card);

/* ---------- helpers ---------- */

static lv_obj_t *new_screen(void)
{
    lv_obj_t *scr = lv_screen_active();
    if (s.autoplay) { lv_timer_delete(s.autoplay); s.autoplay = NULL; }
    lv_obj_clean(scr);
    s.img = s.label = s.counter = s.bar = s.feedback = s.hint = NULL;
    s.btn_listen = s.btn_speak = s.btn_replay = NULL;
    lv_obj_set_style_bg_color(scr, COL_BG, 0);
    lv_obj_set_style_text_color(scr, COL_TEXT, 0);
    lv_obj_set_style_text_font(scr, &font_vi_32, 0);
    return scr;
}

static lv_obj_t *icon_button(lv_obj_t *parent, const char *icon, const lv_font_t *font, lv_color_t color, int size)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, size, size);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(b, color, 0);
    lv_obj_set_style_shadow_width(b, 18, 0);
    lv_obj_set_style_shadow_opa(b, LV_OPA_30, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_40, LV_STATE_DISABLED);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, icon);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_white(), 0);
    lv_obj_center(l);
    return b;
}

static void set_btn_icon(lv_obj_t *btn, const char *icon)
{
    lv_label_set_text(lv_obj_get_child(btn, 0), icon);
}

static void caption(lv_obj_t *parent, lv_obj_t *under, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_align_to(l, under, LV_ALIGN_OUT_BOTTOM_MID, 0, 8);
}

static void top_bar(lv_obj_t *scr, const char *title, lv_event_cb_t back_cb, void *back_data)
{
    lv_obj_t *back = icon_button(scr, ICON_BACK, &font_icons_56, lv_color_hex(0x8B5E3C), 100);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, 20, 20);
    lv_obj_add_event_cb(back, back_cb, LV_EVENT_CLICKED, back_data);
    lv_obj_t *t = lv_label_create(scr);
    lv_label_set_text(t, title);
    lv_obj_set_style_text_font(t, &font_vi_44, 0);
    lv_obj_set_width(t, 460);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 42);
}

static void img_src(lv_obj_t *img, const hn_topic_t *t, const hn_card_t *c, const char *suffix)
{
    char path[180] = "S:";
    content_path(path + 2, sizeof(path) - 2, t, c, suffix);
    lv_image_set_src(img, path);
}

/* ---------- home ---------- */

static void topic_clicked(lv_event_t *e) { show_topic((int)(intptr_t)lv_event_get_user_data(e)); }

static void reload_long_pressed(lv_event_t *e)
{
    content_load();
    show_home();
}

static void volume_clicked(lv_event_t *e)
{
    static const int levels[] = { 40, 60, 80 };
    static const char *names[] = { "Nhỏ", "Vừa", "To" };
    int cur = audio_get_volume(), idx = 0;
    for (int i = 0; i < 3; i++) if (levels[i] == cur) idx = (i + 1) % 3;
    audio_set_volume(levels[idx]);
    lv_obj_t *l = lv_obj_get_child(lv_event_get_target_obj(e), 1);
    lv_label_set_text(l, names[idx]);
}

static void show_home(void)
{
    lv_obj_t *scr = new_screen();

    lv_obj_t *title = lv_label_create(scr);
    lv_label_set_text(title, "Bé Tập Nói");
    lv_obj_set_style_text_font(title, &font_vi_72, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 30);
    lv_obj_add_flag(title, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(title, reload_long_pressed, LV_EVENT_LONG_PRESSED, NULL);

    /* volume toggle */
    lv_obj_t *vol = lv_button_create(scr);
    lv_obj_set_size(vol, 130, 100);
    lv_obj_align(vol, LV_ALIGN_TOP_RIGHT, -16, 24);
    lv_obj_set_style_bg_color(vol, COL_LISTEN, 0);
    lv_obj_set_style_radius(vol, 24, 0);
    lv_obj_set_flex_flow(vol, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(vol, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(vol, 4, 0);
    lv_obj_t *vi = lv_label_create(vol);
    lv_label_set_text(vi, LV_SYMBOL_VOLUME_MAX);
    lv_obj_set_style_text_font(vi, &lv_font_montserrat_24, 0);
    lv_obj_t *vl = lv_label_create(vol);
    int v = audio_get_volume();
    lv_label_set_text(vl, v <= 40 ? "Nhỏ" : v <= 60 ? "Vừa" : "To");
    lv_obj_set_style_text_font(vl, &font_vi_32, 0);
    lv_obj_set_style_text_color(vi, lv_color_white(), 0);
    lv_obj_set_style_text_color(vl, lv_color_white(), 0);
    lv_obj_add_event_cb(vol, volume_clicked, LV_EVENT_CLICKED, NULL);

    int n = content_topic_count();
    if (n == 0) {
        lv_obj_t *msg = lv_label_create(scr);
        lv_obj_set_width(msg, 640);
        lv_label_set_long_mode(msg, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(msg, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(msg, !content_sd_ok()
            ? "Chưa thấy thẻ nhớ.\n\nHãy cắm thẻ microSD có thư mục \"hocnoi\" rồi bật lại máy."
            : "Thẻ nhớ chưa có bài học.\n\nChép thư mục \"hocnoi\" (tạo bằng công cụ chuan_bi_the.py) vào thẻ nhớ rồi giữ chữ \"Bé Tập Nói\" 2 giây để tải lại.");
        lv_obj_center(msg);
        return;
    }

    lv_obj_t *grid = lv_obj_create(scr);
    lv_obj_set_size(grid, 720, 1100);
    lv_obj_align(grid, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(grid, 30, 0);
    lv_obj_set_scroll_dir(grid, LV_DIR_VER);

    for (int i = 0; i < n; i++) {
        const hn_topic_t *t = content_topic(i);
        lv_obj_t *tile = lv_button_create(grid);
        lv_obj_set_size(tile, 320, 330);
        lv_obj_set_style_radius(tile, 32, 0);
        lv_obj_set_style_bg_color(tile, lv_color_hex(TILE_COLORS[i % 8]), 0);
        lv_obj_set_style_shadow_width(tile, 16, 0);
        lv_obj_set_style_shadow_opa(tile, LV_OPA_20, 0);
        lv_obj_add_event_cb(tile, topic_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *img = lv_image_create(tile);
        img_src(img, t, &t->cards[0], "_s.jpg");
        lv_obj_align(img, LV_ALIGN_TOP_MID, 0, 6);
        lv_obj_t *l = lv_label_create(tile);
        lv_label_set_text(l, t->name);
        lv_obj_set_width(l, 300);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(l, COL_TEXT, 0);
        lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -6);
    }
}

/* ---------- topic ---------- */

static void back_home(lv_event_t *e) { audio_stop(); show_home(); }
static void card_clicked(lv_event_t *e) { show_card(s.topic, (int)(intptr_t)lv_event_get_user_data(e)); }

static void show_topic(int topic)
{
    const hn_topic_t *t = content_topic(topic);
    if (!t) { show_home(); return; }
    s.topic = topic;
    lv_obj_t *scr = new_screen();
    top_bar(scr, t->name, back_home, NULL);

    lv_obj_t *grid = lv_obj_create(scr);
    lv_obj_set_size(grid, 720, 1120);
    lv_obj_align(grid, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(grid, 24, 0);
    lv_obj_set_scroll_dir(grid, LV_DIR_VER);

    for (int i = 0; i < t->count; i++) {
        lv_obj_t *tile = lv_button_create(grid);
        lv_obj_set_size(tile, 216, 280);
        lv_obj_set_style_radius(tile, 24, 0);
        lv_obj_set_style_bg_color(tile, lv_color_white(), 0);
        lv_obj_set_style_pad_all(tile, 8, 0);
        lv_obj_set_style_shadow_width(tile, 12, 0);
        lv_obj_set_style_shadow_opa(tile, LV_OPA_20, 0);
        lv_obj_add_event_cb(tile, card_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *img = lv_image_create(tile);
        img_src(img, t, &t->cards[i], "_s.jpg");
        lv_obj_align(img, LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_t *l = lv_label_create(tile);
        lv_label_set_text(l, t->cards[i].label);
        lv_obj_set_width(l, 200);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(l, COL_TEXT, 0);
        lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
}

/* ---------- card ---------- */

static const hn_topic_t *cur_topic(void) { return content_topic(s.topic); }
static const hn_card_t *cur_card(void) { return &cur_topic()->cards[s.card]; }

static void voice_path(char *out, size_t n) { content_path(out, n, cur_topic(), cur_card(), ".wav"); }

static void show_hint(const char *text)
{
    if (!s.hint) return;
    lv_label_set_text(s.hint, text ? text : "");
}

static void refresh_buttons(void)
{
    if (!s.btn_listen) return;
    bool idle = s.mode == MODE_IDLE;
    set_btn_icon(s.btn_listen, s.mode == MODE_LISTEN ? ICON_STOP : ICON_VOLUME);
    set_btn_icon(s.btn_speak, s.mode == MODE_CHILD_REC ? ICON_STOP : ICON_MIC);
    set_btn_icon(s.btn_replay, s.mode == MODE_CHILD_PLAY ? ICON_STOP : ICON_EAR);
    lv_obj_set_style_bg_color(s.btn_listen, s.mode == MODE_PARENT_REC ? COL_PARENT : COL_LISTEN, 0);

    lv_obj_set_state(s.btn_replay, LV_STATE_DISABLED, !audio_child_has_recording() && idle);
    if (s.mode == MODE_CHILD_REC || s.mode == MODE_PARENT_REC) {
        lv_obj_remove_flag(s.bar, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s.bar, LV_OBJ_FLAG_HIDDEN);
    }
}

static void start_listen(void)
{
    char p[160];
    voice_path(p, sizeof(p));
    if (!content_exists(p)) {
        show_hint("Thẻ này chưa có tiếng.\nBố mẹ giữ nút Nghe 2 giây để ghi âm.");
        return;
    }
    show_hint(NULL);
    s.mode = MODE_LISTEN;
    audio_play_file(p);
    refresh_buttons();
}

static void stop_all(void)
{
    audio_stop();
    s.mode = MODE_IDLE;
    refresh_buttons();
}

static void listen_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        s.long_pressed = false;
    } else if (code == LV_EVENT_LONG_PRESSED) {
        /* parent records the model voice */
        s.long_pressed = true;
        char p[160];
        voice_path(p, sizeof(p));
        show_hint("Bố mẹ nói từ này nhé...");
        s.mode = MODE_PARENT_REC;
        audio_record_to_file(p);
        refresh_buttons();
    } else if (code == LV_EVENT_CLICKED && !s.long_pressed) {
        if (s.mode == MODE_LISTEN) stop_all();
        else start_listen();
    }
}

static void speak_clicked(lv_event_t *e)
{
    if (s.mode == MODE_CHILD_REC) { stop_all(); return; }
    show_hint("Bé nói đi nào!");
    lv_obj_add_flag(s.feedback, LV_OBJ_FLAG_HIDDEN);
    s.mode = MODE_CHILD_REC;
    audio_record_child();
    refresh_buttons();
}

static void replay_clicked(lv_event_t *e)
{
    if (s.mode == MODE_CHILD_PLAY) { stop_all(); return; }
    if (!audio_child_has_recording()) return;
    show_hint(NULL);
    s.mode = MODE_CHILD_PLAY;
    audio_play_child();
    refresh_buttons();
}

static void image_clicked(lv_event_t *e)
{
    if (s.mode == MODE_IDLE || s.mode == MODE_LISTEN) start_listen();
}

static void go_card(int delta)
{
    const hn_topic_t *t = cur_topic();
    int n = (s.card + delta + t->count) % t->count;
    audio_stop();
    show_card(s.topic, n);
}

static void prev_clicked(lv_event_t *e) { go_card(-1); }
static void next_clicked(lv_event_t *e) { go_card(1); }
static void back_topic(lv_event_t *e) { audio_stop(); show_topic(s.topic); }

static void gesture_event(lv_event_t *e)
{
    lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
    if (dir == LV_DIR_LEFT) go_card(1);
    else if (dir == LV_DIR_RIGHT) go_card(-1);
}

static void autoplay_cb(lv_timer_t *t)
{
    s.autoplay = NULL;
    char p[160];
    voice_path(p, sizeof(p));
    if (content_exists(p) && s.mode == MODE_IDLE) start_listen();
}

static void feedback_anim_cb(void *obj, int32_t v)
{
    lv_obj_set_style_transform_scale(obj, v, 0);
}

static void show_feedback(bool good)
{
    lv_obj_t *fb = s.feedback;
    lv_label_set_text(lv_obj_get_child(fb, 1), good ? "Giỏi quá!" : "Bé nói to hơn nhé!");
    lv_obj_set_style_text_color(lv_obj_get_child(fb, 0), good ? COL_STAR : lv_color_hex(0xA3A3A3), 0);
    lv_obj_remove_flag(fb, LV_OBJ_FLAG_HIDDEN);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, fb);
    lv_anim_set_values(&a, 128, 256);
    lv_anim_set_duration(&a, 400);
    lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
    lv_anim_set_exec_cb(&a, feedback_anim_cb);
    lv_anim_start(&a);
}

static void hide_feedback_cb(lv_timer_t *t)
{
    if (s.feedback) lv_obj_add_flag(s.feedback, LV_OBJ_FLAG_HIDDEN);
}

static void show_card(int topic, int card)
{
    const hn_topic_t *t = content_topic(topic);
    if (!t || card < 0 || card >= t->count) { show_home(); return; }
    s.topic = topic;
    s.card = card;
    s.mode = MODE_IDLE;
    audio_clear_child_recording();

    lv_obj_t *scr = new_screen();
    top_bar(scr, t->name, back_topic, NULL);
    lv_obj_add_event_cb(scr, gesture_event, LV_EVENT_GESTURE, NULL);

    s.counter = lv_label_create(scr);
    lv_label_set_text_fmt(s.counter, "%d/%d", card + 1, t->count);
    lv_obj_align(s.counter, LV_ALIGN_TOP_RIGHT, -28, 48);

    /* picture */
    lv_obj_t *frame = lv_obj_create(scr);
    lv_obj_set_size(frame, 624, 624);
    lv_obj_align(frame, LV_ALIGN_TOP_MID, 0, 140);
    lv_obj_set_style_radius(frame, 36, 0);
    lv_obj_set_style_bg_color(frame, lv_color_white(), 0);
    lv_obj_set_style_border_width(frame, 0, 0);
    lv_obj_set_style_pad_all(frame, 12, 0);
    lv_obj_set_style_clip_corner(frame, true, 0);
    lv_obj_set_style_shadow_width(frame, 24, 0);
    lv_obj_set_style_shadow_opa(frame, LV_OPA_20, 0);
    lv_obj_remove_flag(frame, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(frame, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(frame, image_clicked, LV_EVENT_CLICKED, NULL);
    s.img = lv_image_create(frame);
    img_src(s.img, t, &t->cards[card], ".jpg");
    lv_obj_center(s.img);

    /* star feedback, over the picture */
    s.feedback = lv_obj_create(frame);
    lv_obj_set_size(s.feedback, 600, 600);
    lv_obj_center(s.feedback);
    lv_obj_set_style_bg_color(s.feedback, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(s.feedback, LV_OPA_80, 0);
    lv_obj_set_style_border_width(s.feedback, 0, 0);
    lv_obj_set_style_transform_pivot_x(s.feedback, 300, 0);
    lv_obj_set_style_transform_pivot_y(s.feedback, 300, 0);
    lv_obj_remove_flag(s.feedback, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *star = lv_label_create(s.feedback);
    lv_label_set_text(star, ICON_STAR);
    lv_obj_set_style_text_font(star, &font_icons_96, 0);
    lv_obj_set_style_transform_scale(star, 512, 0);
    lv_obj_align(star, LV_ALIGN_CENTER, 0, -60);
    lv_obj_t *fbl = lv_label_create(s.feedback);
    lv_obj_set_style_text_font(fbl, &font_vi_44, 0);
    lv_obj_align(fbl, LV_ALIGN_CENTER, 0, 150);
    lv_obj_add_flag(s.feedback, LV_OBJ_FLAG_HIDDEN);

    /* word with prev / next */
    lv_obj_t *prev = icon_button(scr, ICON_PREV, &font_icons_56, lv_color_hex(0xC08457), 96);
    lv_obj_align(prev, LV_ALIGN_TOP_LEFT, 20, 800);
    lv_obj_add_event_cb(prev, prev_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *next = icon_button(scr, ICON_NEXT, &font_icons_56, lv_color_hex(0xC08457), 96);
    lv_obj_align(next, LV_ALIGN_TOP_RIGHT, -20, 800);
    lv_obj_add_event_cb(next, next_clicked, LV_EVENT_CLICKED, NULL);

    s.label = lv_label_create(scr);
    lv_label_set_text(s.label, t->cards[card].label);
    lv_obj_set_style_text_font(s.label, &font_vi_72, 0);
    lv_obj_set_width(s.label, 480);
    lv_label_set_long_mode(s.label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s.label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s.label, LV_ALIGN_TOP_MID, 0, 800);

    /* three big buttons */
    s.btn_listen = icon_button(scr, ICON_VOLUME, &font_icons_96, COL_LISTEN, 190);
    lv_obj_align(s.btn_listen, LV_ALIGN_TOP_LEFT, 32, 950);
    lv_obj_add_event_cb(s.btn_listen, listen_event, LV_EVENT_ALL, NULL);
    caption(scr, s.btn_listen, "Nghe");

    s.btn_speak = icon_button(scr, ICON_MIC, &font_icons_96, COL_SPEAK, 190);
    lv_obj_align(s.btn_speak, LV_ALIGN_TOP_MID, 0, 950);
    lv_obj_add_event_cb(s.btn_speak, speak_clicked, LV_EVENT_CLICKED, NULL);
    caption(scr, s.btn_speak, "Bé nói");

    s.btn_replay = icon_button(scr, ICON_EAR, &font_icons_96, COL_REPLAY, 190);
    lv_obj_align(s.btn_replay, LV_ALIGN_TOP_RIGHT, -32, 950);
    lv_obj_add_event_cb(s.btn_replay, replay_clicked, LV_EVENT_CLICKED, NULL);
    caption(scr, s.btn_replay, "Nghe lại");

    s.bar = lv_bar_create(scr);
    lv_obj_set_size(s.bar, 560, 24);
    lv_obj_align(s.bar, LV_ALIGN_TOP_MID, 0, 905);
    lv_bar_set_range(s.bar, 0, 100);
    lv_obj_set_style_bg_color(s.bar, COL_SPEAK, LV_PART_INDICATOR);

    s.hint = lv_label_create(scr);
    lv_obj_set_width(s.hint, 680);
    lv_label_set_long_mode(s.hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s.hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s.hint, LV_ALIGN_BOTTOM_MID, 0, -14);
    lv_label_set_text(s.hint, "");

    refresh_buttons();
    s.autoplay = lv_timer_create(autoplay_cb, 500, NULL);
    lv_timer_set_repeat_count(s.autoplay, 1);
}

/* ---------- audio events (delivered in the LVGL task) ---------- */

static void handle_audio_event(ui_ev_t *ev)
{
    if (!s.btn_listen) return;   /* not on the card screen */
    switch (ev->ev) {
    case AUDIO_EV_REC_LEVEL:
        lv_bar_set_value(s.bar, ev->value, LV_ANIM_OFF);
        break;
    case AUDIO_EV_PLAY_DONE:
        if (s.mode == MODE_PARENT_PLAY) show_hint("Đã lưu giọng bố mẹ.");
        s.mode = MODE_IDLE;
        refresh_buttons();
        break;
    case AUDIO_EV_REC_DONE:
        if (s.mode == MODE_CHILD_REC) {
            show_feedback(ev->value);
            lv_timer_t *t = lv_timer_create(hide_feedback_cb, 1800, NULL);
            lv_timer_set_repeat_count(t, 1);
            if (ev->value) {
                show_hint(NULL);
                s.mode = MODE_CHILD_PLAY;     /* play the child's voice straight back */
                audio_play_child();
            } else {
                s.mode = MODE_IDLE;
            }
        } else if (s.mode == MODE_PARENT_REC) {
            if (ev->value) {
                char p[160];
                voice_path(p, sizeof(p));
                s.mode = MODE_PARENT_PLAY;
                audio_play_file(p);
            } else {
                show_hint("Không nghe thấy gì. Giữ nút Nghe 2 giây để thử lại.");
                s.mode = MODE_IDLE;
            }
        }
        refresh_buttons();
        break;
    }
}

static void poll_cb(lv_timer_t *t)
{
    ui_ev_t ev;
    while (xQueueReceive(s.evq, &ev, 0) == pdTRUE) handle_audio_event(&ev);

    /* dim the screen when nobody touches it */
    uint32_t idle = lv_display_get_inactive_time(NULL);
    if (!s.dimmed && idle > DIM_AFTER_MS && s.mode == MODE_IDLE) {
        bsp_display_brightness_set(BRIGHT_DIM);
        s.dimmed = true;
    } else if (s.dimmed && idle < 1000) {
        bsp_display_brightness_set(BRIGHT_NORMAL);
        s.dimmed = false;
    }
}

void ui_post_audio_event(audio_event_t ev, int value)
{
    ui_ev_t e = { ev, value };
    if (s.evq) xQueueSend(s.evq, &e, 0);
}

void ui_start(void)
{
    s.evq = xQueueCreate(32, sizeof(ui_ev_t));
    lv_indev_t *indev = bsp_display_get_input_dev();
    if (indev) lv_indev_set_long_press_time(indev, 2000);
    lv_timer_create(poll_cb, 30, NULL);
    show_home();
}

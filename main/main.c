/*
 * Bé Tập Nói - picture-card speech practice for the M5Stack Tab5.
 * Works fully offline: pictures and voices live on the microSD card.
 */
#include "esp_log.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "audio.h"
#include "content.h"
#include "ui.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_ERROR_CHECK(bsp_i2c_init());

    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
        .buffer_size = BSP_LCD_H_RES * CONFIG_BSP_LCD_DRAW_BUF_HEIGHT,
        .double_buffer = true,
        .flags = { .buff_dma = true, .buff_spiram = false, .sw_rotate = false },
    };
    cfg.lvgl_port_cfg.task_stack = 12 * 1024;   /* JPEG decoding needs room */
    lv_display_t *disp = bsp_display_start_with_config(&cfg);
    if (!disp) { ESP_LOGE(TAG, "display init failed"); return; }
    bsp_display_brightness_set(80);

    int topics = content_load();
    ESP_LOGI(TAG, "%d topics on SD card", topics);

    if (audio_init(ui_post_audio_event) != ESP_OK) ESP_LOGE(TAG, "audio init failed");

    bsp_display_lock(0);
    ui_start();
    bsp_display_unlock();
}

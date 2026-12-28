#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "app_internal.h"

static const char *TAG = "APP_STORAGE";

#define NVS_NAMESPACE         "console"
#define NVS_KEY_SAVE_BLOB     "save_v1"
#define NVS_KEY_LEGACY_WALLET "wallet"

static StaticQueue_t s_storage_queue_ctrl;
static uint8_t s_storage_queue_storage[sizeof(console_save_t)];
static QueueHandle_t s_storage_queue = NULL;

static StaticSemaphore_t s_storage_flush_req_ctrl;
static SemaphoreHandle_t s_storage_flush_req_sem = NULL;
static StaticSemaphore_t s_storage_flush_done_ctrl;
static SemaphoreHandle_t s_storage_flush_done_sem = NULL;

static StaticTask_t s_storage_task_tcb;
static StackType_t s_storage_task_stack[3072];
static TaskHandle_t s_storage_task_handle = NULL;

static bool s_save_dirty = false;

void init_default_save(console_save_t *save)
{
    memset(save, 0, sizeof(*save));
    save->version = SAVE_BLOB_VERSION;
    save->wallet_money = APP_STARTER_WALLET;
    save->sound_enabled = 1U;
    save->backlight_enabled = 1U;
    save->difficulty = (uint8_t)GAME_DIFF_NORMAL;
    save->skin_id = 0U;
    save->extra_lives = 0U;
    save->shields = 0U;
    save->menu_bgm = 0U;
    meta_init_defaults(save);
}

static void clamp_common_save(console_save_t *save)
{
    if (save->wallet_money > LOGIC_MAX_WALLET) {
        save->wallet_money = LOGIC_MAX_WALLET;
    }
    if (save->difficulty > (uint8_t)GAME_DIFF_HARD) {
        save->difficulty = (uint8_t)GAME_DIFF_NORMAL;
    }
    if (save->shields > 3U) {
        save->shields = 3U;
    }
    if (save->extra_lives > 3U) {
        save->extra_lives = 3U;
    }
    if (save->skin_id > 1U) {
        save->skin_id = 1U;
    }
    meta_sanitize_save(save);
}

static void migrate_v1_to_v3(const console_save_v1_t *v1, console_save_t *out)
{
    init_default_save(out);
    out->version = SAVE_BLOB_VERSION;
    out->wallet_money = v1->wallet_money;
    out->games_played = v1->games_played;
    out->total_wins = v1->total_wins;
    out->sound_enabled = v1->sound_enabled;
    out->backlight_enabled = v1->backlight_enabled;
    out->difficulty = v1->difficulty;
    out->skin_id = v1->skin_id;
    out->extra_lives = v1->extra_lives;
    out->shields = v1->shields;
    out->menu_bgm = v1->menu_bgm;
    /* B15: grant Dino Pro skin only (not all 3) to avoid free COLLECTOR $100 */
    if (v1->skin_id > 0U) {
        out->skins_owned = SKIN_BIT_DINO;
        out->skin_dino = 1U;
    }
    for (uint8_t g = 0U; g < V2_GAME_COUNT; g++) {
        out->high_scores[g] = v1->high_scores[g];
        if (g < V2_TOP3_GAME_COUNT && v1->high_scores[g] > 0U) {
            out->top3[g][0].score = v1->high_scores[g];
            memcpy(out->top3[g][0].name, "---", 4U);
        }
    }
    clamp_common_save(out);
}

static void migrate_v2_to_v3(const console_save_v2_t *v2, console_save_t *out)
{
    init_default_save(out);
    out->version = SAVE_BLOB_VERSION;
    out->wallet_money = v2->wallet_money;
    out->games_played = v2->games_played;
    out->total_wins = v2->total_wins;
    out->sound_enabled = v2->sound_enabled;
    out->backlight_enabled = v2->backlight_enabled;
    out->difficulty = v2->difficulty;
    out->skin_id = v2->skin_id;
    out->extra_lives = v2->extra_lives;
    out->shields = v2->shields;
    out->menu_bgm = v2->menu_bgm;
    memcpy(out->last_name, v2->last_name, 4U);
    out->ach_unlocked = v2->ach_unlocked;
    out->memory_cleared = v2->memory_cleared;
    out->slots_jackpot = v2->slots_jackpot;
    out->best_rhythm_combo = v2->best_rhythm_combo;
    out->best_shooter_cols = v2->best_shooter_cols;
    out->best_flappy_pipes = v2->best_flappy_pipes;
    out->best_dino_steps = v2->best_dino_steps;
    out->skins_owned = v2->skins_owned;
    out->skin_dino = v2->skin_dino;
    out->skin_car = v2->skin_car;
    out->skin_bird = v2->skin_bird;
    out->bgm_pack_owned = v2->bgm_pack_owned;
    out->bgm_track = v2->bgm_track;
    out->sfx_pack_owned = v2->sfx_pack_owned;
    out->sfx_style = v2->sfx_style;
    out->coin_double_ready = v2->coin_double_ready;
    out->quest_id = v2->quest_id;
    out->quest_prev_id = v2->quest_prev_id;
    out->quest_games_left = v2->quest_games_left;
    out->quest_streak = v2->quest_streak;
    out->quest_progress = v2->quest_progress;
    for (uint8_t g = 0U; g < V2_GAME_COUNT; g++) {
        out->high_scores[g] = v2->high_scores[g];
    }
    for (uint8_t g = 0U; g < V2_TOP3_GAME_COUNT; g++) {
        for (uint8_t r = 0U; r < TOP3_SLOTS; r++) {
            out->top3[g][r] = v2->top3[g][r];
        }
    }
    clamp_common_save(out);
}

void save_nvs_load(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    init_default_save(&g_app.save);

    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) == ESP_OK) {
        uint8_t raw_buf[sizeof(console_save_t)];
        memset(raw_buf, 0, sizeof(raw_buf));
        size_t len = sizeof(raw_buf);
        if (nvs_get_blob(handle, NVS_KEY_SAVE_BLOB, raw_buf, &len) == ESP_OK &&
            len >= sizeof(uint32_t)) {
            uint32_t ver = 0U;
            memcpy(&ver, raw_buf, sizeof(ver));
            if (ver == SAVE_BLOB_VERSION && len <= sizeof(console_save_t)) {
                console_save_t loaded;
                init_default_save(&loaded);
                memcpy(&loaded, raw_buf, len);
                clamp_common_save(&loaded);
                g_app.save = loaded;
                ESP_LOGI(TAG, "Loaded save v3 (wallet=$%lu)",
                         (unsigned long)g_app.save.wallet_money);
            } else if (ver == 2U && len >= sizeof(console_save_v2_t)) {
                console_save_v2_t v2;
                memcpy(&v2, raw_buf, sizeof(v2));
                migrate_v2_to_v3(&v2, &g_app.save);
                s_save_dirty = true;
                ESP_LOGI(TAG, "Migrated save v2 -> v3 (wallet=$%lu)",
                         (unsigned long)g_app.save.wallet_money);
            } else if (ver == 1U && len >= sizeof(console_save_v1_t)) {
                console_save_v1_t v1;
                memcpy(&v1, raw_buf, sizeof(v1));
                migrate_v1_to_v3(&v1, &g_app.save);
                s_save_dirty = true;
                ESP_LOGI(TAG, "Migrated save v1 -> v3 (wallet=$%lu)",
                         (unsigned long)g_app.save.wallet_money);
            }
        } else {
            uint32_t legacy_wallet = APP_STARTER_WALLET;
            if (nvs_get_u32(handle, NVS_KEY_LEGACY_WALLET, &legacy_wallet) == ESP_OK) {
                if (legacy_wallet > LOGIC_MAX_WALLET) {
                    legacy_wallet = LOGIC_MAX_WALLET;
                }
                g_app.save.wallet_money = legacy_wallet;
                s_save_dirty = true;
                ESP_LOGI(TAG, "Migrated legacy NVS wallet: $%lu",
                         (unsigned long)legacy_wallet);
            }
        }
        nvs_close(handle);
    }
}

static void write_save_to_nvs(const console_save_t *cur, console_save_t *last_saved)
{
    if (memcmp(cur, last_saved, sizeof(*cur)) == 0) {
        return;
    }

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_blob(handle, NVS_KEY_SAVE_BLOB, cur, sizeof(*cur));
        if (err == ESP_OK) {
            esp_err_t erase_err = nvs_erase_key(handle, NVS_KEY_LEGACY_WALLET);
            if (erase_err != ESP_OK && erase_err != ESP_ERR_NVS_NOT_FOUND) {
                ESP_LOGW(TAG, "Legacy wallet erase failed: %s", esp_err_to_name(erase_err));
            }
            err = nvs_commit(handle);
        }
        nvs_close(handle);
        if (err == ESP_OK) {
            *last_saved = *cur;
        } else {
            ESP_LOGW(TAG, "NVS save failed: %s", esp_err_to_name(err));
        }
    } else {
        ESP_LOGW(TAG, "NVS open failed: %s", esp_err_to_name(err));
    }
}

static void storage_task(void *pvParameters)
{
    (void)pvParameters;
    console_save_t last_saved = g_app.save;
    console_save_t pending = g_app.save;

    for (;;) {
        if (xQueueReceive(s_storage_queue, &pending, portMAX_DELAY) == pdPASS) {
            if (xSemaphoreTake(s_storage_flush_req_sem, pdMS_TO_TICKS(500)) == pdTRUE) {
                (void)xQueueReceive(s_storage_queue, &pending, 0);
                write_save_to_nvs(&pending, &last_saved);
                (void)xSemaphoreGive(s_storage_flush_done_sem);
            } else {
                (void)xQueueReceive(s_storage_queue, &pending, 0);
                write_save_to_nvs(&pending, &last_saved);
            }
        }
    }
}

void app_storage_init_handles(void)
{
    s_storage_queue = xQueueCreateStatic(1U, sizeof(console_save_t),
                                         s_storage_queue_storage, &s_storage_queue_ctrl);
    configASSERT(s_storage_queue != NULL);

    s_storage_flush_req_sem = xSemaphoreCreateBinaryStatic(&s_storage_flush_req_ctrl);
    s_storage_flush_done_sem = xSemaphoreCreateBinaryStatic(&s_storage_flush_done_ctrl);
    configASSERT(s_storage_flush_req_sem != NULL);
    configASSERT(s_storage_flush_done_sem != NULL);
}

void app_storage_start_task(void)
{
    s_storage_task_handle = xTaskCreateStatic(
        storage_task, "storage_task",
        sizeof(s_storage_task_stack) / sizeof(s_storage_task_stack[0]),
        NULL, 2, s_storage_task_stack, &s_storage_task_tcb);
    configASSERT(s_storage_task_handle != NULL);
}

void storage_flush_sync(void)
{
    if (s_storage_queue != NULL && s_storage_flush_req_sem != NULL &&
        s_storage_flush_done_sem != NULL) {
        (void)xQueueOverwrite(s_storage_queue, &g_app.save);
        (void)xSemaphoreTake(s_storage_flush_done_sem, 0);
        (void)xSemaphoreGive(s_storage_flush_req_sem);
        (void)xSemaphoreTake(s_storage_flush_done_sem, pdMS_TO_TICKS(1000));
    }
}

void app_request_save(void)
{
    s_save_dirty = true;
}

void app_flush_save_if_dirty(void)
{
    if (s_save_dirty && s_storage_queue != NULL) {
        s_save_dirty = false;
        (void)xQueueOverwrite(s_storage_queue, &g_app.save);
    }
}

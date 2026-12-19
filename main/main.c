#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "CLCD_I2C.h"
#include "game_manager.h"
#include "game_symbols.h"

static const char *TAG = "GAME_CONSOLE";

#define BTN_DEBOUNCE_MS 160U
#define MENU_EXIT_HOLD_MS 1000U
#define MENU_ITEM_COUNT 9U

static const char *const k_menu_labels[MENU_ITEM_COUNT] = {
    "1.ROCK PAPR SCIS",
    "2.MEMORY SYMBOL",
    "3.BRICK SHOOTER",
    "4.DINO RUN",
    "5.WHACK A MOLE",
    "6.HIGHWAY RUSH",
    "7.RHYTHM BEAT",
    "8.FLAPPY CAVE",
    "9.LUCKY 777 SLOT",
};

/* --------------------------------------------------------------------------
 * Global RTOS Handles & Shared State
 * -------------------------------------------------------------------------- */
SemaphoreHandle_t g_game_mutex = NULL;

SemaphoreHandle_t g_shooter_bullet_sem = NULL;
SemaphoreHandle_t g_shooter_wave_sem = NULL;

QueueHandle_t g_app_evt_queue = NULL;
QueueHandle_t g_rps_comp_queue = NULL;
QueueHandle_t g_mem_seq_queue = NULL;

TimerHandle_t g_input_timeout_timer = NULL;
TimerHandle_t g_phase_timer = NULL;
TimerHandle_t g_shooter_bullet_timer = NULL;
TimerHandle_t g_shooter_wave_timer = NULL;
TimerHandle_t g_arcade_tick_timer = NULL;

static TaskHandle_t s_lcd_task_handle = NULL;
static TaskHandle_t s_game_task_handle = NULL;
static TaskHandle_t s_button_task_handle = NULL;
static TaskHandle_t s_bullet_task_handle = NULL;
static TaskHandle_t s_quiz_task_handle = NULL;
static TaskHandle_t s_storage_task_handle = NULL;

#define NVS_NAMESPACE_CONSOLE "console"
#define NVS_KEY_WALLET        "wallet"

app_state_t g_app = {
    .active_game = GAME_MODE_MENU,
    .menu_cursor = 0,
    .wallet_money = APP_STARTER_WALLET,
};

static portMUX_TYPE s_state_spinlock = portMUX_INITIALIZER_UNLOCKED;
static volatile game_mode_t s_isr_game_mode = GAME_MODE_MENU;
static volatile uint32_t s_input_timer_token = 0U;
static volatile uint32_t s_phase_timer_token = 0U;
static volatile uint32_t s_arcade_timer_token = 0U;
static volatile uint32_t s_timer_evt_drop_count = 0U;

static CLCD_I2C_Name s_lcd;

/* --------------------------------------------------------------------------
 * Forward Declarations
 * -------------------------------------------------------------------------- */
static void LCD_task(void *pvParameters);
static void GAME_task(void *pvParameters);
static void button_task(void *pvParameters);
void Button_callback_function(uint32_t notify_code);

/* --------------------------------------------------------------------------
 * Shared RTOS Helpers (mode sync, timer tokens, notifications, wallet)
 * -------------------------------------------------------------------------- */
void app_request_lcd_update(void) {
  if (s_lcd_task_handle != NULL) {
    (void)xTaskNotifyGive(s_lcd_task_handle);
  }
}

bool app_post_user_input(const user_input_msg_t *msg, TickType_t wait_ticks) {
  if (msg == NULL || g_app_evt_queue == NULL) {
    return false;
  }
  app_evt_t evt = {
      .type = APP_EVT_USER_INPUT,
      .payload.user = *msg,
  };
  return (xQueueSend(g_app_evt_queue, &evt, wait_ticks) == pdPASS);
}

void app_set_isr_game_mode(game_mode_t mode) {
  portENTER_CRITICAL(&s_state_spinlock);
  s_isr_game_mode = mode;
  portEXIT_CRITICAL(&s_state_spinlock);
}

game_mode_t app_get_isr_game_mode(void) {
  portENTER_CRITICAL(&s_state_spinlock);
  game_mode_t mode = s_isr_game_mode;
  portEXIT_CRITICAL(&s_state_spinlock);
  return mode;
}

static uint32_t next_timer_token_locked(volatile uint32_t *counter) {
  uint32_t tok = (*counter + 1U) & 0x00FFFFFFU;
  if (tok == 0U) {
    tok = 1U;
  }
  *counter = tok;
  return tok;
}

static uint32_t bump_timer_token(TimerHandle_t timer, game_mode_t mode) {
  uint32_t tok = 0U;
  portENTER_CRITICAL(&s_state_spinlock);
  if (timer == g_input_timeout_timer) {
    tok = next_timer_token_locked(&s_input_timer_token);
  } else if (timer == g_phase_timer) {
    tok = next_timer_token_locked(&s_phase_timer_token);
  } else if (timer == g_arcade_tick_timer) {
    tok = next_timer_token_locked(&s_arcade_timer_token);
  }
  portEXIT_CRITICAL(&s_state_spinlock);
  return (((uint32_t)mode & 0xFFU) << 24) | (tok & 0x00FFFFFFU);
}

void app_timer_stop_checked(TimerHandle_t timer) {
  if (timer == NULL) {
    return;
  }
  if (timer == g_input_timeout_timer || timer == g_phase_timer ||
      timer == g_arcade_tick_timer) {
    (void)bump_timer_token(timer, app_get_isr_game_mode());
  }
  if (xTimerStop(timer, 0) != pdPASS) {
    ESP_LOGW(TAG, "xTimerStop failed for %s", pcTimerGetName(timer));
  }
}

void app_timer_start_checked(TimerHandle_t timer) {
  if (timer == NULL) {
    return;
  }
  if (xTimerStart(timer, 0) != pdPASS) {
    ESP_LOGW(TAG, "xTimerStart failed for %s", pcTimerGetName(timer));
  }
}

void app_timer_change_period_checked(TimerHandle_t timer, uint32_t period_ms) {
  if (timer == NULL) {
    return;
  }
  TickType_t ticks = pdMS_TO_TICKS(period_ms);
  if (ticks == 0U) {
    ticks = 1U;
  }
  if (xTimerChangePeriod(timer, ticks, 0) != pdPASS) {
    ESP_LOGW(TAG, "xTimerChangePeriod failed for %s", pcTimerGetName(timer));
  }
}

void app_timer_start_oneshot(TimerHandle_t timer, uint32_t period_ms,
                             game_mode_t mode) {
  if (timer == NULL) {
    return;
  }
  /* Stop first so Tmr Svc (prio 6) halts any pending expiry before ID update */
  if (xTimerStop(timer, 0) != pdPASS) {
    ESP_LOGW(TAG, "xTimerStop before start failed for %s",
             pcTimerGetName(timer));
  }
  uint32_t packed = bump_timer_token(timer, mode);
  vTimerSetTimerID(timer, (void *)(uintptr_t)packed);
  app_timer_change_period_checked(timer, period_ms);
}

void app_timer_reset_oneshot(TimerHandle_t timer, game_mode_t mode) {
  if (timer == NULL) {
    return;
  }
  if (xTimerStop(timer, 0) != pdPASS) {
    ESP_LOGW(TAG, "xTimerStop before reset failed for %s",
             pcTimerGetName(timer));
  }
  uint32_t packed = bump_timer_token(timer, mode);
  vTimerSetTimerID(timer, (void *)(uintptr_t)packed);
  if (xTimerReset(timer, 0) != pdPASS) {
    ESP_LOGW(TAG, "xTimerReset failed for %s", pcTimerGetName(timer));
  }
}

void app_arcade_timer_start(uint32_t period_ms, game_mode_t mode) {
  app_timer_start_oneshot(g_arcade_tick_timer, period_ms, mode);
}

void app_arcade_timer_set_period(uint32_t period_ms) {
  app_timer_change_period_checked(g_arcade_tick_timer, period_ms);
}

void app_arcade_timer_stop(void) {
  app_timer_stop_checked(g_arcade_tick_timer);
}

bool app_timer_token_valid(timer_evt_type_t type, uint32_t token) {
  portENTER_CRITICAL(&s_state_spinlock);
  uint32_t expected = 0U;
  if (type == TIMER_EVT_INPUT_TIMEOUT) {
    expected = s_input_timer_token;
  } else if (type == TIMER_EVT_PHASE_DONE) {
    expected = s_phase_timer_token;
  } else if (type == TIMER_EVT_ARCADE_TICK) {
    expected = s_arcade_timer_token;
  }
  portEXIT_CRITICAL(&s_state_spinlock);
  return (token != 0U && token == expected);
}

void app_log_diag_stats(const char *tag) {
  ESP_LOGI(tag,
           "Diag: task=%s stack_hwm=%lu B free_heap=%u B min_heap=%u B",
           pcTaskGetName(NULL),
           (unsigned long)uxTaskGetStackHighWaterMark(NULL),
           (unsigned)xPortGetFreeHeapSize(),
           (unsigned)xPortGetMinimumEverFreeHeapSize());
}

void app_wallet_request_save(void) {
  if (s_storage_task_handle != NULL) {
    (void)xTaskNotifyGive(s_storage_task_handle);
  }
}

void app_wallet_add_locked(uint32_t amount) {
  if (amount == 0U) {
    return;
  }
  uint32_t next = g_app.wallet_money + amount;
  if (next > 99999UL) {
    next = 99999UL;
  }
  g_app.wallet_money = next;
  app_wallet_request_save();
}

bool app_wallet_try_spend_locked(uint32_t amount) {
  if (g_app.wallet_money < amount) {
    return false;
  }
  g_app.wallet_money -= amount;
  app_wallet_request_save();
  return true;
}

static void wallet_nvs_load(void) {
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
      err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_ERROR_CHECK(nvs_flash_erase());
    err = nvs_flash_init();
  }
  ESP_ERROR_CHECK(err);

  nvs_handle_t handle;
  if (nvs_open(NVS_NAMESPACE_CONSOLE, NVS_READONLY, &handle) == ESP_OK) {
    uint32_t saved = APP_STARTER_WALLET;
    if (nvs_get_u32(handle, NVS_KEY_WALLET, &saved) == ESP_OK) {
      if (saved > 99999UL) {
        saved = 99999UL;
      }
      g_app.wallet_money = saved;
      ESP_LOGI(TAG, "Loaded wallet from NVS: $%lu", (unsigned long)saved);
    }
    nvs_close(handle);
  }
}

static void storage_task(void *pvParameters) {
  (void)pvParameters;
  uint32_t last_saved = g_app.wallet_money;

  for (;;) {
    if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY) == 0U) {
      continue;
    }
    /* Debounce rapid coin pickups before committing to SPI Flash */
    vTaskDelay(pdMS_TO_TICKS(500));
    (void)ulTaskNotifyTake(pdTRUE, 0);

    uint32_t cur_wallet = last_saved;
    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
        pdPASS) {
      cur_wallet = g_app.wallet_money;
      xSemaphoreGive(g_game_mutex);
    } else {
      ESP_LOGE(TAG, "storage_task mutex timeout");
      continue;
    }

    if (cur_wallet == last_saved) {
      continue;
    }

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE_CONSOLE, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
      err = nvs_set_u32(handle, NVS_KEY_WALLET, cur_wallet);
      if (err == ESP_OK) {
        err = nvs_commit(handle);
      }
      nvs_close(handle);
      if (err == ESP_OK) {
        last_saved = cur_wallet;
      } else {
        ESP_LOGW(TAG, "NVS wallet save failed: %s", esp_err_to_name(err));
      }
    } else {
      ESP_LOGW(TAG, "NVS open failed: %s", esp_err_to_name(err));
    }
  }
}

void app_format_money_4cols(uint32_t money, uint8_t dst[4]) {
  char tmp[16];
  dst[0] = SYM_SCORE_ICON;
  if (money < 100U) {
    snprintf(tmp, sizeof(tmp), " %02lu", (unsigned long)money);
    memcpy(&dst[1], tmp, 3U);
  } else if (money < 1000U) {
    snprintf(tmp, sizeof(tmp), "%03lu", (unsigned long)money);
    memcpy(&dst[1], tmp, 3U);
  } else {
    dst[1] = (uint8_t)'9';
    dst[2] = (uint8_t)'9';
    dst[3] = (uint8_t)'+';
  }
}

void app_format_earned_retry(uint32_t money, uint8_t row[LCD_COLS]) {
  char tmp[24];
  if (money < 1000U) {
    snprintf(tmp, sizeof(tmp), "EARN: $%-3lu RETRY", (unsigned long)money);
  } else if (money < 10000U) {
    snprintf(tmp, sizeof(tmp), "EARN:$%-4lu RETRY", (unsigned long)money);
  } else {
    snprintf(tmp, sizeof(tmp), "EARN:$%-5lu  RTY",
             (unsigned long)(money % 100000UL));
  }
  memcpy(row, tmp, LCD_COLS);
}

/* --------------------------------------------------------------------------
 * Timer Callbacks (Executed in Tmr Svc: non-blocking, no mutexes)
 * -------------------------------------------------------------------------- */
static void send_timer_evt_from_daemon(TimerHandle_t xTimer,
                                       timer_evt_type_t evt_type) {
  uint32_t packed = (uint32_t)(uintptr_t)pvTimerGetTimerID(xTimer);
  app_evt_t evt = {
      .type = APP_EVT_TIMER,
      .payload.timer =
          {
              .type = evt_type,
              .target_mode = (game_mode_t)(packed >> 24),
              .token = (packed & 0x00FFFFFFU),
          },
  };
  if (xQueueSend(g_app_evt_queue, &evt, 0) != pdPASS) {
    portENTER_CRITICAL(&s_state_spinlock);
    s_timer_evt_drop_count++;
    portEXIT_CRITICAL(&s_state_spinlock);
  }
}

static void timer_input_timeout_callback(TimerHandle_t xTimer) {
  send_timer_evt_from_daemon(xTimer, TIMER_EVT_INPUT_TIMEOUT);
}

static void timer_phase_callback(TimerHandle_t xTimer) {
  send_timer_evt_from_daemon(xTimer, TIMER_EVT_PHASE_DONE);
}

static void timer_arcade_tick_callback(TimerHandle_t xTimer) {
  send_timer_evt_from_daemon(xTimer, TIMER_EVT_ARCADE_TICK);
}

static void timer_shooter_bullet_callback(TimerHandle_t xTimer) {
  (void)xTimer;
  (void)xSemaphoreGive(g_shooter_bullet_sem);
}

static void timer_shooter_wave_callback(TimerHandle_t xTimer) {
  (void)xTimer;
  (void)xSemaphoreGive(g_shooter_wave_sem);
}

/* --------------------------------------------------------------------------
 * GPIO Interrupt & Button Classification Callback
 * -------------------------------------------------------------------------- */
static void IRAM_ATTR button_isr_handler(void *arg) {
  uint32_t btn_idx = (uint32_t)(uintptr_t)arg;
  if (btn_idx >= 3U) {
    return;
  }

  static TickType_t last_tick[3] = {0, 0, 0};
  static bool has_pressed[3] = {false, false, false};
  TickType_t now = xTaskGetTickCountFromISR();
  if (has_pressed[btn_idx] &&
      (now - last_tick[btn_idx]) < pdMS_TO_TICKS(BTN_DEBOUNCE_MS)) {
    return;
  }
  has_pressed[btn_idx] = true;
  last_tick[btn_idx] = now;

  portENTER_CRITICAL_ISR(&s_state_spinlock);
  game_mode_t mode = s_isr_game_mode;
  portEXIT_CRITICAL_ISR(&s_state_spinlock);

  uint32_t notify_code = 0U;
  if (mode == GAME_MODE_MEMORY) {
    if (btn_idx == 0U) {
      notify_code = BTN_NOTIFY_0;
    } else if (btn_idx == 1U) {
      notify_code = BTN_NOTIFY_MEM_1;
    } else {
      notify_code = BTN_NOTIFY_MEM_2;
    }
  } else {
    if (btn_idx == 0U) {
      notify_code = BTN_NOTIFY_0;
    } else if (btn_idx == 1U) {
      notify_code = BTN_NOTIFY_RPS_1;
    } else {
      notify_code = BTN_NOTIFY_RPS_2;
    }
  }

  if (s_button_task_handle != NULL && notify_code != 0U) {
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    xTaskNotifyFromISR(s_button_task_handle, notify_code, eSetBits,
                       &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
  }
}

void Button_callback_function(uint32_t notify_code) {
  btn_action_t action = BTN_ACT_INVALID;

  if (notify_code & BTN_NOTIFY_MENU_EXIT) {
    action = BTN_ACT_EXIT_MENU;
  } else if (notify_code & BTN_NOTIFY_0) {
    action = BTN_ACT_0;
  } else if (notify_code & (BTN_NOTIFY_RPS_1 | BTN_NOTIFY_MEM_1)) {
    action = BTN_ACT_1;
  } else if (notify_code & (BTN_NOTIFY_RPS_2 | BTN_NOTIFY_MEM_2)) {
    action = BTN_ACT_2;
  }

  if (action == BTN_ACT_INVALID) {
    ESP_LOGW(TAG, "Unknown button notify code: 0x%04lX",
             (unsigned long)notify_code);
    return;
  }

  user_input_msg_t msg = {
      .notify_id = notify_code,
      .action = action,
  };
  if (!app_post_user_input(&msg, pdMS_TO_TICKS(APP_QUEUE_SEND_MS))) {
    ESP_LOGW(TAG, "App event queue full, dropped notify 0x%04lX",
             (unsigned long)notify_code);
  }
}

static void button_task(void *pvParameters) {
  (void)pvParameters;
  uint32_t notify_val = 0U;

  for (;;) {
    if (xTaskNotifyWait(0x00000000U, ULONG_MAX, &notify_val, portMAX_DELAY) !=
        pdTRUE) {
      continue;
    }

    const uint32_t known_bits[] = {
        BTN_NOTIFY_0,     BTN_NOTIFY_RPS_1, BTN_NOTIFY_RPS_2,
        BTN_NOTIFY_MEM_1, BTN_NOTIFY_MEM_2,
    };
    for (size_t i = 0; i < sizeof(known_bits) / sizeof(known_bits[0]); i++) {
      if (notify_val & known_bits[i]) {
        Button_callback_function(known_bits[i]);
      }
    }

    /* Hold BTN0 + BTN1 together for 1s to exit back to the Game Menu */
    if (gpio_get_level(CONFIG_GAME_BTN_0_GPIO) == 0 &&
        gpio_get_level(CONFIG_GAME_BTN_1_GPIO) == 0) {
      uint32_t held_ms = 0U;
      while (gpio_get_level(CONFIG_GAME_BTN_0_GPIO) == 0 &&
             gpio_get_level(CONFIG_GAME_BTN_1_GPIO) == 0) {
        vTaskDelay(pdMS_TO_TICKS(50));
        held_ms += 50U;
        if (held_ms >= MENU_EXIT_HOLD_MS) {
          Button_callback_function(BTN_NOTIFY_MENU_EXIT);
          while (gpio_get_level(CONFIG_GAME_BTN_0_GPIO) == 0 ||
                 gpio_get_level(CONFIG_GAME_BTN_1_GPIO) == 0) {
            vTaskDelay(pdMS_TO_TICKS(50));
          }
          (void)xTaskNotifyWait(0x00000000U, ULONG_MAX, &notify_val, 0);
          break;
        }
      }
    }
  }
}

/* --------------------------------------------------------------------------
 * Menu & Mode Switching
 * -------------------------------------------------------------------------- */
bool app_drain_event_queues(void) {
  bool exit_requested = false;
  app_evt_t evt;

  while (xQueueReceive(g_app_evt_queue, &evt, 0) == pdPASS) {
    if (evt.type == APP_EVT_USER_INPUT &&
        evt.payload.user.action == BTN_ACT_EXIT_MENU) {
      exit_requested = true;
    }
  }
  return exit_requested;
}

static void stop_all_game_timers(void) {
  app_timer_stop_checked(g_input_timeout_timer);
  app_timer_stop_checked(g_phase_timer);
  app_arcade_timer_stop();
  game_shooter_stop();
}

static void enter_menu_mode(void) {
  if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
      pdPASS) {
    g_app.active_game = GAME_MODE_MENU;
    app_set_isr_game_mode(GAME_MODE_MENU);
    stop_all_game_timers();
    xSemaphoreGive(g_game_mutex);
  } else {
    ESP_LOGE(TAG, "enter_menu_mode mutex timeout");
  }

  (void)app_drain_event_queues();
  app_request_lcd_update();
  app_log_diag_stats(TAG);
  ESP_LOGI(TAG, "Returned to Game Selection Menu.");
}

static void launch_selected_game(uint8_t cursor) {
  stop_all_game_timers();
  (void)app_drain_event_queues();

  uint8_t idx = (uint8_t)(cursor % MENU_ITEM_COUNT);
  game_mode_t target = (game_mode_t)(GAME_MODE_RPS + idx);

  switch (target) {
  case GAME_MODE_RPS:
    game_rps_enter();
    break;
  case GAME_MODE_MEMORY:
    game_memory_enter();
    break;
  case GAME_MODE_SHOOTER:
    game_shooter_enter();
    break;
  case GAME_MODE_DINO:
    game_dino_enter();
    break;
  case GAME_MODE_MOLE:
    game_mole_enter();
    break;
  case GAME_MODE_RUSH:
    game_rush_enter();
    break;
  case GAME_MODE_RHYTHM:
    game_rhythm_enter();
    break;
  case GAME_MODE_FLAPPY:
    game_flappy_enter();
    break;
  case GAME_MODE_SLOTS:
    game_slots_enter();
    break;
  default:
    target = GAME_MODE_MENU;
    break;
  }

  if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
      pdPASS) {
    g_app.active_game = target;
    app_set_isr_game_mode(target);
    xSemaphoreGive(g_game_mutex);
  } else {
    ESP_LOGE(TAG, "launch_selected_game mutex timeout");
  }

  app_request_lcd_update();
  ESP_LOGI(TAG, "Launched %s (Hold BTN0+BTN1 for 1s to return to Menu)",
           k_menu_labels[idx]);
}

static void menu_handle_input(const user_input_msg_t *msg) {
  uint8_t cursor = 0;
  bool start_game = false;
  bool moved = false;

  if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
      pdPASS) {
    if (msg->action == BTN_ACT_0) {
      g_app.menu_cursor = (uint8_t)((g_app.menu_cursor + MENU_ITEM_COUNT - 1U) %
                                    MENU_ITEM_COUNT);
      moved = true;
    } else if (msg->action == BTN_ACT_1) {
      g_app.menu_cursor = (uint8_t)((g_app.menu_cursor + 1U) % MENU_ITEM_COUNT);
      moved = true;
    } else if (msg->action == BTN_ACT_2) {
      cursor = g_app.menu_cursor;
      start_game = true;
    }
    xSemaphoreGive(g_game_mutex);
  } else {
    ESP_LOGE(TAG, "menu_handle_input mutex timeout");
    return;
  }

  if (start_game) {
    app_play_sfx(SFX_CLICK);
    launch_selected_game(cursor);
  } else if (moved) {
    app_play_sfx(SFX_CLICK);
    app_request_lcd_update();
  }
}

static void menu_render(uint8_t cursor, uint32_t wallet, uint8_t row0[LCD_COLS],
                        uint8_t row1[LCD_COLS]) {
  uint8_t idx = (uint8_t)(cursor % MENU_ITEM_COUNT);
  char tmp[24];

  memset(row0, SYM_EMPTY, LCD_COLS);
  memset(row1, SYM_EMPTY, LCD_COLS);

  row0[0] = MENU_SYM_CURSOR;
  size_t len0 = strlen(k_menu_labels[idx]);
  if (len0 > LCD_COLS - 1U) {
    len0 = LCD_COLS - 1U;
  }
  memcpy(&row0[1], k_menu_labels[idx], len0);

  if (wallet < 1000U) {
    snprintf(tmp, sizeof(tmp), "WALLET:$%-3lu %u/%u ", (unsigned long)wallet,
             (unsigned)(idx + 1U), (unsigned)MENU_ITEM_COUNT);
  } else {
    snprintf(tmp, sizeof(tmp), "WAL:$%-5lu  %u/%u ", (unsigned long)wallet,
             (unsigned)(idx + 1U), (unsigned)MENU_ITEM_COUNT);
  }
  memcpy(row1, tmp, LCD_COLS);
}

/* --------------------------------------------------------------------------
 * GAME_task: Event-driven dispatcher via unified event queue
 * -------------------------------------------------------------------------- */
static void dispatch_user_input(game_mode_t mode, const user_input_msg_t *msg) {
  switch (mode) {
  case GAME_MODE_MENU:
    menu_handle_input(msg);
    break;
  case GAME_MODE_RPS:
    game_rps_handle_input(msg);
    break;
  case GAME_MODE_MEMORY:
    game_memory_handle_input(msg);
    break;
  case GAME_MODE_SHOOTER:
    game_shooter_handle_input(msg);
    break;
  case GAME_MODE_DINO:
    game_dino_handle_input(msg);
    break;
  case GAME_MODE_MOLE:
    game_mole_handle_input(msg);
    break;
  case GAME_MODE_RUSH:
    game_rush_handle_input(msg);
    break;
  case GAME_MODE_RHYTHM:
    game_rhythm_handle_input(msg);
    break;
  case GAME_MODE_FLAPPY:
    game_flappy_handle_input(msg);
    break;
  case GAME_MODE_SLOTS:
    game_slots_handle_input(msg);
    break;
  }
}

static void dispatch_timer_evt(game_mode_t mode, timer_evt_type_t type) {
  switch (mode) {
  case GAME_MODE_RPS:
    game_rps_handle_timer(type);
    break;
  case GAME_MODE_MEMORY:
    game_memory_handle_timer(type);
    break;
  case GAME_MODE_DINO:
    game_dino_handle_timer(type);
    break;
  case GAME_MODE_MOLE:
    game_mole_handle_timer(type);
    break;
  case GAME_MODE_RUSH:
    game_rush_handle_timer(type);
    break;
  case GAME_MODE_RHYTHM:
    game_rhythm_handle_timer(type);
    break;
  case GAME_MODE_FLAPPY:
    game_flappy_handle_timer(type);
    break;
  case GAME_MODE_SLOTS:
    game_slots_handle_timer(type);
    break;
  default:
    break;
  }
}

static void GAME_task(void *pvParameters) {
  (void)pvParameters;
  app_evt_t evt;

  for (;;) {
    if (xQueueReceive(g_app_evt_queue, &evt, portMAX_DELAY) != pdPASS) {
      continue;
    }

    portENTER_CRITICAL(&s_state_spinlock);
    uint32_t drops = s_timer_evt_drop_count;
    s_timer_evt_drop_count = 0U;
    portEXIT_CRITICAL(&s_state_spinlock);
    if (drops > 0U) {
      ESP_LOGW(TAG, "Dropped %lu timer events due to full queue",
               (unsigned long)drops);
    }

    if (evt.type == APP_EVT_USER_INPUT) {
      const user_input_msg_t *user_msg = &evt.payload.user;
      if (user_msg->action == BTN_ACT_EXIT_MENU) {
        enter_menu_mode();
        continue;
      }

      game_mode_t mode = GAME_MODE_MENU;
      if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
          pdPASS) {
        mode = g_app.active_game;
        xSemaphoreGive(g_game_mutex);
      } else {
        ESP_LOGE(TAG, "GAME_task user_evt mutex timeout");
        continue;
      }

      dispatch_user_input(mode, user_msg);
    } else if (evt.type == APP_EVT_TIMER) {
      const timer_evt_t *timer_evt = &evt.payload.timer;
      if (!app_timer_token_valid(timer_evt->type, timer_evt->token)) {
        continue;
      }

      game_mode_t mode = GAME_MODE_MENU;
      if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
          pdPASS) {
        mode = g_app.active_game;
        xSemaphoreGive(g_game_mutex);
      } else {
        ESP_LOGE(TAG, "GAME_task timer_evt mutex timeout");
        continue;
      }

      if (timer_evt->target_mode != mode) {
        continue;
      }

      dispatch_timer_evt(mode, timer_evt->type);
    }
  }
}

/* --------------------------------------------------------------------------
 * LCD_task: Owns I2C LCD exclusively; dirty-diff writes, never holds mutex
 * -------------------------------------------------------------------------- */
static void lcd_write_line_diff(uint8_t row, const uint8_t buf[LCD_COLS],
                                uint8_t prev[LCD_COLS], bool force_all) {
  uint8_t col = 0U;
  while (col < LCD_COLS) {
    if (!force_all && buf[col] == prev[col]) {
      col++;
      continue;
    }
    CLCD_I2C_SetCursor(&s_lcd, col, row);
    while (col < LCD_COLS && (force_all || buf[col] != prev[col])) {
      CLCD_I2C_WriteChar(&s_lcd, (char)buf[col]);
      prev[col] = buf[col];
      col++;
    }
  }
}

static game_symbol_pack_t mode_to_pack(game_mode_t mode) {
  switch (mode) {
  case GAME_MODE_RPS:
    return SYM_PACK_RPS;
  case GAME_MODE_MEMORY:
    return SYM_PACK_MEMORY;
  case GAME_MODE_SHOOTER:
    return SYM_PACK_SHOOTER;
  case GAME_MODE_DINO:
    return SYM_PACK_DINO;
  case GAME_MODE_MOLE:
    return SYM_PACK_MOLE;
  case GAME_MODE_RUSH:
    return SYM_PACK_RUSH;
  case GAME_MODE_RHYTHM:
    return SYM_PACK_RHYTHM;
  case GAME_MODE_FLAPPY:
    return SYM_PACK_FLAPPY;
  case GAME_MODE_SLOTS:
    return SYM_PACK_SLOTS;
  default:
    return SYM_PACK_MENU;
  }
}

static void LCD_task(void *pvParameters) {
  (void)pvParameters;

  i2c_master_bus_config_t bus_cfg = {
      .i2c_port = I2C_NUM_0,
      .sda_io_num = CONFIG_GAME_I2C_SDA_GPIO,
      .scl_io_num = CONFIG_GAME_I2C_SCL_GPIO,
      .clk_source = I2C_CLK_SRC_DEFAULT,
      .glitch_ignore_cnt = 7,
      .flags.enable_internal_pullup = true,
  };
  i2c_master_bus_handle_t i2c_bus = NULL;
  ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &i2c_bus));

  uint8_t lcd_addr = (uint8_t)CONFIG_GAME_LCD_I2C_ADDR;
  if (i2c_master_probe(i2c_bus, lcd_addr, 100) != ESP_OK) {
    uint8_t alt_addr = (lcd_addr == 0x27) ? 0x3F : 0x27;
    if (i2c_master_probe(i2c_bus, alt_addr, 100) == ESP_OK) {
      ESP_LOGI(TAG, "Auto-detected LCD at 0x%02X", alt_addr);
      lcd_addr = alt_addr;
    }
  }

  esp_err_t lcd_err =
      CLCD_I2C_Init(&s_lcd, i2c_bus, lcd_addr, LCD_COLS, LCD_ROWS);
  game_symbol_pack_t loaded_pack = SYM_PACK_MENU;
  if (lcd_err == ESP_OK) {
    game_symbols_load_pack(&s_lcd, loaded_pack);
  } else {
    ESP_LOGW(TAG, "LCD init failed (%s), display writes skipped",
             esp_err_to_name(lcd_err));
  }

  app_request_lcd_update();
  app_log_diag_stats(TAG);

  app_state_t snap;
  uint8_t row0[LCD_COLS];
  uint8_t row1[LCD_COLS];
  uint8_t prev_row0[LCD_COLS];
  uint8_t prev_row1[LCD_COLS];
  memset(prev_row0, 0, sizeof(prev_row0));
  memset(prev_row1, 0, sizeof(prev_row1));
  bool force_full_redraw = true;

  for (;;) {
    if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY) == 0U) {
      continue;
    }

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
        pdPASS) {
      snap = g_app;
      xSemaphoreGive(g_game_mutex);
    } else {
      ESP_LOGE(TAG, "LCD_task mutex timeout");
      continue;
    }

    if (!s_lcd.initialized) {
      continue;
    }

    game_symbol_pack_t needed_pack = mode_to_pack(snap.active_game);
    if (needed_pack != loaded_pack) {
      game_symbols_load_pack(&s_lcd, needed_pack);
      loaded_pack = needed_pack;
      force_full_redraw = true;
    }

    switch (snap.active_game) {
    case GAME_MODE_MENU:
      menu_render(snap.menu_cursor, snap.wallet_money, row0, row1);
      break;
    case GAME_MODE_RPS:
      game_rps_render(&snap.rps, row0, row1);
      break;
    case GAME_MODE_MEMORY:
      game_memory_render(&snap.mem, row0, row1);
      break;
    case GAME_MODE_SHOOTER:
      game_shooter_render(&snap.shooter, row0, row1);
      break;
    case GAME_MODE_DINO:
      game_dino_render(&snap.dino, row0, row1);
      break;
    case GAME_MODE_MOLE:
      game_mole_render(&snap.mole, row0, row1);
      break;
    case GAME_MODE_RUSH:
      game_rush_render(&snap.rush, row0, row1);
      break;
    case GAME_MODE_RHYTHM:
      game_rhythm_render(&snap.rhythm, row0, row1);
      break;
    case GAME_MODE_FLAPPY:
      game_flappy_render(&snap.flappy, row0, row1);
      break;
    case GAME_MODE_SLOTS:
      game_slots_render(&snap.slots, snap.wallet_money, row0, row1);
      break;
    }

    lcd_write_line_diff(0, row0, prev_row0, force_full_redraw);
    lcd_write_line_diff(1, row1, prev_row1, force_full_redraw);
    force_full_redraw = false;
  }
}

/* --------------------------------------------------------------------------
 * Hardware Init & app_main
 * -------------------------------------------------------------------------- */
static void buttons_gpio_init(void) {
  const uint64_t pin_mask = (1ULL << CONFIG_GAME_BTN_0_GPIO) |
                            (1ULL << CONFIG_GAME_BTN_1_GPIO) |
                            (1ULL << CONFIG_GAME_BTN_2_GPIO);

  gpio_config_t io_conf = {
      .pin_bit_mask = pin_mask,
      .mode = GPIO_MODE_INPUT,
      .pull_up_en = GPIO_PULLUP_ENABLE,
      .pull_down_en = GPIO_PULLDOWN_DISABLE,
      .intr_type = GPIO_INTR_NEGEDGE,
  };
  ESP_ERROR_CHECK(gpio_config(&io_conf));

  ESP_ERROR_CHECK(gpio_install_isr_service(0));
  ESP_ERROR_CHECK(gpio_isr_handler_add(
      CONFIG_GAME_BTN_0_GPIO, button_isr_handler, (void *)(uintptr_t)0U));
  ESP_ERROR_CHECK(gpio_isr_handler_add(
      CONFIG_GAME_BTN_1_GPIO, button_isr_handler, (void *)(uintptr_t)1U));
  ESP_ERROR_CHECK(gpio_isr_handler_add(
      CONFIG_GAME_BTN_2_GPIO, button_isr_handler, (void *)(uintptr_t)2U));

  ESP_LOGI(TAG,
           "Buttons ready: BTN0=GPIO%d, BTN1=GPIO%d, BTN2=GPIO%d (Hold "
           "BTN0+BTN1 1s => Menu)",
           CONFIG_GAME_BTN_0_GPIO, CONFIG_GAME_BTN_1_GPIO,
           CONFIG_GAME_BTN_2_GPIO);
}

void app_main(void) {
  ESP_LOGI(TAG, "Booting ESP32-C3 Game Console (9 Games + Global Wallet)...");

  wallet_nvs_load();

  g_game_mutex = xSemaphoreCreateMutex();
  configASSERT(g_game_mutex != NULL);

  g_shooter_bullet_sem = xSemaphoreCreateBinary();
  configASSERT(g_shooter_bullet_sem != NULL);

  g_shooter_wave_sem = xSemaphoreCreateBinary();
  configASSERT(g_shooter_wave_sem != NULL);

  g_app_evt_queue = xQueueCreate(24, sizeof(app_evt_t));
  configASSERT(g_app_evt_queue != NULL);

  g_rps_comp_queue = xQueueCreate(GAME_SEQ_LEN, sizeof(rps_choice_t));
  configASSERT(g_rps_comp_queue != NULL);

  g_mem_seq_queue = xQueueCreate(GAME_SEQ_LEN, sizeof(mem_symbol_t));
  configASSERT(g_mem_seq_queue != NULL);

  g_input_timeout_timer =
      xTimerCreate("t_timeout", pdMS_TO_TICKS(15000), pdFALSE, NULL,
                   timer_input_timeout_callback);
  configASSERT(g_input_timeout_timer != NULL);

  g_phase_timer = xTimerCreate("t_phase", pdMS_TO_TICKS(1500), pdFALSE, NULL,
                               timer_phase_callback);
  configASSERT(g_phase_timer != NULL);

  g_shooter_bullet_timer = xTimerCreate("t_bullet", pdMS_TO_TICKS(150), pdTRUE,
                                        NULL, timer_shooter_bullet_callback);
  configASSERT(g_shooter_bullet_timer != NULL);

  g_shooter_wave_timer = xTimerCreate("t_wave", pdMS_TO_TICKS(1000), pdTRUE,
                                      NULL, timer_shooter_wave_callback);
  configASSERT(g_shooter_wave_timer != NULL);

  g_arcade_tick_timer = xTimerCreate("t_arcade", pdMS_TO_TICKS(150), pdTRUE,
                                     NULL, timer_arcade_tick_callback);
  configASSERT(g_arcade_tick_timer != NULL);

  BaseType_t task_ok =
      xTaskCreate(LCD_task, "LCD_task", 4096, NULL, 3, &s_lcd_task_handle);
  configASSERT(task_ok == pdPASS);

  task_ok =
      xTaskCreate(GAME_task, "GAME_task", 4096, NULL, 4, &s_game_task_handle);
  configASSERT(task_ok == pdPASS);

  task_ok = xTaskCreate(task_bullet, "task_bullet", 3072, NULL, 4,
                        &s_bullet_task_handle);
  configASSERT(task_ok == pdPASS);

  task_ok =
      xTaskCreate(task_quiz, "task_quiz", 3072, NULL, 4, &s_quiz_task_handle);
  configASSERT(task_ok == pdPASS);

  task_ok = xTaskCreate(button_task, "button_task", 3072, NULL, 5,
                        &s_button_task_handle);
  configASSERT(task_ok == pdPASS);

  task_ok = xTaskCreate(storage_task, "storage_task", 3072, NULL, 2,
                        &s_storage_task_handle);
  configASSERT(task_ok == pdPASS);

  app_sound_init();
  buttons_gpio_init();
  app_log_diag_stats(TAG);
  ESP_LOGI(
      TAG,
      "Console ready. Select a game with BTN0/BTN1 and press BTN2 to play.");
}

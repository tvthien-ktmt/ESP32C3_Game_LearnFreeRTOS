#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "game_manager.h"

static const char *TAG = "GAME_RPS";

#define RPS_MIN_TIMEOUT_SEC 5U
#define RPS_REWARD_PER_LEVEL 10U

static uint32_t rps_calc_timeout(uint32_t level) {
  uint32_t base = CONFIG_GAME_RPS_TIMEOUT_SEC;
  uint32_t dec = (level > 1U) ? (level - 1U) : 0U;
  if (base <= dec + RPS_MIN_TIMEOUT_SEC) {
    return RPS_MIN_TIMEOUT_SEC;
  }
  return base - dec;
}

static rps_choice_t action_to_rps(btn_action_t act) {
  switch (act) {
  case BTN_ACT_0:
    return RPS_SCISSORS;
  case BTN_ACT_1:
    return RPS_ROCK;
  case BTN_ACT_2:
    return RPS_PAPER;
  default:
    return RPS_NONE;
  }
}

static void rps_start_round(uint32_t level, uint32_t score, uint32_t money) {
  xQueueReset(g_rps_comp_queue);
  if (app_drain_event_queues()) {
    user_input_msg_t exit_msg = {
        .notify_id = BTN_NOTIFY_MENU_EXIT,
        .action = BTN_ACT_EXIT_MENU,
    };
    if (!app_post_user_input(&exit_msg, 0)) {
      ESP_LOGW(TAG, "Failed to requeue menu exit event");
    }
    return;
  }

  uint32_t timeout_sec = rps_calc_timeout(level);
  int generated = 0;

  if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) !=
      pdPASS) {
    ESP_LOGE(TAG, "rps_start_round mutex timeout");
    return;
  }
  rps_game_t *g = &g_app.rps;
  g->state = RPS_STATE_PLAYING;
  g->lose_reason = RPS_LOSE_NONE;
  g->level = level;
  g->score = score;
  g->money = money;
  g->last_reward = 0U;
  g->turn_idx = 0;
  g->win_count = 0;
  g->lose_count = 0;
  g->draw_count = 0;
  g->turn_timeout_sec = timeout_sec;
  g->last_user_choice = RPS_NONE;

  for (int i = 0; i < GAME_SEQ_LEN; i++) {
    rps_choice_t comp = (rps_choice_t)(esp_random() % 3U);
    g->comp_seq[i] = comp;
    g->user_seq[i] = RPS_NONE;
    g->outcomes[i] = RPS_OUTCOME_PENDING;
    if (xQueueSend(g_rps_comp_queue, &comp, 0) != pdPASS) {
      ESP_LOGW(TAG, "g_rps_comp_queue full at idx %d", i);
    }
    generated++;
  }
  xSemaphoreGive(g_game_mutex);

  ESP_LOGI(TAG, "Level %lu started (%d hidden symbols, %lus/turn one-shot)",
           (unsigned long)level, generated, (unsigned long)timeout_sec);

  app_timer_stop_checked(g_phase_timer);
  app_timer_start_oneshot(g_input_timeout_timer, timeout_sec * 1000U,
                          GAME_MODE_RPS);
  app_request_lcd_update();
}

void game_rps_enter(void) {
  app_timer_stop_checked(g_input_timeout_timer);
  app_timer_stop_checked(g_phase_timer);
  xQueueReset(g_rps_comp_queue);
  (void)app_drain_event_queues();

  if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
      pdPASS) {
    memset(&g_app.rps, 0, sizeof(g_app.rps));
    g_app.rps.state = RPS_STATE_START;
    g_app.rps.level = 1;
    g_app.rps.turn_timeout_sec = CONFIG_GAME_RPS_TIMEOUT_SEC;
    g_app.rps.last_user_choice = RPS_NONE;
    xSemaphoreGive(g_game_mutex);
  } else {
    ESP_LOGE(TAG, "game_rps_enter mutex timeout");
  }

  app_request_lcd_update();
}

void game_rps_handle_input(const user_input_msg_t *msg) {
  rps_choice_t user_choice = action_to_rps(msg->action);
  if (user_choice == RPS_NONE) {
    return;
  }

  rps_state_t cur_state = RPS_STATE_START;
  uint32_t cur_level = 1U;
  uint32_t cur_score = 0U;
  uint32_t cur_money = 0U;
  if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
      pdPASS) {
    cur_state = g_app.rps.state;
    cur_level = g_app.rps.level;
    cur_score = g_app.rps.score;
    cur_money = g_app.rps.money;
    xSemaphoreGive(g_game_mutex);
  } else {
    ESP_LOGE(TAG, "game_rps_handle_input state mutex timeout");
    return;
  }

  if (cur_state == RPS_STATE_START) {
    rps_start_round(1U, 0U, 0U);
    return;
  }
  if (cur_state == RPS_STATE_LOSE) {
    rps_start_round(cur_level, cur_score, cur_money);
    return;
  }
  if (cur_state != RPS_STATE_PLAYING) {
    return;
  }

  rps_choice_t comp_choice = RPS_NONE;
  if (xQueueReceive(g_rps_comp_queue, &comp_choice, 0) != pdTRUE) {
    ESP_LOGW(TAG, "Computer queue empty unexpectedly");
    return;
  }

  rps_outcome_t outcome = game_symbols_rps_evaluate(user_choice, comp_choice);
  bool round_finished = false;
  bool round_won = false;
  uint8_t idx = 0;
  uint8_t w = 0, l = 0, d = 0;

  if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
      pdPASS) {
    rps_game_t *g = &g_app.rps;
    if (g->state == RPS_STATE_PLAYING && g->turn_idx < GAME_SEQ_LEN) {
      idx = g->turn_idx;
      g->user_seq[idx] = user_choice;
      g->outcomes[idx] = outcome;
      g->last_user_choice = user_choice;
      g->turn_idx++;

      if (outcome == RPS_OUTCOME_WIN) {
        g->win_count++;
        g->score++;
      } else if (outcome == RPS_OUTCOME_LOSE) {
        g->lose_count++;
      } else {
        g->draw_count++;
      }
      w = g->win_count;
      l = g->lose_count;
      d = g->draw_count;

      if (g->turn_idx >= GAME_SEQ_LEN) {
        round_finished = true;
        round_won = (g->win_count >= g->lose_count);
        if (round_won) {
          g->state = RPS_STATE_ROUND_WIN;
          g->last_reward = RPS_REWARD_PER_LEVEL;
          g->money += RPS_REWARD_PER_LEVEL;
          app_wallet_add_locked(RPS_REWARD_PER_LEVEL);
        } else {
          g->state = RPS_STATE_LOSE;
          g->lose_reason = RPS_LOSE_SCORE;
        }
      }
    }
    xSemaphoreGive(g_game_mutex);
  } else {
    ESP_LOGE(TAG, "game_rps_handle_input update mutex timeout");
    return;
  }

  ESP_LOGI(TAG,
           "Turn %u/%d: User=%s(0x%04lX) vs Comp=%s -> %s (W:%u L:%u D:%u)",
           idx + 1, GAME_SEQ_LEN, game_symbols_rps_name(user_choice),
           (unsigned long)msg->notify_id, game_symbols_rps_name(comp_choice),
           (outcome == RPS_OUTCOME_WIN)    ? "WIN"
           : (outcome == RPS_OUTCOME_LOSE) ? "LOSE"
                                           : "DRAW",
           w, l, d);

  if (round_finished) {
    app_timer_stop_checked(g_input_timeout_timer);
    if (round_won) {
      app_play_sfx(SFX_LEVEL_UP);
      app_timer_start_oneshot(g_phase_timer, 1500U, GAME_MODE_RPS);
    } else {
      app_play_sfx(SFX_GAME_OVER);
    }
  } else {
    app_play_sfx((outcome == RPS_OUTCOME_WIN) ? SFX_HIT : SFX_CLICK);
    app_timer_reset_oneshot(g_input_timeout_timer, GAME_MODE_RPS);
  }

  app_request_lcd_update();
}

void game_rps_handle_timer(timer_evt_type_t evt) {
  if (evt == TIMER_EVT_INPUT_TIMEOUT) {
    bool timed_out = false;
    uint32_t lost_lv = 0;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
        pdPASS) {
      rps_game_t *g = &g_app.rps;
      if (g->state == RPS_STATE_PLAYING) {
        g->state = RPS_STATE_LOSE;
        g->lose_reason = RPS_LOSE_TIMEOUT;
        lost_lv = g->level;
        timed_out = true;
      }
      xSemaphoreGive(g_game_mutex);
    } else {
      ESP_LOGE(TAG, "game_rps_handle_timer timeout mutex timeout");
      return;
    }

    if (timed_out) {
      app_play_sfx(SFX_GAME_OVER);
      ESP_LOGW(TAG, "Timeout on Level %lu!", (unsigned long)lost_lv);
      app_request_lcd_update();
    }
  } else if (evt == TIMER_EVT_PHASE_DONE) {
    uint32_t next_lv = 1;
    uint32_t cur_sc = 0;
    uint32_t cur_money = 0;
    bool advance = false;

    if (xSemaphoreTake(g_game_mutex, pdMS_TO_TICKS(APP_MUTEX_TIMEOUT_MS)) ==
        pdPASS) {
      if (g_app.rps.state == RPS_STATE_ROUND_WIN) {
        next_lv = g_app.rps.level + 1U;
        cur_sc = g_app.rps.score;
        cur_money = g_app.rps.money;
        advance = true;
      }
      xSemaphoreGive(g_game_mutex);
    } else {
      ESP_LOGE(TAG, "game_rps_handle_timer phase mutex timeout");
      return;
    }

    if (advance) {
      rps_start_round(next_lv, cur_sc, cur_money);
    }
  }
}

void game_rps_render(const rps_game_t *snap, uint8_t row0[LCD_COLS],
                     uint8_t row1[LCD_COLS]) {
  char tmp[32];
  memset(row0, SYM_EMPTY, LCD_COLS);
  memset(row1, SYM_EMPTY, LCD_COLS);

  switch (snap->state) {
  case RPS_STATE_START:
    memcpy(row0, "ROCK PAPER SCIS.", LCD_COLS);
    memcpy(row1, "PRESS ANY BUTTON", LCD_COLS);
    break;

  case RPS_STATE_PLAYING:
    for (uint8_t i = 0; i < GAME_SEQ_LEN; i++) {
      if (i < snap->turn_idx) {
        row0[i] = game_symbols_rps_to_char(snap->comp_seq[i]);
        row1[i] = (snap->outcomes[i] == RPS_OUTCOME_WIN)
                      ? game_symbols_rps_to_char(snap->user_seq[i])
                      : SYM_EMPTY;
      } else {
        row0[i] = SYM_HIDDEN;
      }
    }
    if (snap->turn_idx > 0U && snap->turn_idx < GAME_SEQ_LEN &&
        snap->last_user_choice != RPS_NONE) {
      row1[snap->turn_idx + 1U] = SYM_ARROW_RIGHT;
      row1[snap->turn_idx + 2U] =
          game_symbols_rps_to_char(snap->last_user_choice);
    }

    row0[12] = RPS_SYM_LEVEL;
    row0[13] = SYM_EMPTY;
    snprintf(tmp, sizeof(tmp), "%02u", (unsigned)(snap->level % 100U));
    row0[14] = (uint8_t)tmp[0];
    row0[15] = (uint8_t)tmp[1];

    app_format_money_4cols(snap->money, &row1[12]);
    break;

  case RPS_STATE_ROUND_WIN:
    snprintf(tmp, sizeof(tmp), "LV%02u CLEAR! +$%2lu",
             (unsigned)(snap->level % 100U),
             (unsigned long)(snap->last_reward % 100U));
    memcpy(row0, tmp, LCD_COLS);
    snprintf(tmp, sizeof(tmp), "W:%2u L:%2u       ",
             (unsigned)(snap->win_count % 100U),
             (unsigned)(snap->lose_count % 100U));
    memcpy(row1, tmp, LCD_COLS);
    app_format_money_4cols(snap->money, &row1[12]);
    break;

  case RPS_STATE_LOSE:
    if (snap->lose_reason == RPS_LOSE_TIMEOUT) {
      snprintf(tmp, sizeof(tmp), "TIME OUT!  LV%02u ",
               (unsigned)(snap->level % 100U));
      memcpy(row0, tmp, LCD_COLS);
    } else {
      snprintf(tmp, sizeof(tmp), "LOSE! W:%2u L:%2u ",
               (unsigned)(snap->win_count % 100U),
               (unsigned)(snap->lose_count % 100U));
      memcpy(row0, tmp, LCD_COLS);
    }
    app_format_earned_retry(snap->money, row1);
    break;
  }
}

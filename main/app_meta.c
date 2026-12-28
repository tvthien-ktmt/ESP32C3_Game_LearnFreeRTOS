#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "app_state.h"

static const char *TAG = "APP_META";

/* --------------------------------------------------------------------------
 * Quest Definitions (8 non-Slots games, $30 reward, +$50 on 3-streak)
 * -------------------------------------------------------------------------- */
#define QUEST_COUNT       8U
#define QUEST_REWARD      30U
#define QUEST_STREAK_BNS  50U
#define QUEST_MAX_GAMES   10U

typedef struct {
    const char *short_tag;
    const char *desc;
    uint16_t target;
} quest_def_t;

static const quest_def_t k_quests[QUEST_COUNT] = {
    {"DN", "DINO 200 STEPS",   200U}, /* QUEST_DINO_STEPS */
    {"RP", "RPS WIN 3 ROUNDS", 3U},   /* QUEST_RPS_WINS */
    {"RS", "RUSH 10 COINS",    10U},  /* QUEST_RUSH_COINS */
    {"SH", "SHOOT 5 COLUMNS",  5U},   /* QUEST_SHOOTER_COLS */
    {"FL", "FLAPPY 5 PIPES",   5U},   /* QUEST_FLAPPY_PIPES */
    {"ML", "MOLE HIT 20",      20U},  /* QUEST_MOLE_HITS */
    {"RH", "RHYTHM 15 BEATS",  15U},  /* QUEST_RHYTHM_BEATS */
    {"MM", "MEMORY 3 LEVELS",  3U},   /* QUEST_MEMORY_LEVELS */
};

/* --------------------------------------------------------------------------
 * Achievement Definitions (12 achievements, one-time reward)
 * -------------------------------------------------------------------------- */
typedef struct {
    const char *name;
    uint32_t target;
    uint32_t reward;
} ach_def_t;

static const ach_def_t k_achs[ACH_COUNT] = {
    {"FIRST GAME", 1U,   5U},
    {"DEDICATED",  10U,  10U},
    {"ADDICT",     100U, 50U},
    {"DINO 500",   500U, 50U},
    {"SHARPSHOOT", 10U,  20U},
    {"AVIATOR",    10U,  20U},
    {"GOLD MIND",  1U,   50U},
    {"ON BEAT",    30U,  30U},
    {"MOLE KING",  5U,   20U},
    {"JACKPOT",    1U,   30U},
    {"TYCOON",     500U, 20U},
    {"COLLECTOR",  3U,   100U},
};

/* --------------------------------------------------------------------------
 * Local UI State for Name Entry & Post-Game Banners
 * -------------------------------------------------------------------------- */
#define NAME_ALPHABET_LEN 36U
static const char k_alphabet[NAME_ALPHABET_LEN + 1U] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

static bool s_name_entry_active = false;
static uint8_t s_name_game_idx = 0U;
static uint8_t s_name_rank = 0U;
static uint8_t s_name_cursor = 0U;
static char s_name_buf[4] = "AAA";
static uint32_t s_name_score = 0U;

#define BANNER_QUEUE_CAP 4U

typedef struct {
    char row0[LCD_COLS];
    char row1[LCD_COLS];
} banner_item_t;

static banner_item_t s_banner_q[BANNER_QUEUE_CAP];
static uint8_t s_banner_head = 0U;
static uint8_t s_banner_tail = 0U;
static uint8_t s_banner_count = 0U;

static void set_banner(const char *r0, const char *r1)
{
    if (s_banner_count >= BANNER_QUEUE_CAP) {
        /* Drop oldest banner to make room for newest */
        s_banner_head = (uint8_t)((s_banner_head + 1U) % BANNER_QUEUE_CAP);
        s_banner_count--;
    }
    banner_item_t *slot = &s_banner_q[s_banner_tail];
    memset(slot->row0, SYM_EMPTY, LCD_COLS);
    memset(slot->row1, SYM_EMPTY, LCD_COLS);
    size_t l0 = strlen(r0);
    size_t l1 = strlen(r1);
    if (l0 > LCD_COLS) l0 = LCD_COLS;
    if (l1 > LCD_COLS) l1 = LCD_COLS;
    memcpy(slot->row0, r0, l0);
    memcpy(slot->row1, r1, l1);
    s_banner_tail = (uint8_t)((s_banner_tail + 1U) % BANNER_QUEUE_CAP);
    s_banner_count++;
}

static uint8_t char_to_alpha_idx(char c)
{
    for (uint8_t i = 0U; i < NAME_ALPHABET_LEN; i++) {
        if (k_alphabet[i] == c) {
            return i;
        }
    }
    return 0U;
}

static uint8_t pick_next_quest(uint8_t avoid_id)
{
    uint8_t next = (uint8_t)(esp_random() % QUEST_COUNT);
    if (next == avoid_id) {
        next = (uint8_t)((next + 1U) % QUEST_COUNT);
    }
    return next;
}

/* --------------------------------------------------------------------------
 * Save Defaults & Sanitization
 * -------------------------------------------------------------------------- */
void meta_init_defaults(console_save_t *save)
{
    for (uint8_t g = 0U; g < SAVE_GAME_SLOTS; g++) {
        save->high_scores[g] = 0U;
        for (uint8_t r = 0U; r < TOP3_SLOTS; r++) {
            save->top3[g][r].score = 0U;
            memcpy(save->top3[g][r].name, "---", 4U);
        }
    }
    memcpy(save->last_name, "AAA", 4U);
    save->ach_unlocked = 0U;
    save->memory_cleared = 0U;
    save->slots_jackpot = 0U;
    save->best_rhythm_combo = 0U;
    save->best_shooter_cols = 0U;
    save->best_flappy_pipes = 0U;
    save->best_dino_steps = 0U;
    save->skins_owned = 0U;
    save->skin_dino = 0U;
    save->skin_car = 0U;
    save->skin_bird = 0U;
    save->bgm_pack_owned = 0U;
    save->bgm_track = 0U;
    save->sfx_pack_owned = 0U;
    save->sfx_style = 0U;
    save->coin_double_ready = 0U;
    save->quest_id = 0U;
    save->quest_prev_id = 0xFFU;
    save->quest_games_left = QUEST_MAX_GAMES;
    save->quest_streak = 0U;
    save->quest_progress = 0U;
}

void meta_sanitize_save(console_save_t *save)
{
    if (save->last_name[0] == '\0') {
        memcpy(save->last_name, "AAA", 4U);
    }
    save->last_name[3] = '\0';
    for (uint8_t i = 0U; i < 3U; i++) {
        save->last_name[i] = k_alphabet[char_to_alpha_idx(save->last_name[i])];
    }
    for (uint8_t g = 0U; g < SAVE_GAME_SLOTS; g++) {
        for (uint8_t r = 0U; r < TOP3_SLOTS; r++) {
            save->top3[g][r].name[3] = '\0';
        }
    }
    save->skins_owned &= SKIN_BIT_ALL;
    save->skin_dino = (save->skins_owned & SKIN_BIT_DINO) ? (save->skin_dino ? 1U : 0U) : 0U;
    save->skin_car = (save->skins_owned & SKIN_BIT_CAR) ? (save->skin_car ? 1U : 0U) : 0U;
    save->skin_bird = (save->skins_owned & SKIN_BIT_BIRD) ? (save->skin_bird ? 1U : 0U) : 0U;
    save->bgm_pack_owned = save->bgm_pack_owned ? 1U : 0U;
    save->bgm_track = save->bgm_pack_owned ? (uint8_t)(save->bgm_track % 3U) : 0U;
    save->sfx_pack_owned = save->sfx_pack_owned ? 1U : 0U;
    save->sfx_style = save->sfx_pack_owned ? (uint8_t)(save->sfx_style % 2U) : 0U;
    save->coin_double_ready = save->coin_double_ready ? 1U : 0U;
    if (save->quest_id >= QUEST_COUNT) {
        save->quest_id = 0U;
    }
    if (save->quest_games_left == 0U || save->quest_games_left > QUEST_MAX_GAMES) {
        save->quest_games_left = QUEST_MAX_GAMES;
    }
}

/* --------------------------------------------------------------------------
 * Achievements
 * -------------------------------------------------------------------------- */
const char *meta_ach_name(uint8_t idx)
{
    return (idx < ACH_COUNT) ? k_achs[idx].name : "";
}

uint32_t meta_ach_target(uint8_t idx)
{
    return (idx < ACH_COUNT) ? k_achs[idx].target : 1U;
}

uint32_t meta_ach_reward(uint8_t idx)
{
    return (idx < ACH_COUNT) ? k_achs[idx].reward : 0U;
}

bool meta_ach_is_done(uint8_t idx)
{
    return (idx < ACH_COUNT) && ((g_app.save.ach_unlocked & (uint16_t)(1U << idx)) != 0U);
}

static uint8_t count_owned_skins(void)
{
    uint8_t c = 0U;
    if (g_app.save.skins_owned & SKIN_BIT_DINO) c++;
    if (g_app.save.skins_owned & SKIN_BIT_CAR)  c++;
    if (g_app.save.skins_owned & SKIN_BIT_BIRD) c++;
    return c;
}

uint32_t meta_ach_progress(uint8_t idx)
{
    const console_save_t *s = &g_app.save;
    switch ((ach_id_t)idx) {
    case ACH_FIRST_GAME:
    case ACH_PLAY_10:
    case ACH_PLAY_100:
        return s->games_played;
    case ACH_DINO_500:
        return (s->best_dino_steps > s->high_scores[3]) ? s->best_dino_steps : s->high_scores[3];
    case ACH_SHOOTER_10:
        return (s->best_shooter_cols > s->high_scores[2]) ? s->best_shooter_cols : s->high_scores[2];
    case ACH_FLAPPY_10:
        return (s->best_flappy_pipes > s->high_scores[7]) ? s->best_flappy_pipes : s->high_scores[7];
    case ACH_MEMORY_CLEAR:
        return s->memory_cleared ? 1U : 0U;
    case ACH_RHYTHM_30:
        return s->best_rhythm_combo;
    case ACH_MOLE_5:
        return s->high_scores[4];
    case ACH_SLOTS_777:
        return s->slots_jackpot ? 1U : 0U;
    case ACH_WALLET_500:
        return s->wallet_money;
    case ACH_ALL_SKINS:
        return count_owned_skins();
    default:
        return 0U;
    }
}

void meta_check_achievements(void)
{
    for (uint8_t i = 0U; i < ACH_COUNT; i++) {
        if (meta_ach_is_done(i)) {
            continue;
        }
        if (meta_ach_progress(i) >= k_achs[i].target) {
            g_app.save.ach_unlocked |= (uint16_t)(1U << i);
            uint32_t reward = k_achs[i].reward;
            app_wallet_add_raw(reward);
            app_request_save();
            char r0[24];
            char r1[24];
            snprintf(r0, sizeof(r0), "ACH! %s", k_achs[i].name);
            snprintf(r1, sizeof(r1), "REWARD: +$%lu", (unsigned long)reward);
            set_banner(r0, r1);
            app_play_sfx(SFX_ACHIEVEMENT);
            ESP_LOGI(TAG, "Achievement unlocked: %s (+$%lu)", k_achs[i].name, (unsigned long)reward);
        }
    }
}

void meta_on_stat_progress(ach_id_t ach_hint, uint32_t val)
{
    switch (ach_hint) {
    case ACH_DINO_500:
        if (val > g_app.save.best_dino_steps) g_app.save.best_dino_steps = val;
        break;
    case ACH_SHOOTER_10:
        if (val > g_app.save.best_shooter_cols) g_app.save.best_shooter_cols = val;
        break;
    case ACH_FLAPPY_10:
        if (val > g_app.save.best_flappy_pipes) g_app.save.best_flappy_pipes = val;
        break;
    case ACH_RHYTHM_30:
        if (val > g_app.save.best_rhythm_combo) g_app.save.best_rhythm_combo = val;
        break;
    case ACH_MEMORY_CLEAR:
        g_app.save.memory_cleared = 1U;
        break;
    case ACH_SLOTS_777:
        g_app.save.slots_jackpot = 1U;
        break;
    case ACH_FIRST_GAME:
    case ACH_PLAY_10:
    case ACH_PLAY_100:
    case ACH_MOLE_5:
    case ACH_WALLET_500:
    case ACH_ALL_SKINS:
    default:
        break;
    }
}

/* --------------------------------------------------------------------------
 * Rotating Quests
 * -------------------------------------------------------------------------- */
void meta_quest_add(quest_id_t qid, uint32_t delta)
{
    if (delta == 0U || g_app.save.quest_id != (uint8_t)qid) {
        return;
    }
    uint32_t next = (uint32_t)g_app.save.quest_progress + delta;
    uint16_t tgt = k_quests[g_app.save.quest_id].target;
    if (next >= tgt) {
        uint32_t reward = QUEST_REWARD;
        g_app.save.quest_streak++;
        char r0[24];
        char r1[24];
        if (g_app.save.quest_streak >= 3U) {
            reward += QUEST_STREAK_BNS;
            g_app.save.quest_streak = 0U;
            snprintf(r0, sizeof(r0), "QUEST x3 STREAK!");
        } else {
            snprintf(r0, sizeof(r0), "QUEST DONE! %s", k_quests[g_app.save.quest_id].short_tag);
        }
        snprintf(r1, sizeof(r1), "BONUS: +$%lu", (unsigned long)reward);
        set_banner(r0, r1);
        app_wallet_add_raw(reward);
        g_app.save.quest_prev_id = g_app.save.quest_id;
        g_app.save.quest_id = pick_next_quest(g_app.save.quest_prev_id);
        g_app.save.quest_progress = 0U;
        g_app.save.quest_games_left = QUEST_MAX_GAMES;
        app_request_save();
        app_play_sfx(SFX_WIN);
    } else {
        g_app.save.quest_progress = (uint16_t)next;
        app_request_save();
    }
}

void meta_quest_format_short(char out[12])
{
    uint8_t qid = g_app.save.quest_id % QUEST_COUNT;
    unsigned cur = (unsigned)(g_app.save.quest_progress % 1000U);
    unsigned tgt = (unsigned)(k_quests[qid].target % 1000U);
    snprintf(out, 12U, "%.2s:%u/%u", k_quests[qid].short_tag, cur, tgt);
}

void meta_quest_format_detail(char row0[LCD_COLS], char row1[LCD_COLS])
{
    uint8_t qid = g_app.save.quest_id % QUEST_COUNT;
    char tmp[24];
    memset(row0, SYM_EMPTY, LCD_COLS);
    memset(row1, SYM_EMPTY, LCD_COLS);

    size_t len = strlen(k_quests[qid].desc);
    if (len > LCD_COLS) len = LCD_COLS;
    memcpy(row0, k_quests[qid].desc, len);

    snprintf(tmp, sizeof(tmp), "%u/%u +$%u L:%u",
             (unsigned)(g_app.save.quest_progress % 1000U),
             (unsigned)(k_quests[qid].target % 1000U),
             (unsigned)QUEST_REWARD,
             (unsigned)(g_app.save.quest_games_left % 100U));
    size_t l1 = strlen(tmp);
    if (l1 > LCD_COLS) l1 = LCD_COLS;
    memcpy(row1, tmp, l1);
}

/* --------------------------------------------------------------------------
 * Game Lifecycle Hooks
 * -------------------------------------------------------------------------- */
void meta_on_game_start(game_mode_t mode)
{
    (void)mode;
}

void meta_on_game_end(game_mode_t mode, uint32_t score, bool is_win)
{
    uint8_t gidx = (mode >= GAME_MODE_RPS && mode <= GAME_MODE_SLOTS)
                       ? (uint8_t)(mode - GAME_MODE_RPS)
                       : 0xFFU;

    const bool run_over = !is_win ||
        (mode == GAME_MODE_MEMORY && g_app.game.mem.state == MEM_STATE_ALL_CLEAR);

    /* Consume 2x coin booster and rotate unfinished quest when a run finishes */
    if (run_over) {
        if (g_app.save.coin_double_ready) {
            g_app.save.coin_double_ready = 0U;
        }
        if (g_app.save.quest_games_left > 0U) {
            g_app.save.quest_games_left--;
            if (g_app.save.quest_games_left == 0U) {
                g_app.save.quest_prev_id = g_app.save.quest_id;
                g_app.save.quest_id = pick_next_quest(g_app.save.quest_prev_id);
                g_app.save.quest_progress = 0U;
                g_app.save.quest_games_left = QUEST_MAX_GAMES;
                g_app.save.quest_streak = 0U;
            }
        }
    }

    /* Update Top 3 for the 8 non-Slots games (skip duplicate score+name) */
    if (gidx < TOP3_GAME_COUNT && score > 0U && run_over) {
        top3_entry_t *board = g_app.save.top3[gidx];
        bool duplicate = false;
        for (int r = 0; r < (int)TOP3_SLOTS; r++) {
            if (board[r].score == score &&
                memcmp(board[r].name, g_app.save.last_name, 4U) == 0) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) {
            int insert_pos = -1;
            for (int r = 0; r < (int)TOP3_SLOTS; r++) {
                if (score > board[r].score) {
                    insert_pos = r;
                    break;
                }
            }
            if (insert_pos >= 0) {
                for (int r = (int)TOP3_SLOTS - 1; r > insert_pos; r--) {
                    board[r] = board[r - 1];
                }
                board[insert_pos].score = score;
                memcpy(board[insert_pos].name, g_app.save.last_name, 4U);

                s_name_entry_active = true;
                s_name_game_idx = gidx;
                s_name_rank = (uint8_t)insert_pos;
                s_name_cursor = 0U;
                s_name_score = score;
                memcpy(s_name_buf, g_app.save.last_name, 4U);
            }
        }
    }

    meta_check_achievements();
    app_request_save();
    app_flush_save_if_dirty();
}

/* --------------------------------------------------------------------------
 * Post-Game Banner & Top 3 Name Entry
 * -------------------------------------------------------------------------- */
bool meta_pop_banner(char row0[LCD_COLS], char row1[LCD_COLS])
{
    if (s_banner_count == 0U) {
        return false;
    }
    const banner_item_t *slot = &s_banner_q[s_banner_head];
    memcpy(row0, slot->row0, LCD_COLS);
    memcpy(row1, slot->row1, LCD_COLS);
    s_banner_head = (uint8_t)((s_banner_head + 1U) % BANNER_QUEUE_CAP);
    s_banner_count--;
    return true;
}

bool meta_has_pending_name_entry(void)
{
    return s_name_entry_active;
}

void meta_name_entry_input(const user_input_msg_t *msg)
{
    if (!s_name_entry_active) {
        return;
    }

    uint8_t idx = char_to_alpha_idx(s_name_buf[s_name_cursor]);
    if (msg->action == BTN_ACT_0) {
        idx = (uint8_t)((idx + NAME_ALPHABET_LEN - 1U) % NAME_ALPHABET_LEN);
        s_name_buf[s_name_cursor] = k_alphabet[idx];
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_1) {
        idx = (uint8_t)((idx + 1U) % NAME_ALPHABET_LEN);
        s_name_buf[s_name_cursor] = k_alphabet[idx];
        app_play_sfx(SFX_CLICK);
    } else if (msg->action == BTN_ACT_2) {
        s_name_cursor++;
        if (s_name_cursor >= 3U) {
            s_name_buf[3] = '\0';
            memcpy(g_app.save.last_name, s_name_buf, 4U);
            if (s_name_game_idx < TOP3_GAME_COUNT && s_name_rank < TOP3_SLOTS) {
                memcpy(g_app.save.top3[s_name_game_idx][s_name_rank].name, s_name_buf, 4U);
            }
            s_name_entry_active = false;
            app_request_save();
            app_flush_save_if_dirty();
            app_play_sfx(SFX_WIN);
        } else {
            app_play_sfx(SFX_HIT);
        }
    }
}

void meta_name_entry_render(lcd_frame_t *frame)
{
    char tmp[24];
    memset(frame->row, SYM_EMPTY, sizeof(frame->row));
    snprintf(tmp, sizeof(tmp), "TOP %u!   %5lu",
             (unsigned)(s_name_rank + 1U),
             (unsigned long)(s_name_score % 100000UL));
    size_t l = strlen(tmp);
    if (l > LCD_COLS) l = LCD_COLS;
    memcpy(frame->row[0], tmp, l);

    char c0 = s_name_buf[0];
    char c1 = s_name_buf[1];
    char c2 = s_name_buf[2];
    if (s_name_cursor == 0U) {
        snprintf(tmp, sizeof(tmp), "[%c] %c  %c   2:OK ", c0, c1, c2);
    } else if (s_name_cursor == 1U) {
        snprintf(tmp, sizeof(tmp), " %c [%c] %c   2:OK ", c0, c1, c2);
    } else {
        snprintf(tmp, sizeof(tmp), " %c  %c [%c]  2:OK ", c0, c1, c2);
    }
    memcpy(frame->row[1], tmp, LCD_COLS);
}

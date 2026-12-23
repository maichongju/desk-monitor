#define LOG_TAG "log"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/logger.h"
#include "logsave.h"
#include "place/tz.h"

/* ---- the lines kept across a reset: a ring of slots, each checked by itself ---- */

typedef struct {
    uint32_t seq;   /* from 1; 0 = empty */
    uint16_t len;
    uint16_t check;
    char     text[LOGSAVE_KEEP_SLOT - 8];
} slot_t;

static_assert(sizeof(slot_t) == LOGSAVE_KEEP_SLOT);

static void lock(const hal_lock_t *l)
{
    if (l != nullptr) {
        l->lock(l->ctx);
    }
}

static void unlock(const hal_lock_t *l)
{
    if (l != nullptr) {
        l->unlock(l->ctx);
    }
}

static size_t slots(const logsave_t *ls)
{
    return ls->cfg.keep != nullptr ? ls->cfg.keep_size / sizeof(slot_t) : 0;
}

/* Fletcher's sum, started off zero so that cleared memory does not pass. */
static uint16_t check_of(const slot_t *s)
{
    uint32_t a = 0x5A, b = 0xA5;
    const uint8_t head[] = {(uint8_t)s->seq, (uint8_t)(s->seq >> 8), (uint8_t)(s->seq >> 16), (uint8_t)(s->seq >> 24),
                            (uint8_t)s->len, (uint8_t)(s->len >> 8)};
    for (size_t i = 0; i < sizeof head; i++) {
        a = (a + head[i]) % 255;
        b = (b + a) % 255;
    }
    for (size_t i = 0; i < s->len; i++) {
        a = (a + (uint8_t)s->text[i]) % 255;
        b = (b + a) % 255;
    }
    return (uint16_t)(a | b << 8);
}

static bool good(const slot_t *s)
{
    return s->seq != 0 && s->len <= sizeof s->text && s->check == check_of(s);
}

static void keep(logsave_t *ls, const char *text, size_t len)
{
    size_t n = slots(ls);
    if (n == 0) {
        return;
    }
    slot_t *s = (slot_t *)ls->cfg.keep + ls->keep_seq % n;
    s->seq = 0;   /* a reset in between must not pass a half */
    s->len = (uint16_t)(len < sizeof s->text ? len : sizeof s->text);
    memcpy(s->text, text, s->len);
    s->seq = ++ls->keep_seq;
    s->check = check_of(s);
}

/* ---- gathering ---- */

/* Appends to the buffer that is filling; a line that does not fit is counted as lost. Under cfg.lock. */
static void push(logsave_t *ls, const char *line, size_t len)
{
    if (ls->used + len + 1 > ls->cfg.cap) {
        ls->lost++;
        return;
    }
    char *to = ls->cfg.lines[ls->active] + ls->used;
    memcpy(to, line, len);
    to[len] = '\n';
    ls->used += len + 1;
}

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

/* The length of a dotted IPv4 address starting at `s`, or 0. */
static size_t ipv4(const char *s)
{
    size_t at = 0;
    for (int part = 0; part < 4; part++) {
        size_t digits = 0;
        while (digits < 3 && is_digit(s[at])) {
            at++;
            digits++;
        }
        if (digits == 0 || (part < 3 && s[at++] != '.')) {
            return 0;
        }
    }
    return is_digit(s[at]) ? 0 : at;
}

/* The length of a MAC address starting at `s`, or 0. */
static size_t mac(const char *s)
{
    for (size_t i = 0; i < 17; i++) {
        bool ok = i % 3 == 2 ? s[i] == ':' || s[i] == '-' : isxdigit((unsigned char)s[i]) != 0;
        if (!ok) {
            return 0;
        }
    }
    return 17;
}

static bool starts(const char *s, const char *word)
{
    for (; *word != '\0'; s++, word++) {
        if (tolower((unsigned char)*s) != *word) {
            return false;
        }
    }
    return true;
}

/* Copies `text` without what must not be saved. Returns the length. */
static size_t scrub(char *to, size_t cap, const char *text)
{
    size_t n = 0;
    while (*text != '\0' && n + 1 < cap) {
        if (starts(text, "ssid") || starts(text, "password")) {
            int w = snprintf(to + n, cap - n, "%s ...", starts(text, "ssid") ? "ssid" : "password");
            n += w > 0 && (size_t)w < cap - n ? (size_t)w : 0;
            break;
        }
        size_t skip = mac(text);
        const char *with = "<mac>";
        if (skip == 0 && is_digit(*text) && (n == 0 || (!is_digit(to[n - 1]) && to[n - 1] != '.'))) {
            skip = ipv4(text);
            with = "<ip>";
        }
        if (skip != 0) {
            for (; *with != '\0' && n + 1 < cap; with++) {
                to[n++] = *with;
            }
            text += skip;
            continue;
        }
        if (*text == '?' && text[1] != '\0' && text[1] != ' ') {   /* the query of an address: it can hold the place */
            while (*text != '\0' && *text != ' ') {
                text++;
            }
            continue;
        }
        char c = *text++;
        to[n++] = c == '\n' || c == '\r' || c == '\x1b' ? ' ' : c;
    }
    to[n] = '\0';
    return n;
}

/* The date and time of a line, or the time since the start while the date is unknown. Under cfg.lock. */
static int stamp(const logsave_t *ls, char *to, size_t cap, uint32_t ms)
{
    if (ls->time_s <= 0) {
        return snprintf(to, cap, "+%lu.%03lu", (unsigned long)(ms / 1000), (unsigned long)(ms % 1000));
    }
    int64_t at = ls->time_s * 1000 + (int32_t)(ms - ls->time_ms);
    tz_time_t t;
    tz_split(at / 1000, &t);
    return snprintf(to, cap, "%04d-%02d-%02d %02d:%02d:%02d.%03d", t.year, t.month, t.day, t.hour, t.minute, t.second,
                    (int)(at % 1000));
}

void logsave_add(logsave_t *ls, hal_log_level_t level, uint32_t ms, const char *text)
{
    static const char LETTERS[] = {'E', 'W', 'I', 'D'};
    char clean[LOGSAVE_LINE_MAX], line[LOGSAVE_LINE_MAX];
    scrub(clean, sizeof clean, text);
    lock(ls->cfg.lock);
    if (ls->opts.on && (level != HAL_LOG_DEBUG || ls->opts.detail)) {
        int n = stamp(ls, line, sizeof line, ms);
        n += snprintf(line + n, sizeof line - (size_t)n, " %c %s", LETTERS[level <= HAL_LOG_DEBUG ? level : 3], clean);
        size_t len = (size_t)n < sizeof line ? (size_t)n : sizeof line - 1;
        push(ls, line, len);
        keep(ls, line, len);
        if (level == HAL_LOG_ERROR && !ls->urgent) {
            ls->urgent = true;
            ls->urgent_ms = ms;
        }
    }
    unlock(ls->cfg.lock);
}

static void sink_write(void *ctx, hal_log_level_t level, uint32_t ms, const char *tag, const char *msg)
{
    char text[LOGSAVE_LINE_MAX];
    snprintf(text, sizeof text, "%s: %s", tag, msg);
    logsave_add(ctx, level, ms, text);
}

hal_log_sink_t logsave_sink(logsave_t *ls)
{
    return (hal_log_sink_t){.ctx = ls, .write = sink_write};
}

/* The lines the last run left in the kept memory go into the buffer, oldest first. */
static void take_over(logsave_t *ls)
{
    const slot_t *s = ls->cfg.keep;
    size_t n = slots(ls);
    uint32_t newest = 0;
    for (size_t i = 0; i < n; i++) {
        if (good(&s[i]) && s[i].seq > newest) {
            newest = s[i].seq;
        }
    }
    if (newest == 0) {
        if (n != 0) {
            memset(ls->cfg.keep, 0, n * sizeof *s);
        }
        return;
    }
    static const char HEAD[] = "--- the last lines before the reset ---";
    static const char TAIL[] = "--- end of them ---";
    push(ls, HEAD, sizeof HEAD - 1);
    for (uint32_t seq = newest > n ? newest - (uint32_t)n + 1 : 1; seq <= newest; seq++) {
        const slot_t *slot = &s[(seq - 1) % n];
        if (slot->seq == seq && good(slot)) {
            push(ls, slot->text, slot->len);
        }
    }
    push(ls, TAIL, sizeof TAIL - 1);
    /* They stay in the kept memory until they are on the card; new lines go on after them. */
    ls->keep_seq = newest;
    ls->keep_old = newest;
}

static void forget_old(logsave_t *ls)
{
    slot_t *s = ls->cfg.keep;
    lock(ls->cfg.lock);
    for (size_t i = 0; i < slots(ls); i++) {
        if (s[i].seq <= ls->keep_old) {
            s[i].seq = 0;
        }
    }
    ls->keep_old = 0;
    unlock(ls->cfg.lock);
}

void logsave_init(logsave_t *ls, const logsave_cfg_t *cfg)
{
    *ls = (logsave_t){.cfg = *cfg, .opts = {.on = true, .limit = 5 * 1024 * 1024}};
    take_over(ls);
}

void logsave_set_options(logsave_t *ls, const logsave_options_t *opts)
{
    lock(ls->cfg.lock);
    ls->opts = *opts;
    if (!opts->on) {
        ls->used = 0;
        ls->lost = 0;
        ls->urgent = false;
    }
    unlock(ls->cfg.lock);
}

void logsave_set_time(logsave_t *ls, int64_t local_s, uint32_t now_ms)
{
    lock(ls->cfg.lock);
    ls->time_s = local_s;
    ls->time_ms = now_ms;
    unlock(ls->cfg.lock);
}

logsave_state_t logsave_state(const logsave_t *ls)
{
    return ls->state;
}

void logsave_info(const logsave_t *ls, logsave_info_t *out)
{
    lock(ls->cfg.lock);
    *out = ls->info;
    unlock(ls->cfg.lock);
}

void logsave_delete(logsave_t *ls)
{
    lock(ls->cfg.lock);
    ls->delete_wanted = true;
    unlock(ls->cfg.lock);
}

/* ---- files ---- */

bool logsave_parse_name(const char *name, uint32_t *seq, uint32_t *date)
{
    static const char DATE[] = "dddd-dd-dd";
    if (strncmp(name, "log-", 4) != 0) {
        return false;
    }
    uint32_t n = 0;
    for (int i = 4; i < 10; i++) {
        if (!is_digit(name[i])) {
            return false;
        }
        n = n * 10 + (uint32_t)(name[i] - '0');
    }
    if (name[10] != '-') {
        return false;
    }
    const char *rest = name + 11;
    uint32_t day = 0;
    if (strncmp(rest, "nodate", 6) == 0) {
        rest += 6;
    } else {
        for (size_t i = 0; i < sizeof DATE - 1; i++) {
            if (DATE[i] == 'd' ? !is_digit(rest[i]) : rest[i] != DATE[i]) {
                return false;
            }
            day = is_digit(rest[i]) ? day * 10 + (uint32_t)(rest[i] - '0') : day;
        }
        rest += sizeof DATE - 1;
    }
    if (strcmp(rest, ".txt") != 0) {
        return false;
    }
    *seq = n;
    *date = day;
    return true;
}

static void name_of(char *to, const logsave_file_t *f)
{
    if (f->date == 0) {
        snprintf(to, LOGSAVE_NAME_MAX, "log-%06u-nodate.txt", (unsigned)(f->seq % 1000000));
    } else {
        snprintf(to, LOGSAVE_NAME_MAX, "log-%06u-%04u-%02u-%02u.txt", (unsigned)(f->seq % 1000000),
                 (unsigned)(f->date / 10000 % 10000), (unsigned)(f->date / 100 % 100), (unsigned)(f->date % 100));
    }
}

static void see_date(logsave_t *ls, uint32_t date)
{
    if (date != 0) {
        uint32_t day = (date / 10000 * 372 + date / 100 % 100 * 31 + date % 100) % 1024;
        ls->days[day / 8] |= (uint8_t)(1u << day % 8);
    }
}

static uint32_t day_count(const logsave_t *ls)
{
    uint32_t n = 0;
    for (size_t i = 0; i < sizeof ls->days * 8; i++) {
        n += ls->days[i / 8] >> i % 8 & 1;
    }
    return n;
}

static void count_file(void *user, const char *name, uint64_t size)
{
    logsave_t *ls = user;
    logsave_file_t f = {.size = size};
    if (!logsave_parse_name(name, &f.seq, &f.date)) {
        return;
    }
    ls->total += size;
    see_date(ls, f.date);
    if (f.seq >= ls->latest.seq) {
        ls->latest = f;
    }
}

/* Adds up the log files again. The numbers never go back, also when the newest file is gone. */
static bool scan(logsave_t *ls)
{
    uint32_t seq = ls->latest.seq;
    ls->total = 0;
    ls->latest = (logsave_file_t){};
    memset(ls->days, 0, sizeof ls->days);
    bool ok = ls->cfg.fs->list(ls->cfg.fs->ctx, count_file, ls);
    if (ls->latest.seq < seq) {
        ls->latest = (logsave_file_t){.seq = seq};
    }
    ls->size_ms = 0;   /* the free space changed too */
    return ok;
}

typedef struct {
    uint32_t       skip;
    bool           found;
    logsave_file_t oldest;
    char           name[LOGSAVE_NAME_MAX];
} oldest_t;

static void find_oldest(void *user, const char *name, uint64_t size)
{
    oldest_t *o = user;
    logsave_file_t f = {.size = size};
    if (!logsave_parse_name(name, &f.seq, &f.date) || f.seq == o->skip || (o->found && f.seq >= o->oldest.seq)) {
        return;
    }
    o->found = true;
    o->oldest = f;
    snprintf(o->name, sizeof o->name, "%s", name);
}

/* Removes the oldest log file, never the one being written. False when there is none to remove. */
static bool remove_oldest(logsave_t *ls)
{
    const hal_logfs_t *fs = ls->cfg.fs;
    oldest_t o = {.skip = ls->have ? ls->current.seq : 0};
    if (!fs->list(fs->ctx, find_oldest, &o) || !o.found || !fs->remove(fs->ctx, o.name)) {
        return false;
    }
    ls->total -= o.oldest.size < ls->total ? o.oldest.size : ls->total;
    return true;
}

static void enter(logsave_t *ls, logsave_state_t state)
{
    if (ls->state == state) {
        return;
    }
    ls->state = state;
    if (state == LOGSAVE_NO_CARD) {
        LOG_W("no card: the log is not saved");
    } else if (state == LOGSAVE_FULL) {
        LOG_W("the card is nearly full: the log is not saved");
    } else if (state == LOGSAVE_FAILED) {
        LOG_W("the card could not be written");
    } else if (state == LOGSAVE_SAVING) {
        LOG_I("saving the log to the card");
    }
}

static void drop_card(logsave_t *ls, uint32_t now_ms)
{
    ls->cfg.fs->close(ls->cfg.fs->ctx);
    ls->open = false;
    ls->have = false;
    ls->tried = true;
    ls->tried_ms = now_ms;
}

/* Opens the card and looks at what is on it. */
static bool ready(logsave_t *ls, uint32_t now_ms, bool force)
{
    const hal_logfs_t *fs = ls->cfg.fs;
    if (ls->open) {
        return true;
    }
    if (force || (ls->tried && (!ls->had_card || now_ms - ls->tried_ms < LOGSAVE_RETRY_MS))) {
        return false;
    }
    ls->tried = true;
    ls->tried_ms = now_ms;
    ls->have = false;
    if (!fs->open(fs->ctx)) {
        enter(ls, LOGSAVE_NO_CARD);
        return false;
    }
    ls->had_card = true;
    if (!scan(ls)) {
        drop_card(ls, now_ms);
        enter(ls, LOGSAVE_FAILED);
        return false;
    }
    ls->open = true;
    ls->space_ms = now_ms - LOGSAVE_SPACE_MS;
    return true;
}

/* False while the card has no room. Old files make room, unless all are kept. */
static bool has_room(logsave_t *ls, const logsave_options_t *opts, uint32_t now_ms)
{
    const hal_logfs_t *fs = ls->cfg.fs;
    bool full = ls->state == LOGSAVE_FULL;
    if (now_ms - ls->space_ms < (full ? LOGSAVE_RETRY_MS : LOGSAVE_SPACE_MS)) {
        return !full;
    }
    ls->space_ms = now_ms;
    uint64_t total = 0, free_bytes = 0;
    bool     removed = false, room = true;
    while (room && fs->space(fs->ctx, &total, &free_bytes) && free_bytes < ls->cfg.reserve) {
        room = !opts->keep_all && remove_oldest(ls);
        removed = removed || room;
    }
    if (removed) {
        (void)scan(ls);
    }
    return room;
}

/* Settles which file the next `n` bytes go to. */
static void choose(logsave_t *ls, const logsave_options_t *opts, uint32_t today, size_t n)
{
    const hal_logfs_t *fs = ls->cfg.fs;
    uint64_t part = opts->keep_all ? LOGSAVE_PART_MAX : opts->limit / 8;
    part = part > LOGSAVE_PART_MAX ? LOGSAVE_PART_MAX : part < LOGSAVE_PART_MIN ? LOGSAVE_PART_MIN : part;

    if (ls->have && today != 0 && ls->current.date == 0) {   /* the time has come: the file takes its date */
        char from[LOGSAVE_NAME_MAX], to[LOGSAVE_NAME_MAX];
        logsave_file_t dated = ls->current;
        dated.date = today;
        name_of(from, &ls->current);
        name_of(to, &dated);
        if (fs->rename(fs->ctx, from, to)) {
            ls->current = dated;
            see_date(ls, today);
        }
    }
    if (!ls->have && today != 0 && ls->latest.date == today) {   /* today's file goes on after a restart */
        ls->current = ls->latest;
        ls->have = true;
    }
    if (ls->have && (today == 0 || ls->current.date == today) && (ls->current.size == 0 || ls->current.size + n <= part)) {
        return;
    }
    uint32_t last = ls->have ? ls->current.seq : ls->latest.seq;
    ls->current = (logsave_file_t){.seq = last + 1, .date = today};
    ls->have = true;
}

static bool put(logsave_t *ls, const char *data, size_t n)
{
    char name[LOGSAVE_NAME_MAX];
    name_of(name, &ls->current);
    if (!ls->cfg.fs->append(ls->cfg.fs->ctx, name, data, n)) {
        return false;
    }
    ls->current.size += n;
    ls->total += n;
    see_date(ls, ls->current.date);
    return true;
}

static void write_due(logsave_t *ls, uint32_t now_ms, bool force)
{
    lock(ls->cfg.lock);
    logsave_options_t opts = ls->opts;
    bool due = ls->used > 0 && (force || ls->used >= ls->cfg.cap / 2 || now_ms - ls->wrote_ms >= LOGSAVE_FLUSH_MS ||
                                (ls->urgent && now_ms - ls->urgent_ms >= LOGSAVE_URGENT_MS));
    int64_t time_s = ls->time_s > 0 ? ls->time_s + (int32_t)(now_ms - ls->time_ms) / 1000 : 0;
    unlock(ls->cfg.lock);
    if (!opts.on) {
        ls->state = ls->tried && !ls->open ? ls->state : LOGSAVE_OFF;
        return;
    }
    if (ls->state == LOGSAVE_OFF) {
        ls->state = LOGSAVE_WAITING;
    }
    if (!due || !ls->open) {
        return;
    }
    if (!has_room(ls, &opts, now_ms)) {
        enter(ls, LOGSAVE_FULL);
        lock(ls->cfg.lock);
        ls->used = 0;   /* nothing waits for room that may never come */
        ls->urgent = false;
        unlock(ls->cfg.lock);
        return;
    }

    lock(ls->cfg.lock);
    const char *data = ls->cfg.lines[ls->active];
    size_t      n = ls->used;
    uint32_t    lost = ls->lost;
    ls->active = 1 - ls->active;
    ls->used = 0;
    ls->lost = 0;
    ls->urgent = false;
    unlock(ls->cfg.lock);
    ls->wrote_ms = now_ms;

    uint32_t today = 0;
    if (time_s > 0) {
        tz_time_t t;
        tz_split(time_s, &t);
        today = (uint32_t)(t.year * 10000 + t.month * 100 + t.day);
    }
    choose(ls, &opts, today, n);
    bool removed = false;
    while (!opts.keep_all && ls->total + n > opts.limit && remove_oldest(ls)) {
        removed = true;
    }
    if (removed) {
        (void)scan(ls);
    }
    char note[40];
    int  m = lost != 0 ? snprintf(note, sizeof note, "(%lu lines lost)\n", (unsigned long)lost) : 0;
    if ((m > 0 && !put(ls, note, (size_t)m)) || !put(ls, data, n)) {
        drop_card(ls, now_ms);
        enter(ls, LOGSAVE_FAILED);
        return;
    }
    if (ls->keep_old != 0) {
        forget_old(ls);
    }
    enter(ls, LOGSAVE_SAVING);
}

/* What logsave_delete() asked for. */
static void delete_all(logsave_t *ls)
{
    lock(ls->cfg.lock);
    bool wanted = ls->delete_wanted;
    ls->delete_wanted = false;
    unlock(ls->cfg.lock);
    if (!wanted || !ls->open) {
        return;
    }
    uint32_t last = ls->have && ls->current.seq > ls->latest.seq ? ls->current.seq : ls->latest.seq;
    ls->have = false;
    while (remove_oldest(ls)) {
    }
    ls->latest.seq = last;   /* the next file is a new one */
    (void)scan(ls);
}

static void publish(logsave_t *ls, uint32_t now_ms)
{
    const hal_logfs_t *fs = ls->cfg.fs;
    if (!ls->open) {
        ls->size = ls->free = 0;
        ls->size_ms = 0;
    } else if (ls->size_ms == 0 || now_ms - ls->size_ms >= LOGSAVE_SPACE_MS) {
        ls->size_ms = now_ms != 0 ? now_ms : 1;
        if (!fs->space(fs->ctx, &ls->size, &ls->free)) {
            ls->size = ls->free = 0;
        }
    }
    logsave_info_t info = {.looked = ls->tried, .card = ls->open, .state = ls->state, .used = ls->open ? ls->total : 0,
                           .days = ls->open ? day_count(ls) : 0, .size = ls->size, .free = ls->free};
    lock(ls->cfg.lock);
    ls->info = info;
    unlock(ls->cfg.lock);
}

void logsave_run(logsave_t *ls, uint32_t now_ms)
{
    lock(ls->cfg.writer);
    (void)ready(ls, now_ms, false);
    delete_all(ls);
    write_due(ls, now_ms, false);
    publish(ls, now_ms);
    unlock(ls->cfg.writer);
}

void logsave_flush(logsave_t *ls, uint32_t now_ms)
{
    lock(ls->cfg.writer);
    write_due(ls, now_ms, true);   /* nothing is opened for this */
    unlock(ls->cfg.writer);
}

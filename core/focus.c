#include "focus.h"

#include <stdio.h>

static const int presets[FOCUS_PRESET_COUNT] = {15, 25, 45, 60};

static int clamp_minutes(int minutes)
{
    if (minutes < FOCUS_MIN_MINUTES) {
        return FOCUS_MIN_MINUTES;
    }
    return minutes > FOCUS_MAX_MINUTES ? FOCUS_MAX_MINUTES : minutes;
}

int focus_preset(int index)
{
    return index >= 0 && index < FOCUS_PRESET_COUNT ? presets[index] : 0;
}

void focus_init(focus_t *f, int minutes)
{
    *f = (focus_t){.state = FOCUS_IDLE, .minutes = clamp_minutes(minutes), .end_minute = -1};
}

void focus_set_minutes(focus_t *f, int minutes)
{
    if (f->state == FOCUS_IDLE) {
        f->minutes = clamp_minutes(minutes);
    }
}

void focus_toggle(focus_t *f, uint32_t now_ms)
{
    switch (f->state) {
    case FOCUS_IDLE:
        f->remaining_ms = (uint32_t)f->minutes * 60'000u;
        f->last_ms = now_ms;
        f->state = FOCUS_RUNNING;
        f->done = false;
        break;
    case FOCUS_RUNNING:
        (void)focus_tick(f, now_ms);
        if (f->state == FOCUS_RUNNING) {
            f->state = FOCUS_PAUSED;
        }
        break;
    case FOCUS_PAUSED:
        f->last_ms = now_ms;
        f->state = FOCUS_RUNNING;
        break;
    }
}

void focus_stop(focus_t *f)
{
    f->state = FOCUS_IDLE;
    f->remaining_ms = 0;
}

void focus_dismiss(focus_t *f)
{
    f->done = false;
}

bool focus_tick(focus_t *f, uint32_t now_ms)
{
    if (f->state != FOCUS_RUNNING) {
        return false;
    }
    uint32_t elapsed = now_ms - f->last_ms;   /* unsigned: correct across the wrap of the millisecond clock */
    if (elapsed >= f->remaining_ms) {
        f->state = FOCUS_IDLE;
        f->remaining_ms = 0;
        f->done = true;
        return true;
    }
    f->remaining_ms -= elapsed;
    f->last_ms = now_ms;
    return false;
}

void focus_track_end(focus_t *f, int now_minute)
{
    constexpr int DAY = 24 * 60;
    if (f->state != FOCUS_RUNNING || now_minute < 0) {
        f->end_minute = -1;
        return;
    }
    int end = (now_minute + focus_minutes_left(f)) % DAY;
    int off = (end - f->end_minute + DAY) % DAY;
    if (f->end_minute < 0 || (off > 1 && off < DAY - 1)) {
        f->end_minute = (int16_t)end;
    }
}

int focus_minutes_left(const focus_t *f)
{
    return (focus_seconds(f) + 59) / 60;
}

bool focus_running(const focus_t *f)
{
    return f->state == FOCUS_RUNNING;
}

int focus_seconds(const focus_t *f)
{
    if (f->state == FOCUS_IDLE) {
        return f->minutes * 60;
    }
    return (int)((f->remaining_ms + 999u) / 1000u);
}

void focus_fmt(char *buf, size_t cap, int seconds)
{
    if (seconds < 0) {
        seconds = 0;
    }
    snprintf(buf, cap, "%02d:%02d", seconds / 60, seconds % 60);
}

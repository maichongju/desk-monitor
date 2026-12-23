#include "usage_presets.h"

constexpr int64_t HOUR = 3600;
constexpr int64_t DAY = 24 * HOUR;

const char *usage_preset_name(int index)
{
    static const char *const NAMES[USAGE_PRESET_COUNT] = {"usual", "nearly full", "one service", "reset passed", "old", "none"};
    return index >= 0 && index < USAGE_PRESET_COUNT ? NAMES[index] : "?";
}

static usage_service_t service(int64_t read_at, int session, int64_t session_reset, int week, int64_t week_reset)
{
    return (usage_service_t){.have = true,
                             .read_at = read_at,
                             .session = {true, (uint8_t)session, session_reset},
                             .week = {true, (uint8_t)week, week_reset}};
}

bool usage_preset_fill(int index, int64_t now, usage_rec_t *rec)
{
    if (index < 0 || index >= 5) {
        return false;
    }
    *rec = (usage_rec_t){.sent_at = now};
    usage_service_t *claude = &rec->service[USAGE_CLAUDE], *codex = &rec->service[USAGE_CODEX];
    /* Four days of Claude's week are gone, so 61 percent does not last to its end. */
    *claude = service(now, 14, now + 4 * HOUR + 12 * 60, 61, now + 3 * DAY - HOUR);
    *codex = service(now, 27, now + 2 * HOUR + 7 * 60, 38, now + 4 * DAY + 3 * HOUR);
    switch (index) {
    case 1:
        claude->session.pct = 88;
        codex->week.pct = 93;
        break;
    case 2:
        *codex = (usage_service_t){};
        break;
    case 3:
        codex->session.resets_at = now - 60;
        break;
    case 4:
        claude->read_at = codex->read_at = now - 2 * HOUR - 45 * 60;
        codex->session.resets_at = now - 20 * 60;
        break;
    default:
        break;
    }
    return true;
}

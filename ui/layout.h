/* The screen and the space the pages share. Every page takes its size from here, so a change is made in one place. */
#ifndef LAYOUT_H
#define LAYOUT_H

#include <stdint.h>

constexpr int LAYOUT_SCREEN_W = 1280;
constexpr int LAYOUT_SCREEN_H = 452;

/* ---- the grid of docs/v2-guide.md, section 2 ---- */

typedef struct {
    int16_t x, y, w, h;
} layout_rect_t;

constexpr int GRID_MARGIN = 16;        /* left, right and bottom */
constexpr int GRID_TOP_HOME = 16;      /* the top edge of the blocks on Home */
constexpr int GRID_TOP = 60;           /* and under the title bar; without it they start where Home's do */
constexpr int GRID_BOTTOM = 436;       /* every column ends here */
constexpr int GRID_RIGHT = 1264;
constexpr int GRID_W = GRID_RIGHT - GRID_MARGIN;
constexpr int GRID_H = GRID_BOTTOM - GRID_TOP;
constexpr int GRID_TITLE_H = 44;       /* the title bar: the room above the blocks */

constexpr int GRID_GAP = 14;           /* between blocks */
constexpr int GRID_TILE_GAP = 10;      /* between tiles: small blocks of one kind */
constexpr int GRID_UNIT_GAP = 12;      /* between the printer's filament units */

constexpr int GRID_BLOCK_RADIUS = 26;
constexpr int GRID_TILE_RADIUS = 22;
constexpr int GRID_CONTROL_RADIUS = 16;
constexpr int GRID_ROW_RADIUS = 14;    /* a list row */

constexpr int GRID_PAD_X = 22;         /* inside a block; 20 to 24 is allowed */
constexpr int GRID_PAD_Y = 18;         /* 16 to 18 */

/* Touch: the least height of anything that can be tapped, and the usual ones. */
constexpr int GRID_TOUCH_MIN = 48;
constexpr int GRID_BUTTON_H = 52;
constexpr int GRID_SETTINGS_NAME_H = 62;
constexpr int GRID_KEY_H = 66;

/* The blocks that are the same everywhere: Home, and the screens that keep the title bar over them whatever the "Top
 * bar" switch says (Settings, its smaller screens, "Edit stocks", "Add stock", the printer's warnings and setup). */
constexpr layout_rect_t GRID_PAGE = {16, 60, 1248, 376};            /* one block over a whole screen */

constexpr layout_rect_t GRID_HOME_NOW = {16, 16, 486, 420};
constexpr layout_rect_t GRID_HOME_TOP_ROW = {516, 16, 748, 236};
constexpr layout_rect_t GRID_HOME_BOTTOM_ROW = {516, 266, 748, 170};
constexpr int GRID_HOME_TOP_FIRST_W = 440;  /* the PC or the next days, with the stocks beside them */

constexpr int GRID_FLIGHTS_ROW_H = 48;
constexpr int GRID_SYSTEM_W3 = 319;         /* CPU, GPU and memory: three columns, the last a pixel narrower, */
constexpr int GRID_SYSTEM_W2 = 485;         /* or two without a GPU */

constexpr layout_rect_t GRID_PRINTER_WARNING = {16, 60, 908, 376};
constexpr layout_rect_t GRID_PRINTER_WARNING_QR = {938, 60, 326, 376};
constexpr layout_rect_t GRID_PRINTER_SETUP_QR = {16, 60, 326, 376};
constexpr layout_rect_t GRID_PRINTER_SETUP = {356, 60, 908, 376};

constexpr layout_rect_t GRID_SETTINGS_NAMES = {16, 60, 300, 376};
constexpr layout_rect_t GRID_SETTINGS_CONTROLS = {330, 60, 934, 376};

constexpr layout_rect_t GRID_MENU = {16, 12, 1248, 292};

/* The blocks of the pages that can stand with the title bar over them or without it. Tiles in a row are placed from the
 * first one with the gap above. */
typedef struct {
    layout_rect_t page;                 /* one block over the whole page */
    layout_rect_t weather_now, weather_chart;
    layout_rect_t weather_day;          /* the first of five */
    layout_rect_t weather_side;         /* the first of three, downwards, */
    int16_t       weather_side_gap;     /* this far apart */
    layout_rect_t stocks_detail;
    layout_rect_t stocks_periods;       /* the row of five tiles */
    layout_rect_t stocks_list;          /* the room of the stock tiles */
    layout_rect_t system_main, system_disks, system_network;
    layout_rect_t printer_picture, printer_progress, printer_filament, printer_temperatures;
    layout_rect_t printer_ready, printer_units;   /* nothing printing and several units: these two */
    layout_rect_t flights_radar, flights_plane, flights_list;
} layout_grid_t;

static inline const layout_grid_t *layout_grid(bool bar)
{
    static const layout_grid_t GRIDS[2] = {
        [true] = {
            .page = {16, 60, 1248, 376},
            .weather_now = {16, 60, 300, 376}, .weather_chart = {330, 60, 690, 236}, .weather_day = {330, 310, 130, 126},
            .weather_side = {1034, 60, 230, 116}, .weather_side_gap = GRID_GAP,
            .stocks_detail = {16, 60, 762, 270}, .stocks_periods = {16, 344, 762, 92}, .stocks_list = {792, 60, 472, 376},
            .system_main = {16, 60, 984, 376}, .system_disks = {1014, 60, 250, 240}, .system_network = {1014, 314, 250, 122},
            .printer_picture = {16, 60, 300, 376}, .printer_progress = {330, 60, 690, 223},
            .printer_filament = {330, 297, 690, 139}, .printer_temperatures = {1034, 60, 230, 376},
            .printer_ready = {16, 60, 290, 376}, .printer_units = {320, 60, 944, 376},
            .flights_radar = {16, 60, 374, 376}, .flights_plane = {404, 60, 860, 150}, .flights_list = {404, 224, 860, 212},
        },
        [false] = {
            .page = {16, 16, 1248, 420},
            .weather_now = {16, 16, 300, 420}, .weather_chart = {330, 16, 690, 280}, .weather_day = {330, 310, 130, 126},
            .weather_side = {1034, 16, 230, 130}, .weather_side_gap = GRID_GAP + 1,
            .stocks_detail = {16, 16, 762, 314}, .stocks_periods = {16, 344, 762, 92}, .stocks_list = {792, 16, 472, 420},
            .system_main = {16, 16, 984, 420}, .system_disks = {1014, 16, 250, 284}, .system_network = {1014, 314, 250, 122},
            .printer_picture = {16, 16, 300, 420}, .printer_progress = {330, 16, 690, 267},
            .printer_filament = {330, 297, 690, 139}, .printer_temperatures = {1034, 16, 230, 420},
            .printer_ready = {16, 16, 290, 420}, .printer_units = {320, 16, 944, 420},
            .flights_radar = {16, 16, 418, 420}, .flights_plane = {448, 16, 816, 150}, .flights_list = {448, 180, 816, 256},
        },
    };
    return &GRIDS[bar];
}

#endif

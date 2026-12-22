/* The screen and the space the pages share. Every page takes its size from here, so a change is made in one place. */
#ifndef LAYOUT_H
#define LAYOUT_H

#include <stdint.h>

constexpr int LAYOUT_SCREEN_W = 1280;
constexpr int LAYOUT_SCREEN_H = 452;
constexpr int LAYOUT_BAR_H = 40;                                  /* the top bar, over the top of the screen */
constexpr int LAYOUT_AREA_H = LAYOUT_SCREEN_H - LAYOUT_BAR_H;     /* what is left under the bar */
constexpr int LAYOUT_MARGIN = 36;                                 /* left and right, and the bar's own padding */
constexpr int LAYOUT_EDGE = 10;                                   /* the gap above and below a page's content */
constexpr int LAYOUT_CONTENT_H = LAYOUT_AREA_H - 2 * LAYOUT_EDGE; /* the tallest a column or pane can be */

/* ---- version 2: the grid of docs/v2-guide.md, section 2. The numbers above are version 1's and go with its last page. ---- */

typedef struct {
    int16_t x, y, w, h;
} layout_rect_t;

constexpr int GRID_MARGIN = 16;        /* left, right and bottom */
constexpr int GRID_TOP_HOME = 16;      /* the top edge of the blocks on Home */
constexpr int GRID_TOP = 60;           /* and on every other page, under the title bar */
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

/* The blocks of each page. Tiles in a row are placed from the first one with the gap above. */
constexpr layout_rect_t GRID_PAGE = {16, 60, 1248, 376};            /* one block over a whole page */

constexpr layout_rect_t GRID_HOME_NOW = {16, 16, 486, 420};
constexpr layout_rect_t GRID_HOME_TOP_ROW = {516, 16, 748, 236};
constexpr layout_rect_t GRID_HOME_BOTTOM_ROW = {516, 266, 748, 170};
constexpr int GRID_HOME_TOP_FIRST_W = 440;  /* the PC or the next days, with the stocks beside them */

constexpr layout_rect_t GRID_WEATHER_NOW = {16, 60, 300, 376};
constexpr layout_rect_t GRID_WEATHER_CHART = {330, 60, 690, 236};
constexpr layout_rect_t GRID_WEATHER_DAY = {330, 310, 130, 126};    /* the first of five */
constexpr layout_rect_t GRID_WEATHER_SIDE = {1034, 60, 230, 116};   /* the first of three, downwards */

constexpr layout_rect_t GRID_STOCKS_DETAIL = {16, 60, 762, 270};
constexpr layout_rect_t GRID_STOCKS_PERIODS = {16, 344, 762, 92};   /* the row of five tiles */
constexpr layout_rect_t GRID_STOCKS_LIST = {792, 60, 472, 376};     /* the room of the stock tiles */

/* CPU, GPU and memory: three columns of 319, the last a pixel narrower, or two of 485 without a GPU. */
constexpr layout_rect_t GRID_SYSTEM_MAIN = {16, 60, 984, 376};
constexpr int GRID_SYSTEM_W3 = 319;
constexpr int GRID_SYSTEM_W2 = 485;
constexpr layout_rect_t GRID_SYSTEM_DISKS = {1014, 60, 250, 240};
constexpr layout_rect_t GRID_SYSTEM_NETWORK = {1014, 314, 250, 122};

constexpr layout_rect_t GRID_PRINTER_PICTURE = {16, 60, 300, 376};
constexpr layout_rect_t GRID_PRINTER_PROGRESS = {330, 60, 690, 223};
constexpr layout_rect_t GRID_PRINTER_FILAMENT = {330, 297, 690, 139};
constexpr layout_rect_t GRID_PRINTER_TEMPERATURES = {1034, 60, 230, 376};
constexpr layout_rect_t GRID_PRINTER_READY = {16, 60, 290, 376};      /* nothing printing and several units: these two */
constexpr layout_rect_t GRID_PRINTER_UNITS = {320, 60, 944, 376};     /* the room of their tiles */
constexpr layout_rect_t GRID_PRINTER_WARNING = {16, 60, 908, 376};
constexpr layout_rect_t GRID_PRINTER_WARNING_QR = {938, 60, 326, 376};
constexpr layout_rect_t GRID_PRINTER_SETUP_QR = {16, 60, 326, 376};
constexpr layout_rect_t GRID_PRINTER_SETUP = {356, 60, 908, 376};

constexpr layout_rect_t GRID_FLIGHTS_RADAR = {16, 60, 374, 376};
constexpr layout_rect_t GRID_FLIGHTS_PLANE = {404, 60, 860, 150};
constexpr layout_rect_t GRID_FLIGHTS_LIST = {404, 224, 860, 212};
constexpr int GRID_FLIGHTS_ROW_H = 48;

constexpr layout_rect_t GRID_SETTINGS_NAMES = {16, 60, 300, 376};
constexpr layout_rect_t GRID_SETTINGS_CONTROLS = {330, 60, 934, 376};

constexpr layout_rect_t GRID_MENU = {16, 12, 1248, 292};

#endif

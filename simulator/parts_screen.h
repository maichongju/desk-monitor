/* The parts screen (--parts n): every shared part of version 2 in every look, on numbered sheets, for comparing with the
 * mockup and for looking at a change to a part. For testing only; it is not in the firmware. */
#ifndef PARTS_SCREEN_H
#define PARTS_SCREEN_H

constexpr int PARTS_SHEETS = 14;

/* Shows a sheet on the active screen in place of the one before. */
void parts_screen_show(int sheet);
const char *parts_screen_name(int sheet);

/* Once a second: the charts, rings and numbers of the sheet move on, as they do on a real page, and on two sheets a block
 * changes its look. */
void parts_screen_tick(void);

#endif

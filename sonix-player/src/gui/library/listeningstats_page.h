#ifndef LISTENINGSTATS_PAGE_H
#define LISTENINGSTATS_PAGE_H

#include "lvgl/lvgl.h"
#include "src/gui/shell/gui.h"

extern lv_obj_t *listeningstats_screen;
extern lv_obj_t *listeningrecap_screen;

void listeningstats_page_init(gui_config_t *cfg);
void listeningstats_page_open(void);

#endif /* LISTENINGSTATS_PAGE_H */

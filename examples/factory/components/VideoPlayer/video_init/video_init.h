#pragma once
#include "factory/board.h"

#ifdef __cplusplus
extern "C" {
#endif

void video_player_start(lv_display_t *display);
void init_video_ui_screen(lv_obj_t *parent);
void video_player_stop(void);
void video_player_suspend(void);
void video_player_resume(lv_display_t *display);
bool video_player_shutdown(void);

#ifdef __cplusplus
}
#endif

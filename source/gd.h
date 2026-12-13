#pragma once
#include <stdint.h>
#include <stdbool.h>
uintptr_t required_export(const char *);
void gd_keyboard_request(bool open);
bool gd_dialog(void);
void gd_key(int key);
void save_owned(const char *file,char *data);
void saves_init(void);
void saves_flush(void);
void gd_audio_warmup(void);
void gd_music_tick(void);
void levels_init(void);
void levels_tick(void);
const char *github_status(void);
bool gd_network_available(void);
void trophies_init(void);
void trophies_tick(unsigned frame);
const char *trophies_status(void);

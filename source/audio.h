#ifndef GD_AUDIO_H
#define GD_AUDIO_H

#include <falso_jni/FalsoJNI.h>
#include <stdarg.h>

enum {
    AUDIO_PRELOAD_MUSIC = 100, AUDIO_PLAY_MUSIC, AUDIO_STOP_MUSIC,
    AUDIO_PAUSE_MUSIC, AUDIO_RESUME_MUSIC, AUDIO_REWIND_MUSIC,
    AUDIO_SEEK_MUSIC, AUDIO_MUSIC_PLAYING, AUDIO_GET_MUSIC_VOLUME,
    AUDIO_SET_MUSIC_VOLUME, AUDIO_PRELOAD_EFFECT, AUDIO_UNLOAD_EFFECT,
    AUDIO_PLAY_EFFECT, AUDIO_PAUSE_EFFECT, AUDIO_RESUME_EFFECT, AUDIO_STOP_EFFECT,
    AUDIO_PAUSE_EFFECTS, AUDIO_RESUME_EFFECTS, AUDIO_STOP_EFFECTS,
    AUDIO_GET_EFFECT_VOLUME, AUDIO_SET_EFFECT_VOLUME, AUDIO_END,
};

void gd_audio_void(jmethodID id, va_list args);
jboolean gd_audio_boolean(jmethodID id, va_list args);
jfloat gd_audio_float(jmethodID id, va_list args);
jint gd_audio_effect(jmethodID id, va_list args);

#endif

#include "scheduling.h"
#include "audio.h"
#include "utils/logger.h"

#include <SDL2/SDL.h>
#include <SDL2/SDL_mixer.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define EFFECT_SLOTS 16
#define GD_MIX_CHANNELS 16

static struct {
    char name[96];
    Mix_Chunk *chunk;
} effects[EFFECT_SLOTS];
static Mix_Music *music;
static char music_name[96];
static bool audio_ready;
// PlayLayer::resume may issue play(same track), seek, resume in one
// frame. Keep the decoder paused until we can distinguish a real restart.
static bool replay, replay_loop;
static double pending_seek = -1;
void gd_music_tick(void) {
    if (!replay) return;
    replay = false;
    if (music && Mix_PlayMusic(music,replay_loop ? -1 : 0)==0 && pending_seek>=0)
        Mix_SetMusicPosition(pending_seek);
    pending_seek = -1;
}
static float music_volume = 1.0f;
static float effects_volume = 1.0f;
static unsigned channel_ids[GD_MIX_CHANNELS];
static unsigned next_effect_id = 1;

// This callback runs inside SDL's audio thread. No allocation or logging.
static bool audio_bound;
static void bind_audio(void *opaque, Uint8 *samples, int size) {
    if (!audio_bound) {
        gd_affinity(SCE_KERNEL_CPU_MASK_USER_1);
        audio_bound=true;
    }
}

static bool audio_init(void) {
    if (audio_ready)
        return true;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0 ||
        Mix_OpenAudio(48000, AUDIO_S16SYS, 2, 1024) != 0) {
        l_error("Audio initialization failed: %s", Mix_GetError());
        return false;
    }
    Mix_AllocateChannels(GD_MIX_CHANNELS);
    audio_bound=false;
    Mix_SetPostMix(bind_audio,NULL);
    audio_ready = true;
    _log_print(LT_INFO, "Vita audio opened at 48000 Hz");
    return true;
}

static bool audio_name(jstring string, char name[96]) {
    const char *path = jni->GetStringUTFChars(&jni, string, NULL);
    if (!path)
        return false;
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    size_t size = strlen(base);
    if (size > 0 && size < 96)
        memcpy(name, base, size + 1);
    jni->ReleaseStringUTFChars(&jni, string, (char *)path);
    return size > 0 && size < 96;
}

static Mix_Chunk *load_effect(const char *name) {
    int empty = -1;
    for (int i = 0; i < EFFECT_SLOTS; i++) {
        if (effects[i].chunk && strcmp(effects[i].name, name) == 0)
            return effects[i].chunk;
        if (!effects[i].chunk && empty < 0)
            empty = i;
    }
    if (empty < 0 || !audio_init())
        return NULL;
    char path[160];
    snprintf(path, sizeof(path), DATA_PATH "assets/%s", name);
    effects[empty].chunk = Mix_LoadWAV(path);
    if (!effects[empty].chunk) {
        l_error("Could not decode effect %s: %s", name, Mix_GetError());
        return NULL;
    }
    strcpy(effects[empty].name, name);
    return effects[empty].chunk;
}

static const char *const hot[] = {
    "endStart_02.ogg", "achievement_01.ogg", "explode_11.ogg",
    "playSound_01.ogg", "quitSound_01.ogg", NULL
};
void gd_audio_warmup(void) {
    unsigned bytes=0, count=0;
    for (int i=0;hot[i];i++) {
        Mix_Chunk *chunk=load_effect(hot[i]);
        if (chunk) { bytes+=chunk->alen; count++; }
    }
    _log_print(LT_INFO,"Cached %u effects (%u bytes)",count,bytes);
}

static void unload_effect(const char *name) {
    for (int i=0;hot[i];i++) if (!strcmp(hot[i],name)) return;
    for (int i = 0; i < EFFECT_SLOTS; i++) {
        if (effects[i].chunk && strcmp(effects[i].name, name) == 0) {
            Mix_FreeChunk(effects[i].chunk);
            effects[i].chunk = NULL;
            return;
        }
    }
}

static bool load_music(const char *name) {
    if (music && strcmp(music_name, name) == 0)
        return true;
    if (!audio_init())
        return false;
    char path[160];
    snprintf(path, sizeof(path), DATA_PATH "assets/%s", name);
    Mix_Music *replacement = Mix_LoadMUS(path);
    if (!replacement) {
        l_error("Could not decode music %s: %s", name, Mix_GetError());
        return false;
    }
    replay = false;
    Mix_HaltMusic();
    Mix_FreeMusic(music);
    music = replacement;
    strcpy(music_name, name);
    return true;
}

static int mixer_volume(float volume) {
    return (int)(fmaxf(0.0f, fminf(1.0f, volume)) * MIX_MAX_VOLUME);
}

static int effect_channel(unsigned id) {
    for (int i = 0; id && i < GD_MIX_CHANNELS; i++) {
        if (channel_ids[i] == id)
            return i;
    }
    return -1;
}

jint gd_audio_effect(jmethodID id, va_list args) {
    char name[96];
    if (!audio_name(va_arg(args, jstring), name))
        return 0;
    bool loop = va_arg(args, int) != 0;
    (void)va_arg(args, double); /* Android 1.0's SoundPool pitch argument. */
    float pan = (float)va_arg(args, double);
    float gain = (float)va_arg(args, double);
    Mix_Chunk *chunk = load_effect(name);
    if (!chunk)
        return 0;
    int channel = Mix_PlayChannel(-1, chunk, loop ? -1 : 0);
    if (channel < 0)
        return 0;
    Mix_Volume(channel, mixer_volume(effects_volume * gain));
    pan = fmaxf(-1.0f, fminf(1.0f, pan));
    Mix_SetPanning(channel, (Uint8)(255 * (1 - fmaxf(0, pan))),
                   (Uint8)(255 * (1 + fminf(0, pan))));
    channel_ids[channel] = next_effect_id++;
    return (jint)channel_ids[channel];
}

void gd_audio_void(jmethodID id, va_list args) {
    char name[96];
    switch ((uintptr_t)id) {
        case AUDIO_PRELOAD_MUSIC:
        case AUDIO_PLAY_MUSIC:
            if (!audio_name(va_arg(args, jstring), name) || !load_music(name))
                break;
            if ((uintptr_t)id == AUDIO_PLAY_MUSIC) {
                bool loop = va_arg(args, int) != 0;
                if (Mix_PlayingMusic() && Mix_PausedMusic()) {
                    replay = true;
                    replay_loop = loop;
                    pending_seek = -1;
                    break;
                }
                Mix_VolumeMusic(mixer_volume(music_volume));
                if (Mix_PlayMusic(music, loop ? -1 : 0) == 0)
                    _log_print(LT_INFO, "Playing original music %s", name);
            }
            break;
        case AUDIO_STOP_MUSIC: replay = false; Mix_HaltMusic(); break;
        case AUDIO_PAUSE_MUSIC: Mix_PauseMusic(); break;
        case AUDIO_RESUME_MUSIC:
            replay = false;
            pending_seek = -1;
            Mix_ResumeMusic();
            _log_print(LT_INFO, "Music resumed at paused decoder position");
            break;
        case AUDIO_REWIND_MUSIC: Mix_RewindMusic(); break;
        case AUDIO_SEEK_MUSIC: {
            double seconds = va_arg(args, double);
            if (!isfinite(seconds) || seconds < 0) break;
            if (replay) pending_seek = seconds;
            else if (!Mix_PausedMusic() && Mix_SetMusicPosition(seconds)<0)
                l_error("Seek failed: %s", Mix_GetError());
            break;
        }
        case AUDIO_SET_MUSIC_VOLUME:
            music_volume = (float)va_arg(args, double);
            Mix_VolumeMusic(mixer_volume(music_volume));
            break;
        case AUDIO_PRELOAD_EFFECT:
            if (audio_name(va_arg(args, jstring), name))
                load_effect(name);
            break;
        case AUDIO_UNLOAD_EFFECT:
            if (audio_name(va_arg(args, jstring), name))
                unload_effect(name);
            break;
        case AUDIO_PAUSE_EFFECT:
        case AUDIO_RESUME_EFFECT:
        case AUDIO_STOP_EFFECT: {
            int channel = effect_channel(va_arg(args, unsigned));
            if (channel < 0)
                break;
            if ((uintptr_t)id == AUDIO_PAUSE_EFFECT)
                Mix_Pause(channel);
            else if ((uintptr_t)id == AUDIO_RESUME_EFFECT)
                Mix_Resume(channel);
            else
                Mix_HaltChannel(channel);
            break;
        }
        case AUDIO_PAUSE_EFFECTS: Mix_Pause(-1); break;
        case AUDIO_RESUME_EFFECTS: Mix_Resume(-1); break;
        case AUDIO_STOP_EFFECTS: Mix_HaltChannel(-1); break;
        case AUDIO_SET_EFFECT_VOLUME:
            effects_volume = (float)va_arg(args, double);
            Mix_Volume(-1, mixer_volume(effects_volume));
            break;
        case AUDIO_END:
            replay = false;
            if (audio_ready) {
                Mix_HaltMusic();
                Mix_HaltChannel(-1);
                Mix_FreeMusic(music);
                music = NULL;
                for (int i = 0; i < EFFECT_SLOTS; i++) {
                    if (effects[i].chunk)
                        Mix_FreeChunk(effects[i].chunk);
                    effects[i].chunk = NULL;
                }
                Mix_CloseAudio();
                SDL_QuitSubSystem(SDL_INIT_AUDIO);
                audio_ready = false;
            }
            break;
    }
}

jboolean gd_audio_boolean(jmethodID id, va_list args) {
    return audio_ready && Mix_PlayingMusic() && !Mix_PausedMusic();
}

jfloat gd_audio_float(jmethodID id, va_list args) {
    return (uintptr_t)id == AUDIO_GET_MUSIC_VOLUME ? music_volume : effects_volume;
}

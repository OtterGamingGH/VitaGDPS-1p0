#include "android_compat.h"
#include "audio.h"
#include "gd.h"
#include "scheduling.h"
#include <pthread.h>
#include "utils/logger.h"

#include <falso_jni/FalsoJNI.h>
#include <falso_jni/FalsoJNI_Impl.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

enum {
    PACKAGE_NAME = 1, LANGUAGE, USER_ID, LOAD_SAVE, WRITE_SAVE, FILE_EXISTS,
    FALSE_RESULT, NO_ACTION, TERMINATE, IME_OPEN, IME_CLOSE, NETWORK_AVAILABLE
};

static jobject get_string(jmethodID id, va_list args) {
    switch ((uintptr_t)id) {
        case PACKAGE_NAME: return jni->NewStringUTF(&jni, "com.robtopx.geometryjump");
        case LANGUAGE: return jni->NewStringUTF(&jni, "en");
        case USER_ID: return jni->NewStringUTF(&jni, "vita-local");
        default: break;
    }

    jstring name = va_arg(args, jstring);
    const char *path = jni->GetStringUTFChars(&jni, name, NULL);
    char mapped[GD_PATH_MAX];
    const char *file = path ? gd_android_path(path, mapped) : NULL;
    saves_flush();
    FILE *stream = file ? fopen(file, "rb") : NULL;
    if (path)
        jni->ReleaseStringUTFChars(&jni, name, (char *)path);
    if (!stream)
        return jni->NewStringUTF(&jni, "");

    char *data = NULL;
    long size = fseek(stream, 0, SEEK_END) == 0 ? ftell(stream) : -1;
    if (size >= 0 && size <= 32 * 1024 * 1024 && fseek(stream, 0, SEEK_SET) == 0) {
        data = malloc((size_t)size + 1);
        if (data)
            data[fread(data, 1, size, stream)] = '\0';
    }
    fclose(stream);
    jobject value = jni->NewStringUTF(&jni, data ? data : "");
    free(data);
    return value;
}

static jboolean file_exists_java(jmethodID id, va_list args) {
    (void)id;
    jstring name = va_arg(args, jstring);
    const char *path = jni->GetStringUTFChars(&jni, name, NULL);
    char mapped[GD_PATH_MAX];
    const char *file = path ? gd_android_path(path, mapped) : NULL;
    saves_flush();
    FILE *stream = file ? fopen(file, "rb") : NULL;
    if (path)
        jni->ReleaseStringUTFChars(&jni, name, (char *)path);
    if (!stream)
        return JNI_FALSE;
    fclose(stream);
    return JNI_TRUE;
}

static int install_save(const char *tmp,const char *file) {
    if (!rename(tmp,file)) return 0;
    // Some Vita filesystems reject rename over an existing destination.
    char backup[GD_PATH_MAX+4];
    snprintf(backup,sizeof backup,"%s.bak",file);
    if (rename(file,backup)) return -1;
    if (rename(tmp,file)) {
        rename(backup,file);
        return -1;
    }
    remove(backup);
    return 0;
}

// Keep at most one snapshot in flight. All producers are JNI callbacks.
static pthread_mutex_t save_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t save_ready=PTHREAD_COND_INITIALIZER;
static pthread_cond_t save_idle=PTHREAD_COND_INITIALIZER;
static bool async_enabled;
static char target[GD_PATH_MAX];
static char *snapshot;

static void commit_save(const char *file,const char *data) {
    char tmp[GD_PATH_MAX+4];
    snprintf(tmp,sizeof tmp,"%s.tmp",file);
    FILE *f=fopen(tmp,"wb");
    if (f) {
        size_t size=strlen(data);
        bool ok=fwrite(data,1,size,f)==size;
        if (!fclose(f) && ok && !install_save(tmp,file)) return;
        remove(tmp);
    }
    _log_print(LT_ERROR,"Could not write save %s",file);
}
static void *save_worker(void *arg) {
    gd_affinity(SCE_KERNEL_CPU_MASK_USER_2);
    pthread_mutex_lock(&save_lock);
    for (;;) {
        while (!snapshot) pthread_cond_wait(&save_ready,&save_lock);
        char *data=snapshot;
        pthread_mutex_unlock(&save_lock);
        commit_save(target,data);
        pthread_mutex_lock(&save_lock);
        snapshot=NULL;
        free(data);
        pthread_cond_broadcast(&save_idle);
    }
    return NULL;
}
void saves_init(void) {
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr,128*1024);
    if (!pthread_create(&thread,&attr,save_worker,NULL)) {
        pthread_detach(thread);
        async_enabled=true;
    }
    pthread_attr_destroy(&attr);
}
void saves_flush(void) {
    pthread_mutex_lock(&save_lock);
    while (snapshot) pthread_cond_wait(&save_idle,&save_lock);
    pthread_mutex_unlock(&save_lock);
}

void save_owned(const char *file,char *data) {
    pthread_mutex_lock(&save_lock);
    while (snapshot) pthread_cond_wait(&save_idle,&save_lock);
    if (async_enabled && strlen(data)<=4*1024*1024) {
        strcpy(target,file);
        snapshot=data;
        pthread_cond_signal(&save_ready);
    } else {
        commit_save(file,data);
        free(data);
    }
    pthread_mutex_unlock(&save_lock);
}

static void write_save(jmethodID id, va_list args) {
    (void)id;
    jstring value = va_arg(args, jstring);
    jstring name = va_arg(args, jstring);
    const char *data = jni->GetStringUTFChars(&jni, value, NULL);
    const char *path = jni->GetStringUTFChars(&jni, name, NULL);
    char mapped[GD_PATH_MAX];
    const char *file=path ? gd_android_path(path,mapped) : NULL;
    if (file && data && strlen(file)<GD_PATH_MAX) {
        char *copy=strlen(data)<=4*1024*1024 ? strdup(data) : NULL;
        if (copy) save_owned(file,copy);
        else { saves_flush(); commit_save(file,data); }
    }
    if (path)
        jni->ReleaseStringUTFChars(&jni, name, (char *)path);
    if (data)
        jni->ReleaseStringUTFChars(&jni, value, (char *)data);
}

static jboolean check_network(jmethodID id, va_list args) {
    return gd_network_available() ? JNI_TRUE : JNI_FALSE;
}

static jboolean return_false(jmethodID id, va_list args) {
    return JNI_FALSE;
}

static void ignore_activity_service(jmethodID id, va_list args) {
}

static void terminate(jmethodID id, va_list args) {
    saves_flush();
    sceKernelExitProcess(0);
}

static void keyboard(jmethodID id, va_list args) {
    gd_keyboard_request((uintptr_t)id == IME_OPEN);
}

NameToMethodID nameToMethodId[] = {
    { IME_OPEN, "openIMEKeyboard", METHOD_TYPE_VOID },
    { IME_CLOSE, "closeIMEKeyboard", METHOD_TYPE_VOID },
    { AUDIO_PLAY_EFFECT, "playEffect", METHOD_TYPE_INT },
    { AUDIO_GET_MUSIC_VOLUME, "getBackgroundMusicVolume", METHOD_TYPE_FLOAT },
    { AUDIO_GET_EFFECT_VOLUME, "getEffectsVolume", METHOD_TYPE_FLOAT },
    { AUDIO_MUSIC_PLAYING, "isBackgroundMusicPlaying", METHOD_TYPE_BOOLEAN },
    { AUDIO_PRELOAD_MUSIC, "preloadBackgroundMusic", METHOD_TYPE_VOID },
    { AUDIO_PLAY_MUSIC, "playBackgroundMusic", METHOD_TYPE_VOID },
    { AUDIO_STOP_MUSIC, "stopBackgroundMusic", METHOD_TYPE_VOID },
    { AUDIO_PAUSE_MUSIC, "pauseBackgroundMusic", METHOD_TYPE_VOID },
    { AUDIO_RESUME_MUSIC, "resumeBackgroundMusic", METHOD_TYPE_VOID },
    { AUDIO_REWIND_MUSIC, "rewindBackgroundMusic", METHOD_TYPE_VOID },
    { AUDIO_SEEK_MUSIC, "setBackgroundMusicTime", METHOD_TYPE_VOID },
    { AUDIO_SET_MUSIC_VOLUME, "setBackgroundMusicVolume", METHOD_TYPE_VOID },
    { AUDIO_PRELOAD_EFFECT, "preloadEffect", METHOD_TYPE_VOID },
    { AUDIO_UNLOAD_EFFECT, "unloadEffect", METHOD_TYPE_VOID },
    { AUDIO_PAUSE_EFFECT, "pauseEffect", METHOD_TYPE_VOID },
    { AUDIO_RESUME_EFFECT, "resumeEffect", METHOD_TYPE_VOID },
    { AUDIO_STOP_EFFECT, "stopEffect", METHOD_TYPE_VOID },
    { AUDIO_PAUSE_EFFECTS, "pauseAllEffects", METHOD_TYPE_VOID },
    { AUDIO_RESUME_EFFECTS, "resumeAllEffects", METHOD_TYPE_VOID },
    { AUDIO_STOP_EFFECTS, "stopAllEffects", METHOD_TYPE_VOID },
    { AUDIO_SET_EFFECT_VOLUME, "setEffectsVolume", METHOD_TYPE_VOID },
    { AUDIO_END, "end", METHOD_TYPE_VOID },
    { PACKAGE_NAME, "getCocos2dxPackageName", METHOD_TYPE_OBJECT },
    { LANGUAGE, "getCurrentLanguage", METHOD_TYPE_OBJECT },
    { USER_ID, "getUserID", METHOD_TYPE_OBJECT },
    { LOAD_SAVE, "loadAndDecryptFileToString", METHOD_TYPE_OBJECT },
    { WRITE_SAVE, "saveAndEncryptStringToFile", METHOD_TYPE_VOID },
    { FILE_EXISTS, "doesFileExist", METHOD_TYPE_BOOLEAN },
    { NETWORK_AVAILABLE, "isNetworkAvailable", METHOD_TYPE_BOOLEAN },
    { FALSE_RESULT, "isBillingSupported", METHOD_TYPE_BOOLEAN },
    { FALSE_RESULT, "hasCachedInterstitial", METHOD_TYPE_BOOLEAN },
    { FALSE_RESULT, "shouldResumeSound", METHOD_TYPE_BOOLEAN },
    { NO_ACTION, "setAnimationInterval", METHOD_TYPE_VOID },
    { NO_ACTION, "onGameLaunch", METHOD_TYPE_VOID },
    { NO_ACTION, "loadingFinished", METHOD_TYPE_VOID },
    { NO_ACTION, "setBlockBackButton", METHOD_TYPE_VOID },
    { NO_ACTION, "logEvent", METHOD_TYPE_VOID },
    { NO_ACTION, "cacheInterstitial", METHOD_TYPE_VOID },
    { NO_ACTION, "enableBanner", METHOD_TYPE_VOID },
    { NO_ACTION, "disableBanner", METHOD_TYPE_VOID },
    { NO_ACTION, "showInterstitial", METHOD_TYPE_VOID },
    { NO_ACTION, "tryShowRateDialog", METHOD_TYPE_VOID },
    { NO_ACTION, "showMessageBox", METHOD_TYPE_VOID },
    { NO_ACTION, "onNativePause", METHOD_TYPE_VOID },
    { NO_ACTION, "onNativeResume", METHOD_TYPE_VOID },
    { NO_ACTION, "setKeyboardState", METHOD_TYPE_VOID },
    { TERMINATE, "terminateProcess", METHOD_TYPE_VOID },
};

MethodsBoolean methodsBoolean[] = {
    { AUDIO_MUSIC_PLAYING, gd_audio_boolean },
    { FALSE_RESULT, return_false },
    { NETWORK_AVAILABLE, check_network },
    { FILE_EXISTS, file_exists_java },
};
MethodsObject methodsObject[] = {
    { PACKAGE_NAME, get_string }, { LANGUAGE, get_string },
    { USER_ID, get_string }, { LOAD_SAVE, get_string },
};
MethodsVoid methodsVoid[] = {
    { IME_OPEN, keyboard }, { IME_CLOSE, keyboard },
    { AUDIO_PRELOAD_MUSIC, gd_audio_void },
    { AUDIO_PLAY_MUSIC, gd_audio_void },
    { AUDIO_STOP_MUSIC, gd_audio_void },
    { AUDIO_PAUSE_MUSIC, gd_audio_void },
    { AUDIO_RESUME_MUSIC, gd_audio_void },
    { AUDIO_REWIND_MUSIC, gd_audio_void },
    { AUDIO_SEEK_MUSIC, gd_audio_void },
    { AUDIO_SET_MUSIC_VOLUME, gd_audio_void },
    { AUDIO_PRELOAD_EFFECT, gd_audio_void },
    { AUDIO_UNLOAD_EFFECT, gd_audio_void },
    { AUDIO_PAUSE_EFFECT, gd_audio_void },
    { AUDIO_RESUME_EFFECT, gd_audio_void },
    { AUDIO_STOP_EFFECT, gd_audio_void },
    { AUDIO_PAUSE_EFFECTS, gd_audio_void },
    { AUDIO_RESUME_EFFECTS, gd_audio_void },
    { AUDIO_STOP_EFFECTS, gd_audio_void },
    { AUDIO_SET_EFFECT_VOLUME, gd_audio_void },
    { AUDIO_END, gd_audio_void },
    { NO_ACTION, ignore_activity_service }, { WRITE_SAVE, write_save }, { TERMINATE, terminate },
};

MethodsByte methodsByte[] = {};
MethodsChar methodsChar[] = {};
MethodsDouble methodsDouble[] = {};
MethodsFloat methodsFloat[] = {
    { AUDIO_GET_MUSIC_VOLUME, gd_audio_float },
    { AUDIO_GET_EFFECT_VOLUME, gd_audio_float },
};
MethodsInt methodsInt[] = {
    { AUDIO_PLAY_EFFECT, gd_audio_effect },
};
MethodsLong methodsLong[] = {};
MethodsShort methodsShort[] = {};

NameToFieldID nameToFieldId[] = {{ 1, "SDK_INT", FIELD_TYPE_INT }};
FieldsInt fieldsInt[] = {{ 1, 16 }};
FieldsBoolean fieldsBoolean[] = {};
FieldsByte fieldsByte[] = {};
FieldsChar fieldsChar[] = {};
FieldsDouble fieldsDouble[] = {};
FieldsFloat fieldsFloat[] = {};
FieldsObject fieldsObject[] = {};
FieldsLong fieldsLong[] = {};
FieldsShort fieldsShort[] = {};

__FALSOJNI_IMPL_CONTAINER_SIZES

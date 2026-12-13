#include "scheduling.h"
#include "diagnostics.h"
#include "utils/init.h"
#include "gd.h"
#include "share.h"
#include "utils/glutil.h"
#include "utils/dialog.h"
#include "utils/logger.h"
#include "reimpl/controls.h"

#include <falso_jni/FalsoJNI.h>
#include <so_util/so_util.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/appmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/ctrl.h>
#include <psp2/registrymgr.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define RENDERER "Java_org_cocos2dx_lib_Cocos2dxRenderer_"
#define APK_PATH DATA_PATH "game.apk"

int _newlib_heap_size_user = 96 * 1024 * 1024;
int sceLibcHeapSize = 4 * 1024 * 1024;
so_module so_mod;

static jclass renderer;
static jintArray move_ids;
static jfloatArray move_x;
static jfloatArray move_y;
static void (*touch_begin)(JNIEnv *, jclass, jint, jfloat, jfloat);
static void (*touch_end)(JNIEnv *, jclass, jint, jfloat, jfloat);
static void (*touch_move)(JNIEnv *, jclass, jintArray, jfloatArray, jfloatArray);
static jboolean (*key_down)(JNIEnv *, jclass, jint);

uintptr_t required_export(const char *name) {
    uintptr_t symbol = so_symbol(&so_mod, name);
    if (!symbol)
        fatal_error("Missing export %s. Use the Android 1.0 APK.", name);
    return symbol;
}

#ifdef VITA3K_TEST
static bool check_test_command(void) {
    FILE *command = fopen(DATA_PATH "test-command", "r");
    if (!command)
        return false;
    char line[64] = {0};
    fgets(line, sizeof(line), command);
    fclose(command);
    remove(DATA_PATH "test-command");
    float x, y;
    if (sscanf(line, "tap %f %f", &x, &y) == 2) {
        controls_front_touch(true);
        controls_handler_touch(254, x, y, CONTROLS_ACTION_DOWN);
        controls_handler_touch(254, x, y, CONTROLS_ACTION_UP);
        controls_front_touch(false);
        l_info("Test touch at %d,%d delivered", (int)x, (int)y);
    } else if (sscanf(line,"stick %f %f",&x,&y)==2) {
        for (int i=0;i<40;i++) controls_handler_analog(CONTROLS_STICK_RIGHT,x,y,CONTROLS_ACTION_MOVE);
    } else if (!strncmp(line,"finish-scene",12)) {
        extern void test_finish_scene(void);
        test_finish_scene();
    } else if (!strncmp(line,"network",7)) {
        _log_print(LT_INFO,"%s",github_status());
    } else if (!strncmp(line,"text ",5)) {
        extern void test_input(const char *);
        test_input(line+5);
    } else if (!strncmp(line,"key ",4)) {
        int key = atoi(line + 4);
        controls_handler_key(key, CONTROLS_ACTION_DOWN);
        controls_handler_key(key, CONTROLS_ACTION_UP);
    } else if (strncmp(line, "back", 4) == 0) {
        controls_handler_key(AKEYCODE_BUTTON_B, CONTROLS_ACTION_DOWN);
    }
    return strncmp(line, "capture", 7) == 0;
}

static void capture_frame(void) {
    const unsigned width = 960, height = 544;
    unsigned char *pixels = malloc(width * height * 4);
    if (!pixels)
        return;
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    FILE *image = fopen(DATA_PATH "frame.rgba", "wb");
    if (image) {
        fwrite(pixels, 4, width * height, image);
        fclose(image);
        l_info("Test frame captured");
    }
    free(pixels);
}
#endif

// Use only the locally stored Online ID. Never read the sign-in email.
static void apply_local_player_name(void) {
    FILE *existing=fopen(DATA_PATH "save/CCGameManager.dat","rb");
    if (existing) { fclose(existing); return; }
    char online_id[64] = {0};
    if (sceRegMgrGetKeyStr("/CONFIG/SYSTEM", "username", online_id, sizeof online_id) < 0)
        return;

    size_t length = strnlen(online_id, sizeof online_id);
    const char *allowed = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";
    if (length < 3 || length > 16 || strspn(online_id, allowed) != length)
        return;

    void *(*game_manager)(void) = (void *)required_export("_ZN11GameManager11sharedStateEv");
    void *(*make_string)(const unsigned char *, unsigned) =
        (void *)required_export("_ZN7cocos2d8CCString6createEPKhm");
    void (*set_player_name)(void *, const void *) =
        (void *)required_export("_ZN11GameManager13setPlayerNameESs");

    // In the supported ARM binary, CCString holds the guest std::string at
    // offset 24. The setter copies it using the guest's own C++ runtime.
    const unsigned char *string = make_string((const unsigned char *)online_id, length);
    if (string) {
        set_player_name(game_manager(), string + 24);
        l_info("Applied local PSN Online ID as player name");
    }
}

static float cx=480,cy=272;
static bool cursor, dragging, front_touch;

void controls_front_touch(bool active) {
    front_touch = active;
    if (active) cursor = false;
}
extern bool playing_now(void);
static void cursor_rect(int x,int y,int w,int h) {
    if (x<0) { w+=x; x=0; }
    if (y<0) { h+=y; y=0; }
    if (x+w>960) w=960-x;
    if (y+h>544) h=544-y;
    if (w<=0 || h<=0) return;
    glScissor(x,y,w,h);
    glClear(GL_COLOR_BUFFER_BIT);
}
static void pointer_draw(void) {
    if (!cursor) return;
    if (playing_now()) {
        cursor = false;
        return;
    }
    GLint box[4];
    GLfloat color[4];
    GLboolean mask[4];
    GLboolean enabled=glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_SCISSOR_BOX,box);
    glGetFloatv(GL_COLOR_CLEAR_VALUE,color);
    glGetBooleanv(GL_COLOR_WRITEMASK,mask);
    glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
    glEnable(GL_SCISSOR_TEST);
    int x=(int)cx,y=543-(int)cy;
    for (int i=0;i<2;i++) {
        glClearColor(i,i,i,1);
        cursor_rect(x-13+2*i,y-3+2*i,27-4*i,7-4*i);
        cursor_rect(x-3+2*i,y-13+2*i,7-4*i,27-4*i);
    }
    glColorMask(mask[0],mask[1],mask[2],mask[3]);
    glClearColor(color[0],color[1],color[2],color[3]);
    glScissor(box[0],box[1],box[2],box[3]);
    if (!enabled) glDisable(GL_SCISSOR_TEST);
}

int main(void) {
    soloader_init_all();

    jint (*on_load)(JavaVM *, void *) = (void *)required_export("JNI_OnLoad");
    void (*set_paths)(JNIEnv *, jclass, jstring) =
        (void *)required_export("Java_org_cocos2dx_lib_Cocos2dxActivity_nativeSetPaths");
    void (*init)(JNIEnv *, jclass, jint, jint) = (void *)required_export(RENDERER "nativeInit");
    void (*render)(JNIEnv *, jclass) = (void *)required_export(RENDERER "nativeRender");
    void (*pause)(JNIEnv *, jclass) = (void *)required_export(RENDERER "nativeOnPause");
    void (*resume)(JNIEnv *, jclass) = (void *)required_export(RENDERER "nativeOnResume");
    touch_begin = (void *)required_export(RENDERER "nativeTouchesBegin");
    touch_end = (void *)required_export(RENDERER "nativeTouchesEnd");
    touch_move = (void *)required_export(RENDERER "nativeTouchesMove");
    key_down = (void *)required_export(RENDERER "nativeKeyDown");

    if (on_load(&jvm, NULL) < 0)
        fatal_error("libgame.so rejected JNI_OnLoad.");
    jclass activity = jni->FindClass(&jni, "org/cocos2dx/lib/Cocos2dxActivity");
    renderer = jni->FindClass(&jni, "org/cocos2dx/lib/Cocos2dxRenderer");
    move_ids = jni->NewIntArray(&jni, 1);
    move_x = jni->NewFloatArray(&jni, 1);
    move_y = jni->NewFloatArray(&jni, 1);
    if (!move_ids || !move_x || !move_y)
        fatal_error("Could not allocate JNI touch arrays.");
    jstring apk = jni->NewStringUTF(&jni, APK_PATH);
    set_paths(&jni, activity, apk);
    jni->DeleteLocalRef(&jni, apk);
    l_info("APK registered with Cocos2d-x");

    gl_init();
    trophies_init();
    saves_init();
    _log_print(LT_INFO,"VitaGDPS boot");
    l_info("vitaGL initialized");
    init(&jni, renderer, 960, 544);
    l_info("nativeInit completed");
    apply_local_player_name();
    gd_audio_warmup();

    _log_print(LT_INFO,"Game CPU0 affinity result %x",gd_affinity(SCE_KERNEL_CPU_MASK_USER_0));
    unsigned frames = 0;
    bool active = true;
    for (;;) {
#ifndef VITA3K_TEST
        SceAppMgrSystemEvent event = {0};
        int event_type = sceAppMgrReceiveSystemEvent(&event) == 0 ? event.systemEvent : 0;
        switch (event_type) {
            case SCE_APPMGR_SYSTEMEVENT_ON_DEACTIVATE:
                if (active) {
                    pause(&jni, renderer);
                    saves_flush();
                    active = false;
                }
                break;
            case SCE_APPMGR_SYSTEMEVENT_ON_ACTIVATE:
            case SCE_APPMGR_SYSTEMEVENT_ON_RESUME:
                if (!active) {
                    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
                    sceCtrlSetSamplingModeExt(SCE_CTRL_MODE_ANALOG_WIDE);
                    resume(&jni, renderer);
                    active = true;
                }
                break;
            default:
                break;
        }
#endif
        if (!active) {
            sceKernelDelayThread(50000);
            continue;
        }
        levels_tick();
        trophies_tick(frames);
        bool dialog = gd_dialog();
        if (!dialog) controls_poll();
#ifdef VITA3K_TEST
        bool capture = check_test_command();
#endif
        render(&jni, renderer);
        if (!dialog) pointer_draw();
        if (github_activity()) draw_sending_activity();
#ifdef VITA3K_TEST
        if (capture)
            capture_frame();
#endif
        gd_music_tick();
        if (dialog) vglSwapBuffers(GL_TRUE);
        else gl_swap();
        if (++frames == 1)
            l_info("First original game frame presented");
    }
}

void controls_handler_key(int32_t keycode, ControlsAction action) {
    static unsigned jump;
    if (keycode==AKEYCODE_BUTTON_A) {
        if (action==CONTROLS_ACTION_DOWN && cursor && !playing_now()) dragging=true;
        if (dragging) {
            if (action==CONTROLS_ACTION_UP) dragging=false;
            controls_handler_touch(253,cx,cy,action);
            return;
        }
    }
    if (keycode == AKEYCODE_BUTTON_A || keycode == AKEYCODE_DPAD_UP) {
        unsigned mask = keycode == AKEYCODE_BUTTON_A ? 1 : 2;
        unsigned old = jump;
        if (action == CONTROLS_ACTION_DOWN) jump |= mask;
        else jump &= ~mask;
        if (!!old != !!jump) controls_handler_touch(255, 480.0f, 272.0f, action);
    } else if (action == CONTROLS_ACTION_DOWN &&
               (keycode == AKEYCODE_BUTTON_B || keycode == AKEYCODE_BUTTON_START)) {
        key_down(&jni, renderer, AKEYCODE_BACK);
    } else if (action == CONTROLS_ACTION_DOWN) {
        gd_key(keycode);
    }
}

void controls_handler_touch(int32_t id, float x, float y, ControlsAction action) {
    if (action == CONTROLS_ACTION_DOWN) {
        touch_begin(&jni, renderer, id, x, y);
    } else if (action == CONTROLS_ACTION_UP) {
        touch_end(&jni, renderer, id, x, y);
    } else {
        jni->SetIntArrayRegion(&jni, move_ids, 0, 1, &id);
        jni->SetFloatArrayRegion(&jni, move_x, 0, 1, &x);
        jni->SetFloatArrayRegion(&jni, move_y, 0, 1, &y);
        touch_move(&jni, renderer, move_ids, move_x, move_y);
    }
}

void controls_handler_analog(ControlsStickId which, float x, float y, ControlsAction action) {
    if (front_touch || (!x && !y) || action==CONTROLS_ACTION_UP) return;
    float speed=which==CONTROLS_STICK_LEFT?6:12;
    cursor=true;
    cx+=speed*x; cy+=speed*y;
    if (cx<0) cx=0;
    if (cy<0) cy=0;
    if (cx>959) cx=959;
    if (cy>543) cy=543;
    if (dragging) controls_handler_touch(253,cx,cy,CONTROLS_ACTION_MOVE);
}

#include "share.h"
#include "gd.h"
#include "utils/dialog.h"
#include "utils/logger.h"
#include "reimpl/controls.h"
#include <psp2/ime_dialog.h>
#include <so_util/so_util.h>
#include <string.h>
#include <stdio.h>
#include <psp2/message_dialog.h>
static void (*save_manager)(void *);
static void *(*manager)(void);



static void *(*director)(void), *(*scene)(void *), *(*children)(void *), *(*at)(void *,unsigned);
static unsigned (*count)(void *);
static void (*prev)(void *), (*next)(void *), (*visit)(void *), (*dots)(void *);
static int (*practice)(void *);
static void (*add)(void *), (*remove_check)(void *);
static void *(*dispatcher)(void);
static const char *(*content)(void *);
static void (*insert)(void *,const char *,int), (*erase)(void *);
static uintptr_t select_vt, end_vt, play_vt, pause_vt, ui_vt;
static bool requested, editing, notice;
#ifdef VITA3K_TEST
static char override_text[129];
void test_input(const char *s) {
    if (!editing) return;
    size_t n=strcspn(s,"\r\n");
    if (n>=sizeof override_text) return;
    memcpy(override_text,s,n);
    override_text[n]=0;
    sceImeDialogAbort();
}
#endif

void gd_keyboard_request(bool open) { requested = open; }



// Run only after nativeTouchesBegin has returned and the delegate is attached.
bool playing_now(void);
bool gd_dialog(void) {
    github_background_tick();
    if (notice) {
        if (get_msg_dialog_result()) notice = false;
        return true;
    }
    if (!editing && !requested && sending_dialog(github_activity())) return true;
    if (!editing && !requested && download_prompt_needed()) {
        static bool asking;
        if (!asking) {
            SceMsgDialogUserMessageParam msg={0};
            msg.buttonType=SCE_MSG_DIALOG_BUTTON_TYPE_YESNO;
            msg.msg=(SceChar8 *)"Count this and future level downloads publicly? Each download sends the level ID in a public GitHub issue under your account. Choose No to keep downloads local.";
            SceMsgDialogParam param;
            sceMsgDialogParamInit(&param);
            param.mode=SCE_MSG_DIALOG_MODE_USER_MSG;
            param.userMsgParam=&msg;
            asking=sceMsgDialogInit(&param)>=0;
            if (!asking) download_prompt_answer(-1);
        } else if (sceMsgDialogGetStatus()==SCE_COMMON_DIALOG_STATUS_FINISHED) {
            SceMsgDialogResult choice={0};
            int rc=sceMsgDialogGetResult(&choice);
            sceMsgDialogTerm();
            asking=false;
            int answer=-1;
            if (rc>=0 && choice.result==SCE_COMMON_DIALOG_RESULT_OK) {
                if (choice.buttonId==SCE_MSG_DIALOG_BUTTON_ID_YES) answer=1;
                if (choice.buttonId==SCE_MSG_DIALOG_BUTTON_ID_NO) answer=0;
            }
            download_prompt_answer(answer);
        }
        return true;
    }
    if (!editing && !requested && github_notice()) {
        if (playing_now()) return false; // SELECT still shows the result.
        notice = init_msg_dialog(github_status()) >= 0;
        return notice;
    }
    if (!editing && !requested) return false;
    void *ime = dispatcher();
    const char *text = content(ime);
    if (!editing) {
        requested = false;
        char initial[129] = {0};
        if (text) strncpy(initial,text,sizeof(initial)-1);
        for (char *p=initial; *p; ++p) if ((unsigned char)*p > 126) *p=' ';
        int rc = init_ime_dialog("Geometry Dash", initial);
        editing = rc >= 0;
        _log_print(LT_INFO, "IME open result %x", rc);
        if (!editing) insert(ime,"\n",1);
    } else if (sceImeDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_FINISHED) {
        char *value = get_ime_dialog_result();
#ifdef VITA3K_TEST
        if (*override_text) value=override_text;
#endif
        editing = false;
        if (value) {
            unsigned n = text ? strnlen(text, 512) : 0;
            while (n--) erase(ime);
            // Let the game apply the allowed character set and length per key.
            for (; *value; value++)
                if (*value >= 32 && *value <= 126) insert(ime,value,1);
        }
        insert(ime,"\n",1);
        if (value) save_manager(manager());
#ifdef VITA3K_TEST
        *override_text=0;
#endif
        _log_print(LT_INFO, "IME finished");
    }
    return true;
}

static void *find(void *parent, uintptr_t vt) {
    void *list = parent ? children(parent) : NULL;
    unsigned n = list ? count(list) : 0;
    for (unsigned i=0; i<n; i++) {
        void *node = at(list,i);
        if (node && *(uintptr_t *)node == vt) return node;
    }
    return NULL;
}

void gd_key(int key) {
    if (requested || editing || notice) return;
    if (key==AKEYCODE_BUTTON_Y && !playing_now()) {
        const char *error=github_check();
        if (error) notice=init_msg_dialog(error)>=0;
        else sending_dialog(github_activity());
        return;
    }
    if (key == AKEYCODE_BUTTON_SELECT) {
        static char status[512];
        snprintf(status,sizeof status,"%s\n\n%s",trophies_status(),github_status());
        notice = init_msg_dialog(status) >= 0;
        return;
    }
    void *root = scene(director());
    if (key == AKEYCODE_DPAD_LEFT || key == AKEYCODE_DPAD_RIGHT) {
        void *layer = find(root,select_vt);
        _log_print(LT_INFO,"Select key %d, layer %p",key,layer);
        if (layer) (key == AKEYCODE_DPAD_LEFT ? prev : next)(layer);
    } else if (key == AKEYCODE_BUTTON_L1 || key == AKEYCODE_BUTTON_R1) {
        void *play = find(root,play_vt);
        if (!play || find(root,pause_vt) || !practice(play)) return;
        void *ui = find(root,ui_vt);
        if (!ui) ui = find(play,ui_vt);
        if (ui) {
            (key == AKEYCODE_BUTTON_L1 ? add : remove_check)(ui);
#ifdef VITA3K_TEST
            _log_print(LT_INFO,"Practice action %d",key);
#endif
        }
    }
}

// In 1.0 visit only forwards to CCNode. moveToPage sets its destination
// immediately but the original dots refresh only after the animation.
static void scroll_visit(void *layer) {
    dots(layer);
    visit(layer);
}

static void (*set_did_rate)(void *, bool), (*finish_review)(void *);

static void unlock_review_icon(void *manager) {
    // Use the game's original achievement and garage refresh path.
    set_did_rate(manager, true);
    finish_review(manager);
    save_manager(manager);
    l_info("Review achievement saved locally");
}

bool playing_now(void) {
    void *root=scene(director());
    void *play=find(root,play_vt);
    return play && !find(root,pause_vt) && !find(root,end_vt) &&
           !find(play,pause_vt) && !find(play,end_vt);
}
static void fix_picker_asset_paths(void) {
    extern so_module so_mod;
    // The verified 1.0 ARM library uses Android paths which do not match
    // the locations of these two assets inside its APK.
    const uintptr_t offsets[] = {0x4b0c18, 0x4b0c4c};
    const char *names[] = {"extensions/CCControlColourPickerSpriteSheet.plist",
                           "extensions/CCControlColourPickerSpriteSheet.png"};
    for (unsigned i=0; i<2; ++i) {
        char *path = (char *)(so_mod.text_base + offsets[i]);
        if (!strcmp(path,names[i])) {
            const size_t prefix = sizeof("extensions/") - 1;
            memmove(path,path + prefix,strlen(path + prefix) + 1);
        } else {
            l_error("Unexpected color picker asset path in libgame.so");
        }
    }
}

#define BIND(var,name) var = (void *)required_export(name)
// This ARM build uses integer emulation for single precision, including
// the particle integrator. Preserve its base AAPCS calling convention.
static float fast_add(float a,float b) { return a+b; }
static float fast_mul(float a,float b) { return a*b; }
static float fast_div(float a,float b) { return a/b; }

static void accelerate_math(void) {
    FILE *off=fopen(DATA_PATH "disable-vfp.txt","rb");
    if (off) { fclose(off); return; }
    extern so_module so_mod;
    uintptr_t base=so_mod.text_base;
    uintptr_t sum=so_symbol(&so_mod,"__aeabi_fadd");
    uintptr_t mul=so_symbol(&so_mod,"__aeabi_fmul");
    uintptr_t div=so_symbol(&so_mod,"__aeabi_fdiv");
    if (sum!=base+0x443ab4 || mul!=base+0x443cf8 || div!=base+0x443e90 ||
        *(uint32_t*)sum!=0xe1b02080 || *(uint32_t*)mul!=0xe3a0c0ff ||
        *(uint32_t*)div!=0xe3a0c0ff) return;
    // fsub and frsub already negate one operand and enter fadd.
    hook_addr(sum,(uintptr_t)fast_add);
    hook_addr(mul,(uintptr_t)fast_mul);
    hook_addr(div,(uintptr_t)fast_div);
    _log_print(LT_INFO,"VFP arithmetic enabled");
}

static void open_online_search(void *menu) {
    void (*award)(void *,const char *,int) =
        (void *)required_export("_ZN11GameManager23reportAchievementWithIDEPKci");
    void (*online_levels)(void *) = (void *)required_export("_ZN12CreatorLayer14onOnlineLevelsEv");
    void *state=manager();
    award(state,"geometry.ach.moreGames",100);
    save_manager(state);
    // The guest callback only accesses the keypad state inherited from CCLayer.
    online_levels(menu);
}

void so_patch(void) {
    accelerate_math();
    BIND(director,"_ZN7cocos2d10CCDirector14sharedDirectorEv");
    BIND(scene,"_ZN7cocos2d10CCDirector15getRunningSceneEv");
    BIND(children,"_ZN7cocos2d6CCNode11getChildrenEv");
    BIND(at,"_ZN7cocos2d7CCArray13objectAtIndexEj");
    BIND(count,"_ZN7cocos2d7CCArray5countEv");
    select_vt = required_export("_ZTV16LevelSelectLayer")+8;
    end_vt = required_export("_ZTV13EndLevelLayer")+8;
    play_vt = required_export("_ZTV9PlayLayer")+8;
    pause_vt = required_export("_ZTV10PauseLayer")+8;
    ui_vt = required_export("_ZTV7UILayer")+8;
    BIND(prev,"_ZN16LevelSelectLayer6onPrevEv");
    BIND(next,"_ZN16LevelSelectLayer6onNextEv");
    BIND(practice,"_ZNK9PlayLayer15getPracticeModeEv");
    BIND(add,"_ZN7UILayer7onCheckEv");
    BIND(remove_check,"_ZN7UILayer13onDeleteCheckEv");
    BIND(dispatcher,"_ZN7cocos2d15CCIMEDispatcher16sharedDispatcherEv");
    BIND(content,"_ZN7cocos2d15CCIMEDispatcher14getContentTextEv");
    BIND(erase,"_ZN7cocos2d15CCIMEDispatcher22dispatchDeleteBackwardEv");
    BIND(insert,"_ZN7cocos2d15CCIMEDispatcher18dispatchInsertTextEPKci");
    BIND(visit,"_ZN7cocos2d6CCNode5visitEv");
    BIND(dots,"_ZN15BoomScrollLayer10updateDotsEv");
    hook_addr(required_export("_ZN15BoomScrollLayer5visitEv"),(uintptr_t)scroll_visit);
    fix_picker_asset_paths();
    BIND(set_did_rate,"_ZN11GameManager14setDidRateGameEb");
    BIND(finish_review,"_ZN11GameManager30applicationWillEnterForegroundEv");
    BIND(save_manager,"_ZN8GManager4saveEv");
    hook_addr(required_export("_ZN11GameManager8rateGameEv"),(uintptr_t)unlock_review_icon);
    BIND(manager,"_ZN11GameManager11sharedStateEv");
    hook_addr(required_export("_ZN9MenuLayer11onMoreGamesEv"),(uintptr_t)open_online_search);
    levels_init();
}

#ifdef VITA3K_TEST
// Use only with a disposable emulator save, while a level is running.
void test_finish_scene(void) {
    void *layer=find(scene(director()),play_vt);
    if (!layer) return;
    void (*finish)(void *)=(void *)required_export("_ZN9PlayLayer13levelCompleteEv");
    _log_print(LT_INFO,"Testing completion scene");
    finish(layer);
}
#endif

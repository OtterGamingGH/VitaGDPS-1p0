#include "scheduling.h"
#include "gd.h"
#include "utils/logger.h"
#include <stdio.h>
#include <psp2/np/common.h>
#include <psp2/np/mgr.h>
#include <psp2/sysmodule.h>
#include <psp2/common_dialog.h>
#include <psp2/kernel/processmgr.h>
#include <vitaGL.h>
#include <so_util/so_util.h>

// The SDK exposes the imports, but does not yet declare the trophy dialog ABI.
typedef struct {
    uint32_t sdk_version;
    SceCommonDialogParam common;
    int context;
    uint32_t options;
    uint8_t reserved[128];
} TrophySetupParam;

typedef struct {
    int result;
    uint8_t reserved[128];
} TrophySetupResult;

extern int sceNpTrophySetupDialogInit(const TrophySetupParam *);
extern int sceNpTrophySetupDialogGetStatus(void);
extern int sceNpTrophySetupDialogGetResult(TrophySetupResult *);
extern int sceNpTrophySetupDialogAbort(void);
extern int sceNpTrophySetupDialogTerm(void);

extern int sceNpTrophyInit(void *);
extern int sceNpTrophyCreateContext(int *,const SceNpCommunicationId *,const SceNpCommunicationSignature *,uint64_t);
extern int sceNpTrophyCreateHandle(int *);
extern int sceNpTrophyGetTrophyUnlockState(int,int,uint32_t *,unsigned *);
extern int sceNpTrophyUnlockTrophy(int,int,int,int *);
extern int sceNpTrophyDestroyHandle(int);
extern int sceNpTrophyDestroyContext(int);
extern int sceNpTrophyTerm(void);
static int ctx,handle;
static char trophy_status[128]="Trophies are starting.";
const char *trophies_status(void) { return trophy_status; }
static uint32_t flags[16];
static const char *ids[]={
#include "achievement_ids.inc"
};
static void *(*shared)(void);
static bool (*earned)(void *,const char *);
static bool active;

static int register_pack(int context) {
    TrophySetupParam param = {0};
    param.sdk_version = PSP2_SDK_VERSION;
    _sceCommonDialogSetMagicNumber(&param.common);
    param.context = context;

    int rc = sceNpTrophySetupDialogInit(&param);
    _log_print(LT_INFO, "Trophy setup dialog init %08x", rc);
    if (rc < 0) return rc;

    uint64_t start = sceKernelGetProcessTimeWide();
    int status;
    do {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        vglSwapBuffers(GL_TRUE);
        status = sceNpTrophySetupDialogGetStatus();
        if (status != SCE_COMMON_DIALOG_STATUS_RUNNING) break;
        if (sceKernelGetProcessTimeWide() - start > 30000000ULL) {
            _log_print(LT_ERROR, "Trophy setup dialog timed out");
            int abort_rc = sceNpTrophySetupDialogAbort();
            _log_print(LT_INFO, "Trophy setup dialog abort %08x", abort_rc);
            uint64_t abort_start = sceKernelGetProcessTimeWide();
            while (status == SCE_COMMON_DIALOG_STATUS_RUNNING &&
                   sceKernelGetProcessTimeWide() - abort_start < 2000000ULL) {
                vglSwapBuffers(GL_TRUE);
                status = sceNpTrophySetupDialogGetStatus();
            }
            break;
        }
    } while (true);

    TrophySetupResult result = {0};
    rc = sceNpTrophySetupDialogGetResult(&result);
    int end = sceNpTrophySetupDialogTerm();
    _log_print(LT_INFO, "Trophy setup dialog status %d, get result %08x, result %d, term %08x",
               status, rc, result.result, end);
    if (rc < 0) return rc;
    if (end < 0) return end;
    return result.result == SCE_COMMON_DIALOG_RESULT_OK ? 0 : -1;
}

static bool init_pack(void) {
    FILE *f=fopen(DATA_PATH "disable-trophies.txt","rb");
    if (f) { fclose(f); snprintf(trophy_status,sizeof trophy_status,"Trophies disabled by disable-trophies.txt."); return false; }
    extern so_module so_mod;
    shared=(void *)so_symbol(&so_mod,"_ZN18AchievementManager11sharedStateEv");
    earned=(void *)so_symbol(&so_mod,"_ZN18AchievementManager19isAchievementEarnedEPKc");
    if (!shared || !earned) return false;
    static const SceNpCommunicationId id={.data="GDAS00001"};
    static const SceNpCommunicationSignature sign={0};
    unsigned count=0;
    static const SceNpCommunicationPassphrase pass={0};
    static const SceNpCommunicationConfig cfg={&id,&pass,&sign};
    int np=sceSysmoduleIsLoaded(SCE_SYSMODULE_NP);
    if (np!=0) np=sceSysmoduleLoadModule(SCE_SYSMODULE_NP);
    if (np>=0) np=sceNpInit(&cfg,NULL);
    _log_print(LT_INFO,"NP initialization %08x",np);
    const char *stage="module";
    int rc=sceSysmoduleIsLoaded(SCE_SYSMODULE_NP_TROPHY);
    if (rc!=0) rc=sceSysmoduleLoadModule(SCE_SYSMODULE_NP_TROPHY);
    if (rc<0) goto fail;
    stage="init";
    if ((rc=sceNpTrophyInit(NULL))<0) goto fail;
    stage="context";
    if ((rc=sceNpTrophyCreateContext(&ctx,&id,&sign,0))<0) goto term;
    stage="setup";
    if ((rc=register_pack(ctx))<0) goto destroy;
    stage="handle";
    if ((rc=sceNpTrophyCreateHandle(&handle))<0) goto destroy;
    stage="state";
    rc=sceNpTrophyGetTrophyUnlockState(ctx,handle,flags,&count);
    if (rc>=0 && count==sizeof ids/sizeof ids[0]) {
        snprintf(trophy_status,sizeof trophy_status,"Trophies ready (%u).",count);
        _log_print(LT_INFO,"Trophy pack ready, %u trophies",count);
        return true;
    }
    sceNpTrophyDestroyHandle(handle);
destroy:
    sceNpTrophyDestroyContext(ctx);
term:
    sceNpTrophyTerm();
fail:
    snprintf(trophy_status,sizeof trophy_status,"Trophies failed at %s (0x%08x, count %u). Check NoTrpDrm under *main.",stage,rc,count);
    _log_print(LT_ERROR,"Trophy pack unavailable at %s %08x count %u",stage,rc,count);
    return false;
}
#include <psp2/kernel/threadmgr.h>
#include <pthread.h>
#include <stdatomic.h>

enum { AWARDS = sizeof ids / sizeof ids[0] };
_Static_assert(AWARDS < 32, "expand unlock mask");
static SceUID wake;
// One job at a time. Only the game thread touches guest objects and status.
static atomic_int request, result;
static atomic_bool finished;
static void *unlock_worker(void *arg) {
    _log_print(LT_INFO,"Trophy worker CPU request %d",gd_background_core());
    (void)arg;
    while (sceKernelWaitSema(wake,1,NULL)>=0) {
        int i=atomic_load(&request), plat=-1;
        uint64_t start=sceKernelGetProcessTimeWide();
        int rc=sceNpTrophyUnlockTrophy(ctx,handle,i,&plat);
        unsigned elapsed=(unsigned)(sceKernelGetProcessTimeWide()-start);
        _log_print(LT_INFO,"Trophy %u result %x (%u us)",i,rc,elapsed);
        atomic_store(&result,rc);
        atomic_store(&finished,true);
    }
    return NULL;
}
void trophies_init(void) {
    if (!init_pack()) return;
    if (flags[0]==(1u<<AWARDS)-1) return;
    wake=sceKernelCreateSema("GD trophy",0,0,1,NULL);
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr,128*1024);
    if (wake>=0 && !pthread_create(&thread,&attr,unlock_worker,NULL)) {
        pthread_detach(thread);
        active=true;
    } else {
        if (wake>=0) sceKernelDeleteSema(wake);
        snprintf(trophy_status,sizeof trophy_status,"Trophy worker unavailable. Restart to sync.");
        _log_print(LT_ERROR,"%s",trophy_status);
    }
    pthread_attr_destroy(&attr);
}

void trophies_tick(unsigned frame) {
    static unsigned retry[AWARDS], pending;
    static int busy=-1;
    if (!active) return;
    if (busy>=0 && atomic_load(&finished)) {
        int rc=atomic_load(&result);
        if (rc>=0) {
            flags[0]|=1u<<busy;
            pending&=~(1u<<busy);
            snprintf(trophy_status,sizeof trophy_status,"Trophies ready. Last unlock #%d.",busy);
            if (flags[0]==(1u<<AWARDS)-1) active=false;
        } else {
            snprintf(trophy_status,sizeof trophy_status,"Trophy %d failed (0x%08x). Retrying.",busy,rc);
            retry[busy]=frame+1800;
        }
        busy=-1;
    }
    // Spread guest queries across frames, skipping queued and earned IDs.
    unsigned slot=frame%120;
    if (slot<AWARDS && !((flags[0]|pending)&(1u<<slot))) {
        void *m=shared();
        if (m && earned(m,ids[slot])) pending|=1u<<slot;
    }
    if (busy>=0 || !pending || frame%20) return;
    for (unsigned i=0;i<AWARDS;i++) {
        if (!(pending&(1u<<i)) || retry[i]>frame) continue;
        atomic_store(&finished,false);
        atomic_store(&request,i);
        if (sceKernelSignalSema(wake,1)>=0) busy=i;
        else retry[i]=frame+120;
        break;
    }
}

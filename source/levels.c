#include "gd.h"
#include "utils/logger.h"
#include <so_util/so_util.h>
#include <stdlib.h>
#include <string.h>

// Keep all Android C++ objects on the game's allocator. Only the game
// constructs, retains and destroys the response and its vector.
static void (*retain)(void *), (*release)(void *), (*ctor)(void *,void *);
static void *(*allocate)(unsigned);
static const char *(*url)(void *);
static void (*assign)(void *,const char *,const char *);
typedef struct { void *client, *req; } Job;
static Job jobs[16];
static unsigned head, tail;

static void enqueue(void *client, void *req) {
    if (!req || tail-head >= 16) return;
    retain(req);
    jobs[tail++ % 16]=(Job){client,req};
}

static void complete(Job job,const char *body) {
    uint8_t *req = job.req;
    uint8_t *response = allocate(64);
    ctor(response,req);
    response[28]=1;
    *(int *)(response+44)=200;
    assign(response+32,body,body+strlen(body));
    // ARM EABI member pointer: virtual flag in low bit of adjustment.
    uint8_t *target = *(uint8_t **)(req+48);
    uintptr_t fn = *(uintptr_t *)(req+52);
    int adjust = *(int *)(req+56);
    if (target && (fn || (adjust&1))) {
        target += adjust>>1;
        if (adjust&1) fn=*(uintptr_t *)(*(uintptr_t *)target+fn);
        ((void (*)(void *,void *,void *))fn)(target,job.client,response);
    }
    release(response);
    release(req);
}

void levels_init(void) {
    retain=(void *)required_export("_ZN7cocos2d8CCObject6retainEv");
    release=(void *)required_export("_ZN7cocos2d8CCObject7releaseEv");
    allocate=(void *)required_export("_Znwj");
    ctor=(void *)required_export("_ZN7cocos2d9extension14CCHttpResponseC1EPNS0_13CCHttpRequestE");
    url=(void *)required_export("_ZN7cocos2d9extension13CCHttpRequest6getUrlEv");
    assign=(void *)required_export("_ZNSt6vectorIcSaIcEE6assignIPKcEEvT_S5_");
    hook_addr(required_export("_ZN7cocos2d9extension12CCHttpClient4sendEPNS0_13CCHttpRequestE"),(uintptr_t)enqueue);
}

#include "share.h"
void levels_tick(void) {
    if (head == tail) return;
    Job j = jobs[head % 16];
    // CCHttpRequest::getRequestData uses the vector at offset 32.
    const char **data=(const char **)((uint8_t *)j.req+32);
    uintptr_t n=(uintptr_t)data[1]-(uintptr_t)data[0];
    static char post[100*1024+1];
    const char *answer="-1";
    const char *name=url(j.req);
    if (name && n && n<sizeof post && data[0]) {
        memcpy(post,data[0],n);
        post[n]=0;
        answer=share_request(name,post);
    }
    if (!answer) return;
    ++head;
    _log_print(LT_INFO, "Game request %s, reply bytes %u",name ? name : "unknown",strlen(answer));
    complete(j,answer);
}

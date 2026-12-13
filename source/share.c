#include "share.h"
#include "diagnostics.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <zlib.h>
#include <strings.h>
#include <pthread.h>
#include <stdatomic.h>
#include <curl/curl.h>
#ifndef HOST_TEST
#include "utils/logger.h"
#include "scheduling.h"
#include <psp2/net/net.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>
#define ROOTS "app0:/github.pem"
#else
#define ROOTS "/etc/ssl/certs/ca-certificates.crt"
#define _log_print(level,...) fprintf(stderr,__VA_ARGS__)
#endif

#define LIMIT 98304
typedef struct {
    uint32_t id, size, crc, song, length;
    char title[32], author[24], desc[128];
} Meta;
static bool clean(const char *text, size_t size) {
    for (size_t i=0;i<size;i++) {
        unsigned char c=text[i];
        if (!c) return true;
        if (c<32 || c>126 || strchr("#:|~&<>",c)) return false;
    }
    return false;
}

// Accept only bounded 1.0 settings and object records. Reject malformed
// key/value pairs before sending downloaded strings into the old parser.
static bool geometry(const char *p) {
    for (unsigned row=0; row<=5000 && *p; row++) {
        unsigned mask=0;
        for (;;) {
            int k;
            if (!row) {
                if (*p++!='k' || (*p!='S' && *p!='A')) return false;
                bool audio=*p++=='A';
                if (*p<'1'||*p>(audio?'1':'6')) return false;
                k=audio?7:*p-'0';
                ++p;
            } else {
                if (!isdigit((unsigned char)*p)) return false;
                char *end;
                long key=strtol(p,&end,10);
                if (key<1||key>10) return false;
                k=key; p=end;
            }
            if (*p++!=',' || (mask & (1u<<k))) return false;
            mask |= 1u<<k;
            char *end;
            double v=strtod(p,&end);
            if (end==p || end-p>12 || !isfinite(v) || fabs(v)>100000 ||
                strspn(p,"0123456789-.")!=(size_t)(end-p)) return false;
            if (!row && (v<0 || v>(k==7?6:255) || v!=(int)v)) return false;
            if (row && k==1 && (v<1 || v>41 || v!=(int)v)) return false;
            if (row && k==2 && (v < 0 || v > 60000)) return false;
            if (row && k==3 && (v < -1024 || v > 5000)) return false;
            p=end;
            if (*p==';') {p++; break;}
            if (*p++!=',') return false;
        }
        if (row ? (mask&14)!=14 : mask!=254) return false;
        if (!*p) return row>0;
    }
    return false;
}
static bool field(const char *p,const char *key,char *dst,size_t cap) {
    size_t n=strlen(key);
    *dst=0;
    while (p && *p) {
        if (!strncmp(p,key,n) && p[n]=='=') {
            p+=n+1;
            size_t len=strcspn(p,"&");
            if (len>=cap) return false;
            memcpy(dst,p,len); dst[len]=0;
            return true;
        }
        p=strchr(p,'&');
        if (p) ++p;
    }
    return false;
}
static unsigned number(const char *post,const char *key) {
    char tmp[16];
    return field(post,key,tmp,sizeof tmp)?strtoul(tmp,NULL,10):0;
}
typedef struct { unsigned id, difficulty, downloads, likes; } Stats;
static Stats catalog[2000];
static unsigned entries;
// Android 1.0 uses 10 for downloads, 11 for completions and 14 for likes.
static int record(char *out,size_t cap,Meta m,const char *data) {
    Stats st={0};
    for (unsigned i=0;i<entries;i++) if (catalog[i].id==m.id) { st=catalog[i]; break; }
    return snprintf(out,cap,"1:%u:2:%s:3:%s%s%s:5:1:6:%u:8:%u:9:%u:10:%u:11:0:12:%u:13:1:14:%u:15:%u",
                    m.id,m.title,m.desc,data?":4:":"",data?data:"",m.id,st.difficulty?10u:0u,10*st.difficulty,st.downloads,m.song,st.likes,m.length);
}
// One request at a time. Only the main thread touches Cocos objects.
#define REPO "OtterGamingGH/VitaGDPS-1p0-LEVELDATA"
#define RAW "https://raw.githubusercontent.com/" REPO "/main/levels/"
#define ISSUES "https://api.github.com/repos/" REPO "/issues"
static char code[192],endpoint[224],payload[LIMIT+512],query[128];
static char notice[360]="GitHub catalog. Share Level requires your GitHub token. No login is needed for downloads.";
static bool notify_user;
bool github_notice(void) {
    bool pending=notify_user;
    notify_user=false;
    return pending;
}
static char wire[450001],reply[LIMIT+1024];
static size_t used;
static unsigned page;
enum Action { SEARCH, DOWNLOAD, UPLOAD, LIKE, RATING, COUNT, AUTH_CHECK=7 };
static enum Action action;
static pthread_t worker;
static atomic_bool done;
static bool busy, initialized;
static long status;
static bool setup(void) {
    if (initialized) return true;
#ifndef HOST_TEST
    static unsigned char pool[512*1024] __attribute__((aligned(64)));
    if (sceSysmoduleIsLoaded(SCE_SYSMODULE_NET)!=0 &&
        sceSysmoduleLoadModule(SCE_SYSMODULE_NET)<0) return false;
    SceNetInitParam init={pool,sizeof pool,0};
    SceNetStatisticsInfo stats;
    if (sceNetGetStatisticsInfo(&stats,0)<0 && sceNetInit(&init)<0) return false;
#endif
    initialized=curl_global_init(CURL_GLOBAL_DEFAULT)==0;
    return initialized;
}
#ifndef HOST_TEST
bool gd_network_available(void) {
    static bool netctl_initialized;
    if (!setup()) return false;
    int state;
    if (sceNetCtlInetGetState(&state) < 0) {
        if (!netctl_initialized)
            netctl_initialized = sceNetCtlInit() >= 0;
        if (sceNetCtlInetGetState(&state) < 0)
            return false;
    }
    return state == SCE_NETCTL_STATE_CONNECTED;
}
#endif

const char *github_activity(void) {
    if (!busy) return NULL;
    switch (action) {
        case COUNT: return "Submitting public download count...";
        case UPLOAD: return "Uploading level to GitHub...";
        case AUTH_CHECK: return "Checking GitHub login...";
        case LIKE: case RATING: return "Sending vote to GitHub...";
        default: return NULL;
    }
}
const char *github_status(void) {
    return busy ? "GitHub request in progress." : notice;
}
static size_t collect(char *data,size_t size,size_t count,void *unused) {
    size_t n=size*count;
    if (n>=sizeof wire-used || memchr(data,0,n)) return 0;
    memcpy(wire+used,data,n);
    used+=n; wire[used]=0;
    return n;
}
static size_t discard_profile(char *data,size_t size,size_t count,void *unused) {
    return size*count;
}
static int transport_error;
#ifndef HOST_TEST
// Try Vita DNS directly only when curl did not resolve the host. Keep
// hostname, SNI and certificate verification unchanged.
static struct curl_slist *resolve_vita(void) {
    const char *host=action>=UPLOAD ? "api.github.com" : "raw.githubusercontent.com";
    int rid=sceNetResolverCreate("GDPS",NULL,0);
    if (rid<0) return NULL;
    SceNetInAddr addr;
    int rc=sceNetResolverStartNtoa(rid,host,&addr,2000000,1,0);
    if (rc<0) {
        _log_print(LT_INFO,"Vita DNS result %08x",rc);
        char absolute[64];
        snprintf(absolute,sizeof absolute,"%s.",host);
        rc=sceNetResolverStartNtoa(rid,absolute,&addr,2000000,1,0);
    }
    sceNetResolverDestroy(rid);
    char ip[32],entry[80];
    if (rc<0 || !sceNetInetNtop(SCE_NET_AF_INET,&addr,ip,sizeof ip)) return NULL;
    snprintf(entry,sizeof entry,"%s:443:%s",host,ip);
    return curl_slist_append(NULL,entry);
}
#endif
static void *transfer(void *arg) {
#ifndef HOST_TEST
    gd_background_core();
    // At cold boot Wi-Fi can still be joining when the crash prompt opens.
    for (int i=0;i<24 && !gd_network_available();i++) sceKernelDelayThread(250000);
#endif
    transport_error=CURLE_FAILED_INIT; status=0; used=0; wire[0]=0;
    CURL *c=curl_easy_init();
    if (c) {
        char auth[240];
        struct curl_slist *headers=curl_slist_append(NULL,"Content-Type: application/json");
        if (action>=UPLOAD) {
            snprintf(auth,sizeof auth,"Authorization: Bearer %s",code);
            struct curl_slist *authorized=curl_slist_append(headers,auth);
            explicit_bzero(auth,sizeof auth);
            explicit_bzero(code,sizeof code);
            if (!authorized) {
                curl_slist_free_all(headers);
                curl_easy_cleanup(c);
                atomic_store(&done,true);
                return NULL;
            }
            headers=authorized;
        }
        curl_easy_setopt(c,CURLOPT_URL,endpoint);
        curl_easy_setopt(c,CURLOPT_HTTPHEADER,headers);
        curl_easy_setopt(c,CURLOPT_USERAGENT,"VitaGDPS/1p0");
        if (action>=UPLOAD && action!=AUTH_CHECK) curl_easy_setopt(c,CURLOPT_POSTFIELDS,payload);
        curl_easy_setopt(c,CURLOPT_CAINFO,ROOTS);
        curl_easy_setopt(c,CURLOPT_SSL_VERIFYPEER,1L);
        curl_easy_setopt(c,CURLOPT_SSL_VERIFYHOST,2L);
        curl_easy_setopt(c,CURLOPT_FOLLOWLOCATION,0L);
#ifndef HOST_TEST
        curl_easy_setopt(c,CURLOPT_PROXY,"");
#endif
        curl_easy_setopt(c,CURLOPT_NOSIGNAL,1L);
        curl_easy_setopt(c,CURLOPT_CONNECTTIMEOUT,10L);
        curl_easy_setopt(c,CURLOPT_TIMEOUT,30L);
        curl_easy_setopt(c,CURLOPT_WRITEFUNCTION,action==AUTH_CHECK?discard_profile:collect);
        curl_easy_setopt(c,CURLOPT_IPRESOLVE,CURL_IPRESOLVE_V4);
        curl_easy_setopt(c,CURLOPT_HTTP_VERSION,CURL_HTTP_VERSION_1_1);
        CURLcode rc=curl_easy_perform(c);
        struct curl_slist *resolved=NULL;
        // Only retry a pre-connection failure. Never replay a possibly sent POST.
        if (rc==CURLE_COULDNT_RESOLVE_HOST || rc==CURLE_COULDNT_CONNECT) {
            _log_print(LT_INFO,"GitHub connection retry %d",rc);
#ifndef HOST_TEST
            sceKernelDelayThread(900000);
            if (rc==CURLE_COULDNT_RESOLVE_HOST) resolved=resolve_vita();
            if (resolved) curl_easy_setopt(c,CURLOPT_RESOLVE,resolved);
#endif
            rc=curl_easy_perform(c);
        }
        transport_error=rc;
        if (!rc) curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);
        else _log_print(LT_ERROR,"GitHub TLS/transport error %d",rc);
        curl_easy_cleanup(c);
        curl_slist_free_all(resolved);
        curl_slist_free_all(headers);
    }
    atomic_store(&done,true);
    return NULL;
}
static bool decimal(const char *v,unsigned lo,unsigned hi) {
    if (!v || !*v || strlen(v)>9 || strspn(v,"0123456789")!=strlen(v)) return false;
    unsigned n=strtoul(v,NULL,10);
    return n>=lo && n<=hi;
}
static bool parse(char *s,Meta *m,char **data) {
    char *id=strsep(&s,"|"), *name=strsep(&s,"|"), *author=strsep(&s,"|");
    char *desc=strsep(&s,"|"), *song=strsep(&s,"|"), *len=strsep(&s,"|");
    if (!decimal(id,10000,999999999) || !decimal(song,0,6) || !decimal(len,0,4)
        || !*name || !*author || !*desc || !clean(name,sizeof m->title)
        || !clean(author,sizeof m->author) || !clean(desc,sizeof m->desc)) return false;
    m->id=atoi(id); m->song=atoi(song); m->length=atoi(len);
    strcpy(m->title,name); strcpy(m->author,author); strcpy(m->desc,desc);
    *data=s;
    return true;
}
// The game has no pending-review response. Never give it a made-up public ID.
static const char *pending(const char *msg) {
    snprintf(notice,sizeof notice,"%s",msg);
    notify_user=true;
    return "-1";
}
static const char *result(void) {
    if (action>=UPLOAD) {
        explicit_bzero(code,sizeof code);
        if (status==201 && action>UPLOAD) return "1";
        if (status==201) return pending("Issue submitted to GitHub. Valid levels publish automatically. Check the issue for the level ID.");
        if (status==401) return pending("GitHub rejected the token. Check its expiration or replace github-token.txt.");
        if (status==403 || status==404)
            return pending("GitHub denied access. Check your token permissions and that you can open issues in the level repository.");
        if (!status) return pending("Could not reach GitHub. Check the connection, date and loader.log.");
        snprintf(notice,sizeof notice,"GitHub issue submission failed (HTTP %ld). Check the issue queue before retrying.",status);
        notify_user=true;
        return "-1";
    }
    if (status!=200 || !used) {
        snprintf(notice,sizeof notice,"GitHub unavailable (HTTP %ld). Check the connection, date and loader.log.",status);
        return "-1";
    }
    while (used && (wire[used-1]=='\n' || wire[used-1]=='\r')) wire[--used]=0;
    Meta m={0}; char *data;
    if (action==DOWNLOAD) {
        if (!parse(wire,&m,&data) || !data || m.id!=atoi(payload) ||
            strlen(data)>LIMIT || !geometry(data)) return "-1";
        record(reply,sizeof reply,m,data);
        return reply;
    }
    char *rest=wire,users[768]={0};
    unsigned bytes=0,u=0,n=0,total=0;
    entries=0;
    while (rest && *rest) {
        char *row=strsep(&rest,"\n");
        if (!parse(row,&m,&data) || !data || entries>=2000) return "-1";
        unsigned values[5];
        for (unsigned i=0;i<5;i++) {
            char *v=strsep(&data,"|");
            if (!decimal(v,0,i?999999999:5)) return "-1";
            values[i]=atoi(v);
        }
        if (data) return "-1";
        catalog[entries++]=(Stats){m.id,values[0],values[1],values[2]};
        char id[16];
        snprintf(id,sizeof id,"%u",m.id);
        if (*query && !strcasestr(m.title,query) && strcmp(query,id)) continue;
        if (++total>2000) return "-1";
        if (total<=page*10 || n>=10) continue;
        n++;
        if (bytes) reply[bytes++]='|';
        bytes+=record(reply+bytes,sizeof reply-bytes,m,NULL);
        u+=snprintf(users+u,sizeof users-u,"%s%u:%s",u?"|":"",m.id,m.author);
    }
    if (!n) return "-1";
    snprintf(reply+bytes,sizeof reply-bytes,"#%s#%u:%u:10",users,total,page*10);
    return reply;
}

static void encode(char *dst,const unsigned char *buf,size_t len) {
    static const char b64[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i=0;i<len;i+=3) {
        unsigned v=buf[i]<<16;
        if (i+1<len) v|=buf[i+1]<<8;
        if (i+2<len) v|=buf[i+2];
        *dst++=b64[v>>18]; *dst++=b64[(v>>12)&63];
        *dst++=i+1<len?b64[(v>>6)&63]:'=';
        *dst++=i+2<len?b64[v&63]:'=';
    }
    *dst=0;
}
static bool prepare_issue(const char *post) {
    char title[32],desc[128];
    static char data[LIMIT+1],body[65000];
    static unsigned char packed[48741];
    unsigned song=number(post,"audioTrack"),length=number(post,"levelLength");
    if (!field(post,"levelString",data,sizeof data) || !geometry(data) ||
        !field(post,"levelName",title,sizeof title) || !*title || !clean(title,sizeof title)
        || song>6 || length>4) return false;
    field(post,"levelDesc",desc,sizeof desc);
    if (!*desc) strcpy(desc,"Shared on Vita");
    if (!clean(desc,sizeof desc)) return false;
    snprintf(payload,sizeof payload,"%s|%s|%u|%u|%s",title,desc,song,length,data);
    uLongf len=sizeof packed;
    if (compress2(packed,&len,(const Bytef *)payload,strlen(payload),6)!=Z_OK) return false;
    strcpy(body,"GD1v1 ");
    encode(body+6,packed,len);
    unsigned crc=(unsigned)crc32(0,packed,len);
    // Only the encoded level and a generated title are transmitted.
    snprintf(payload,sizeof payload,"{\"title\":\"GD1 submission %08x\",\"body\":\"%s\"}",crc,body);
    return true;
}
static bool read_github_token(void) {
    FILE *f=fopen(DATA_PATH "github-token.txt","rb");
    if (!f) return false;

    // Accept a single token plus optional surrounding ASCII whitespace.
    // Read one extra byte so oversized or truncated tokens fail locally.
    char input[256];
    const char *spaces=" \t\r\n";
    size_t bytes=fread(input,1,sizeof input,f);
    bool complete=feof(f) && !ferror(f);
    fclose(f);
    bool valid=false;
    if (complete && bytes && bytes<sizeof input && !memchr(input,0,bytes)) {
        input[bytes]=0;
        char *token=input;
        if (bytes>=3 && !memcmp(token,"\xef\xbb\xbf",3)) token+=3;
        token+=strspn(token,spaces);
        size_t length=strcspn(token,spaces);
        if (strspn(token+length,spaces)==strlen(token+length)) {
            token[length]=0;
            const size_t prefix=!strncmp(token,"github_pat_",11) ? 11 :
                                !strncmp(token,"ghp_",4) ? 4 : 0;
            const char *allowed="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_";
            valid=prefix && length>=prefix+30 && length<sizeof code &&
                strspn(token+prefix,allowed)==length-prefix;
            if (valid) memcpy(code,token,length+1);
        }
    }
    explicit_bzero(input,sizeof input);
    return valid;
}
// One local entry per level and action. Never store credentials or profile data.
#define HISTORY DATA_PATH "level-activity.txt"
#define PUBLIC_COUNTS DATA_PATH "count-downloads.txt"
#define PRIVATE_COUNTS DATA_PATH "private-downloads.txt"
static unsigned activity_id;
static enum { IDLE, ASK, PRIVATE_ONLY, SHARE_COUNT } download_choice;
static bool exists_flag(const char *path) {
    FILE *f=fopen(path,"rb");
    if (!f) return false;
    fclose(f);
    return true;
}
static void remember_activity(unsigned id,const char *kind) {
    char row[48],line[64];
    snprintf(row,sizeof row,"%u %s\n",id,kind);
    FILE *f=fopen(HISTORY,"r");
    if (f) {
        while (fgets(line,sizeof line,f)) {
            if (!strcmp(line,row)) { fclose(f); return; }
        }
        fclose(f);
    }
    f=fopen(HISTORY,"a");
    if (f) {
        int ok=fputs(row,f);
        if (!fclose(f) && ok>=0) return;
    }
    _log_print(LT_ERROR,"Could not save level activity");
}
bool download_prompt_needed(void) { return download_choice==ASK; }
void download_prompt_answer(int answer) {
    if (download_choice!=ASK) return;
    download_choice=answer>0 ? SHARE_COUNT : PRIVATE_ONLY;
    if (answer<0) return;
    FILE *f=fopen(answer?PUBLIC_COUNTS:PRIVATE_COUNTS,"w");
    if (f) fclose(f);
}
static void activity(unsigned id,const char *label) {
    activity_id=id;
    strcpy(endpoint,ISSUES);
    snprintf(payload,sizeof payload,"{\"title\":\"Level %u activity\",\"body\":\"VITA1 %u %s\"}",id,id,label);
}
static void start_worker(void) {
    atomic_store(&done,false);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr,384*1024);
    int rc=pthread_create(&worker,&attr,transfer,NULL);
    pthread_attr_destroy(&attr);
    busy=rc==0;
}

const char *github_check(void) {
    if (busy) return "Another GitHub request is running.";
    if (!read_github_token()) {
        _log_print(LT_ERROR,"GitHub check token missing or invalid");
        strcpy(notice,"Check ux0:data/vitagdps/github-token.txt. Save one plain-text token without quotes.");
    } else if (!setup()) {
        strcpy(notice,"Network initialization failed.");
    } else {
        action=AUTH_CHECK;
        strcpy(endpoint,"https://api.github.com/user");
        start_worker();
        if (busy) return NULL;
        strcpy(notice,"Could not start GitHub check.");
    }
    explicit_bzero(code,sizeof code);
    return notice;
}
void github_background_tick(void) {
    if (busy && action==AUTH_CHECK && atomic_load(&done)) {
        pthread_join(worker,NULL);
        busy=false;
        explicit_bzero(code,sizeof code);
        _log_print(LT_INFO,"GitHub check HTTP %ld transport %d",status,transport_error);
        if (status==200) strcpy(notice,"GitHub accepted the token. Posting also requires Issues write access to VitaGDPS-1p0-LEVELDATA.");
        else if (status==401) strcpy(notice,"GitHub rejected the token (401). Check expiry or replace github-token.txt.");
        else if (status) snprintf(notice,sizeof notice,"GitHub check HTTP %ld. Check access and rate limits.",status);
        else snprintf(notice,sizeof notice,"GitHub check failed before authentication. Network error %d (%s).",transport_error,curl_easy_strerror(transport_error));
        notify_user=true;
    }
}
const char *share_request(const char *url,const char *post) {
    if (download_choice!=IDLE) {
        if (download_choice==ASK) return NULL;
        bool share=download_choice==SHARE_COUNT;
        download_choice=IDLE;
        if (!share || !read_github_token()) return reply;
        action=COUNT;
        activity(activity_id,"download");
        goto start;
    }
    if (busy) {
        if (action==AUTH_CHECK) return NULL;
        if (!atomic_load(&done)) return NULL;
        pthread_join(worker,NULL);
        busy=false;
        _log_print(LT_INFO,"GitHub request %d HTTP %d",action,(int)status);
        if (action==COUNT) {
            explicit_bzero(code,sizeof code);
            if (status==201) remember_activity(activity_id,"download-submitted");
            else pending("Level downloaded. GitHub did not confirm the public count. Your local history was saved.");
            return reply;
        }
        if (action==LIKE && status==201) remember_activity(activity_id,"like-submitted");
        const char *answer=result();
        if (action!=DOWNLOAD || answer!=reply) return answer;
        activity_id=atoi(payload);
        remember_activity(activity_id,"download");
        if (exists_flag(PRIVATE_COUNTS) || !read_github_token()) return answer;
        if (!exists_flag(PUBLIC_COUNTS)) {
            explicit_bzero(code,sizeof code);
            download_choice=ASK;
            return NULL;
        }
        action=COUNT;
        activity(activity_id,"download");
        goto start;

    }
    if (strstr(url,"updateGJUserName.php")) return "1";
    if (strstr(url,"getGJLevels.php")) {
        action=SEARCH;
        field(post,"str",query,sizeof query);
        for (char *p=query;*p;p++) if (*p=='+') *p=' ';
        page=number(post,"page");
        if (page>199) return "-1";
        // Avoid stale raw GitHub responses across subsequent catalog requests.
        snprintf(endpoint,sizeof endpoint,RAW "browse.txt?v=%lu",(unsigned long)time(NULL));
    } else if (strstr(url,"downloadGJLevel.php")) {
        action=DOWNLOAD;
        snprintf(payload,sizeof payload,"%u",number(post,"levelID"));
        if (!decimal(payload,10000,999999999)) return "-1";
        snprintf(endpoint,sizeof endpoint,RAW "%s.gd1",payload);
    } else if (strstr(url,"likeGJLevel.php") || strstr(url,"rateGJLevel.php")) {
        unsigned id=number(post,"levelID"),rating=number(post,"rating");
        action=strstr(url,"likeGJLevel.php")?LIKE:RATING;
        if (id<10000 || id>999999999 || (action==RATING && (rating<1 || rating>5))) return "-1";
        if (!read_github_token()) return pending("Public likes and ratings require github-token.txt.");
        char label[32];
        snprintf(label,sizeof label,"rating %u",rating);
        activity(id,action==LIKE?"like":label);
    } else if (strstr(url,"uploadGJLevel.php")) {
        action=UPLOAD;
        if (!prepare_issue(post)) return pending("Could not prepare the submission. Check level data and size.");
        if (!read_github_token())
            return pending("Share Level requires your GitHub token in ux0:data/vitagdps/github-token.txt. Save one token in the file and retry.");
        strcpy(endpoint,ISSUES);
    } else return "-1";
start:
    if (!setup()) {
        explicit_bzero(code,sizeof code);
        return action==COUNT ? reply : action>=UPLOAD ? pending("Could not start GitHub networking.") : "-1";
    }
    start_worker();
    if (busy) return NULL;
    explicit_bzero(code,sizeof code);
    return action==COUNT ? reply : action>=UPLOAD ? pending("Could not start GitHub submission.") : "-1";
}

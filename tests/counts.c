// Run in a fresh temporary directory. Mock only the HTTP transport.
#ifndef HOST_TEST
#define HOST_TEST
#endif
#define DATA_PATH "./"
#include <assert.h>
#include <unistd.h>
#include <curl/curl.h>
static CURLcode mock(CURL *c);
#define curl_easy_perform mock
#include "../source/share.c"
static int posts;
static CURLcode mock(CURL *c) {
    if (action==DOWNLOAD) {
        strcpy(wire,"261212001|Level Easy|MrArchiver|Original|0|3|kS1,40,kS2,125,kS3,255,kS4,0,kS5,102,kS6,255,kA1,0;1,1,2,405,3,105;");
        used=strlen(wire);
    } else {
        assert((action==COUNT && strstr(payload,"VITA1 261212001 download")) ||
               (action==LIKE && strstr(payload,"VITA1 261212001 like")));
        posts++;
    }
    return CURLE_OK;
}
static const char *run(const char *route,int decision) {
    const char *value;
    while (1) {
        if (busy && atomic_load(&done)) status=action==DOWNLOAD?200:201;
        else if (busy) { usleep(1000); continue; }
        value=share_request(route,"levelID=261212001");
        if(value) return value;
        if(download_prompt_needed()) {
            assert(decision>=0);
            download_prompt_answer(decision);
        }
    }
}
int main(void) {
    alarm(10);
    assert(!exists_flag("github-token.txt"));
    const char *get="downloadGJLevel.php";
    assert(strstr(run(get,-1),":4:kS1") && !posts);
    FILE *f=fopen("github-token.txt","wx");assert(f);
    fputs("ghp_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMN",f);fclose(f);
    assert(strstr(run(get,0),":4:kS1") && exists_flag(PRIVATE_COUNTS));
    assert(strstr(run(get,-1),":4:kS1") && !posts);
    remove(PRIVATE_COUNTS);
    assert(strstr(run(get,1),":4:kS1") && posts==1 && exists_flag(PUBLIC_COUNTS));
    assert(strstr(run(get,-1),":4:kS1") && posts==2);
    assert(!strcmp(run("likeGJLevel.php",-1),"1") && posts==3);
    f=fopen(HISTORY,"r");assert(f);
    char text[256]={0};fread(text,1,sizeof text-1,f);fclose(f);
    assert(!strcmp(text,"261212001 download\n261212001 download-submitted\n261212001 like-submitted\n"));
    remove("github-token.txt");
    puts("PASS private, public, anonymous, remembered choice and unique local activity");
}

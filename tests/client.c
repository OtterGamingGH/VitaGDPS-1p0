#ifndef HOST_TEST
#define HOST_TEST
#endif
#define DATA_PATH "./"
#include "../source/share.c"
#include <assert.h>
#include <unistd.h>
static const char *request(const char *route,const char *post) {
    const char *r;
    while (!(r=share_request(route,post))) usleep(1000);
    return r;
}
int main(void) {
    const char *post="secret=ignored&udid=private&levelName=New Trial&levelDesc=Test&audioTrack=0&levelLength=1&levelString=kS1,40,kS2,125,kS3,255,kS4,0,kS5,102,kS6,255,kA1,0;1,1,2,405,3,105;";
    assert(!strcmp(share_request("uploadGJLevel.php",post),"-1") && github_notice());
    assert(strstr(github_status(),"requires your GitHub token"));
    assert(!busy && !initialized);
    assert(!strstr(payload,"private") && !strstr(payload,"ignored"));

    const char *samples[] = {
        "ghp_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMN",
        "github_pat_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMN\r\n",
        "ghp_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMN extra",
        "github_pat_short"
    };
    for (unsigned i=0;i<sizeof samples/sizeof samples[0];i++) {
        FILE *f=fopen("github-token.txt","wbx");
        assert(f);
        assert(fputs(samples[i],f)>=0 && !fclose(f));
        assert(read_github_token()==(i<2));
        explicit_bzero(code,sizeof code);
        assert(!remove("github-token.txt"));
    }
    assert(!geometry("kS1,1;1,1,2,3,3,5;"));
    assert(strstr(request("getGJLevels.php","str=Level+Easy&page=0"),"261212001:2:Level Easy"));
    assert(strstr(request("getGJLevels.php","str=261212001&page=0"),"Level Easy"));
    assert(strstr(request("downloadGJLevel.php","levelID=261212001"),":4:kS1,40"));
    puts("PASS native client token requirement, live GitHub search and download");
}

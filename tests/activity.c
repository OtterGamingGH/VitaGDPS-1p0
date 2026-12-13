#ifndef HOST_TEST
#define HOST_TEST
#endif
#define DATA_PATH "./"
#include "../source/share.c"
#include <assert.h>

int main(void) {
    assert(!exists_flag("github-token.txt"));
    status=200;
    action=SEARCH;
    strcpy(wire,"11940|Level Easy|MrArchiver|Original by Cody|0|3|2|42|7|3|6\n");
    used=strlen(wire);
    assert(strstr(result(),":8:10:9:20:10:42:11:0:12:0:13:1:14:7:"));
    strcpy(wire,"11940|Level Easy|MrArchiver|Original by Cody|0|3|9|42|7|3|6");
    used=strlen(wire);
    assert(!strcmp(result(),"-1"));
    assert(!strcmp(share_request("rateGJLevel.php","levelID=11940&rating=6"),"-1"));
    assert(!strcmp(share_request("likeGJLevel.php","levelID=11940"),"-1"));
    assert(!busy && !initialized);
    activity(11940,"rating 2");
    assert(strstr(payload,"VITA1 11940 rating 2"));
    action=RATING;
    status=201;
    assert(!strcmp(result(),"1"));
    puts("PASS stats parser, vote validation, missing token, issue encoding, acknowledgement");
}

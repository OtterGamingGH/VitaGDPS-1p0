#include "diagnostics.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <zlib.h>
#include <stdarg.h>
#ifndef HOST_TEST
#include "share.h"
#include "utils/dialog.h"
#include "utils/logger.h"
#include <psp2/io/dirent.h>
#include <psp2/message_dialog.h>
#include <vitaGL.h>
#endif

static void append(char *dst,size_t cap,const char *fmt,...) {
    size_t n=strlen(dst);
    if (n>=cap) return;
    va_list ap;
    va_start(ap,fmt);
    vsnprintf(dst+n,cap-n,fmt,ap);
    va_end(ap);
}

// Reconstruct known messages instead of attempting to blacklist private values.
void report_log(char *dst,size_t cap) {
    dst[0]=0;
    FILE *f=fopen(DATA_PATH "loader.log","rb");
    if (!f) return;
    if (fseek(f,0,SEEK_END)==0 && ftell(f)>12288) fseek(f,-12288,SEEK_END);
    else rewind(f);
    char line[512],rows[48][108];
    unsigned count=0;
    while (fgets(line,sizeof line,f)) {
        char *p;
        unsigned a,b;
        int n;
        char row[108]={0};
        if ((p=strstr(line,"GitHub request ")) && sscanf(p,"GitHub request %u HTTP %u",&a,&b)==2)
            snprintf(row,sizeof row,"GitHub request %u HTTP %u",a,b);
        else if ((p=strstr(line,"GitHub TLS/transport error ")) && sscanf(p,"GitHub TLS/transport error %d",&n)==1)
            snprintf(row,sizeof row,"GitHub TLS/transport error %d",n);
        else if ((p=strstr(line,"Trophy ")) && sscanf(p,"Trophy %u result %x",&a,&b)==2)
            snprintf(row,sizeof row,"Trophy %u result %08x",a,b);
        else if ((p=strstr(line,"NP initialization ")) && sscanf(p,"NP initialization %x",&a)==1)
            snprintf(row,sizeof row,"NP initialization %08x",a);
        else if ((p=strstr(line,"Trophy pack unavailable at "))) {
            char stage[16];
            if (sscanf(p,"Trophy pack unavailable at %15[a-z] %x count %u",stage,&a,&b)==3)
                snprintf(row,sizeof row,"Trophy pack unavailable at %s %08x count %u",stage,a,b);
        } else if ((p=strstr(line,"IME open result ")) && sscanf(p,"IME open result %x",&a)==1)
            snprintf(row,sizeof row,"IME open result %08x",a);
        else {
            const char *known[]={"Trophy pack ready","IME finished",
                "Vita audio opened","Music resumed","Could not write save","Playing original music",
                "Game request","VitaGDPS boot","First original game frame presented",NULL};
            for (int i=0;known[i];i++) if (strstr(line,known[i])) {
                strcpy(row,known[i]);
                break;
            }
        }
        if (*row) strcpy(rows[count++%48],row);
    }
    fclose(f);
    if (!count) return;
    append(dst,cap,"\\n\\nFiltered loader.log\\n\\n~~~text\\n");
    for (unsigned i=count>48?count-48:0;i<count;i++) append(dst,cap,"%s\\n",rows[i%48]);
    append(dst,cap,"~~~");
}

static uint32_t word(const unsigned char *p) {
    uint32_t value;
    memcpy(&value,p,4);
    return value;
}
// Read bounded ELF notes only. Never copy memory pages, stacks, names or strings.
int dump_summary(const char *path,char *dst,size_t cap) {
    dst[0]=0;
    gzFile f=gzopen(path,"rb");
    if (!f) return 0;
    unsigned char *data=malloc(131072);
    int len=data?gzread(f,data,131072):0;
    gzclose(f);
    int matched=0;
    if (len<52 || memcmp(data,"\177ELF\1\1",6) || word(data+16)!=0x00280004 ||
        word(data+28)!=52 || data[42]!=32 || data[43]) goto end;
    unsigned count=data[44]+256u*data[45];
    if (count>((unsigned)len-52)/32) goto end;
    for (unsigned i=0;i<count;i++) {
        unsigned char *ph=data+52+i*32;
        if (word(ph)!=4) continue;
        unsigned off=word(ph+4),size=word(ph+16);
        if (off>(unsigned)len || size>(unsigned)len-off || size<40) continue;
        unsigned char *note=data+off;
        if (word(note)!=16) continue;
        if (size>=54 && !memcmp(note+12,"PROCESS_INFO",13) && !memcmp(note+44,"GDAS00001",10)) matched=1;
        if (!memcmp(note+12,"THREAD_REG_INFO",16) && word(note+28)==17 && word(note+36)==376) {
            unsigned n=word(note+32);
            if (!n || n>(size-36)/376) continue;
            append(dst,cap,"\\n\\nVitaGDPS crash minidump (ARM)\\n\\n~~~text\\n");
            for (unsigned j=0;j<n && j<32;j++) {
                unsigned char *reg=note+36+j*376;
                append(dst,cap,"Thread %u PC %08x LR %08x\\n",j,word(reg+68),word(reg+64));
            }
            append(dst,cap,"~~~");
        }
    }
end:
    free(data);
    if (!matched) dst[0]=0;
    return matched;
}


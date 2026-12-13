#include "android_compat.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>

const char *gd_android_path(const char *path, char mapped[GD_PATH_MAX]) {
    const char prefix[] = "/data/data/com.robtopx.geometryjump/";
    if (strncmp(path, prefix, sizeof(prefix) - 1) != 0)
        return path;
    int length = snprintf(mapped, GD_PATH_MAX, DATA_PATH "save/%s", path + sizeof(prefix) - 1);
    if (length < 0 || length >= GD_PATH_MAX) {
        errno = ENAMETOOLONG;
        return NULL;
    }
    return mapped;
}

int gd_ftime(void *result) {
    struct {
        int32_t time;
        uint16_t millitm;
        int16_t timezone;
        int16_t dstflag;
    } *out = result;
    struct timeval now;
    if (gettimeofday(&now, NULL) < 0)
        return -1;
    out->time = (int32_t)now.tv_sec;
    out->millitm = (uint16_t)(now.tv_usec / 1000);
    out->timezone = 0;
    out->dstflag = 0;
    return 0;
}

int gd_fpclassifyd(double value) {
    switch (fpclassify(value)) {
        case FP_INFINITE: return 1;
        case FP_ZERO: return 0x10;
        case FP_SUBNORMAL: return 0x08;
        case FP_NORMAL: return 4;
        default: return 0x02;
    }
}

struct passwd *gd_getpwuid(uid_t uid) {
    (void)uid;
    return NULL;
}

unsigned int gd_alarm(unsigned int seconds) {
    (void)seconds;
    return 0;
}

#ifndef GD_ANDROID_COMPAT_H
#define GD_ANDROID_COMPAT_H

#include <pwd.h>
#include <stdint.h>

#define GD_PATH_MAX 512

const char *gd_android_path(const char *path, char mapped[GD_PATH_MAX]);
int gd_ftime(void *result);
int gd_fpclassifyd(double value);
struct passwd *gd_getpwuid(uid_t uid);
unsigned int gd_alarm(unsigned int seconds);

#endif

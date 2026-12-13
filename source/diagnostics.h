#pragma once
#include <stddef.h>
// Already escaped for inclusion in the JSON string. No free-form user data.
void report_log(char *out,size_t cap);
int dump_summary(const char *path,char *out,size_t cap);


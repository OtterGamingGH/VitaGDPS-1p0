#pragma once
#include <stdbool.h>
bool github_notice(void);
const char *github_status(void);
// NULL means the download is still pending.
const char *share_request(const char *url, const char *post);

void github_background_tick(void);
const char *github_check(void);
const char *github_activity(void);

bool download_prompt_needed(void);
void download_prompt_answer(int answer);

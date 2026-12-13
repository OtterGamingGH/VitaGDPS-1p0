/*
 * Copyright (C) 2021      Andy Nguyen
 * Copyright (C) 2021      fgsfds
 * Copyright (C) 2022-2023 Volodymyr Atamanenko
 *
 * This software may be modified and distributed under the terms
 * of the MIT license. See the LICENSE file for details.
 */

#include "utils/dialog.h"

#include <psp2/ctrl.h>
#include <psp2/ime_dialog.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/message_dialog.h>

#include <vitaGL.h>

static uint16_t ime_title_utf16[SCE_IME_DIALOG_MAX_TITLE_LENGTH];
static uint16_t ime_initial_text_utf16[SCE_IME_DIALOG_MAX_TEXT_LENGTH];
static uint16_t ime_input_text_utf16[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1];
static uint8_t ime_input_text_utf8[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1];

void _utf16_to_utf8(const uint16_t *src, uint8_t *dst) {
    for (int i = 0; src[i]; i++) {
        if ((src[i] & 0xFF80) == 0) {
            *(dst++) = src[i] & 0xFF;
        } else if((src[i] & 0xF800) == 0) {
            *(dst++) = ((src[i] >> 6) & 0xFF) | 0xC0;
            *(dst++) = (src[i] & 0x3F) | 0x80;
        } else if((src[i] & 0xFC00) == 0xD800 && (src[i + 1] & 0xFC00) == 0xDC00) {
            *(dst++) = (((src[i] + 64) >> 8) & 0x3) | 0xF0;
            *(dst++) = (((src[i] >> 2) + 16) & 0x3F) | 0x80;
            *(dst++) = ((src[i] >> 4) & 0x30) | 0x80 | ((src[i + 1] << 2) & 0xF);
            *(dst++) = (src[i + 1] & 0x3F) | 0x80;
            i += 1;
        } else {
            *(dst++) = ((src[i] >> 12) & 0xF) | 0xE0;
            *(dst++) = ((src[i] >> 6) & 0x3F) | 0x80;
            *(dst++) = (src[i] & 0x3F) | 0x80;
        }
    }

    *dst = '\0';
}

void _utf8_to_utf16(const uint8_t *src, uint16_t *dst) {
    for (int i = 0; src[i];) {
        if ((src[i] & 0xE0) == 0xE0) {
            *(dst++) = ((src[i]&0x0F) <<12) | ((src[i+1]&0x3F) <<6) | (src[i+2]&0x3F);
            i += 3;
        } else if ((src[i] & 0xC0) == 0xC0) {
            *(dst++) = ((src[i] & 0x1F) << 6) | (src[i + 1] & 0x3F);
            i += 2;
        } else {
            *(dst++) = src[i];
            i += 1;
        }
    }

    *dst = '\0';
}

int init_ime_dialog(const char *title, const char *initial_text) {
    sceClibMemset(ime_title_utf16, 0, sizeof(ime_title_utf16));
    sceClibMemset(ime_initial_text_utf16, 0, sizeof(ime_initial_text_utf16));
    sceClibMemset(ime_input_text_utf16, 0, sizeof(ime_input_text_utf16));
    sceClibMemset(ime_input_text_utf8, 0, sizeof(ime_input_text_utf8));

    _utf8_to_utf16((uint8_t *)title, ime_title_utf16);
    _utf8_to_utf16((uint8_t *)initial_text, ime_initial_text_utf16);

    SceImeDialogParam param;
    sceImeDialogParamInit(&param);

    param.supportedLanguages = 0x0001FFFF;
    param.languagesForced = SCE_TRUE;
    param.type = SCE_IME_TYPE_BASIC_LATIN;
    param.title = ime_title_utf16;
    param.maxTextLength = 128;
    param.dialogMode = SCE_IME_DIALOG_DIALOG_MODE_WITH_CANCEL;
    param.initialText = ime_initial_text_utf16;
    param.inputTextBuffer = ime_input_text_utf16;

    return sceImeDialogInit(&param);
}

char *get_ime_dialog_result(void) {
    if (sceImeDialogGetStatus() != SCE_COMMON_DIALOG_STATUS_FINISHED)
        return NULL;

    SceImeDialogResult result;
    sceClibMemset(&result, 0, sizeof(SceImeDialogResult));
    sceImeDialogGetResult(&result);
    if (result.button == SCE_IME_DIALOG_BUTTON_ENTER)
        _utf16_to_utf8(ime_input_text_utf16, ime_input_text_utf8);
    sceImeDialogTerm();
    // For some reason analog stick stops working after ime
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    sceCtrlSetSamplingModeExt(SCE_CTRL_MODE_ANALOG_WIDE);

    return result.button == SCE_IME_DIALOG_BUTTON_ENTER ? (char *)ime_input_text_utf8 : NULL;
}

// Dialog state is owned by the main thread. A transfer has no meaningful
// percentage while DNS, TLS or the GitHub response is pending.
int sending_dialog(const char *message) {
    static int open, closing;
    if (open) {
        int state=sceMsgDialogGetStatus();
        if (state==SCE_COMMON_DIALOG_STATUS_FINISHED) {
            sceMsgDialogTerm();
            open=closing=0;
        } else if (state==SCE_COMMON_DIALOG_STATUS_RUNNING) {
            if (!message && !closing) closing=sceMsgDialogAbort()>=0;
            return 1;
        } else open=closing=0;
    }
    if (!message) return 0;
    SceMsgDialogUserMessageParam msg={0};
    msg.buttonType=SCE_MSG_DIALOG_BUTTON_TYPE_NONE;
    msg.msg=(SceChar8 *)message;
    SceMsgDialogParam param;
    sceMsgDialogParamInit(&param);
    param.mode=SCE_MSG_DIALOG_MODE_USER_MSG;
    param.userMsgParam=&msg;
    open=sceMsgDialogInit(&param)>=0;
    return open;
}

// A moving highlight keeps the wait visible even without system fonts.
void draw_sending_activity(void) {
    GLint box[4];
    GLfloat color[4];
    GLboolean enabled=glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_SCISSOR_BOX,box);
    glGetFloatv(GL_COLOR_CLEAR_VALUE,color);
    glEnable(GL_SCISSOR_TEST);
    int phase=(sceKernelGetProcessTimeWide()/4500)%432;
    int x=phase<=216?phase:432-phase;
    glScissor(344,54,272,18);
    glClearColor(0.02f,0.06f,0.13f,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(347,57,266,12);
    glClearColor(0.12f,0.27f,0.39f,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(347+x,57,50,12);
    glClearColor(0.14f,0.96f,0.91f,1);
    glClear(GL_COLOR_BUFFER_BIT);
    glClearColor(color[0],color[1],color[2],color[3]);
    glScissor(box[0],box[1],box[2],box[3]);
    if (!enabled) glDisable(GL_SCISSOR_TEST);
}

int init_msg_dialog(const char *msg) {
    SceMsgDialogUserMessageParam msg_param;
    sceClibMemset(&msg_param, 0, sizeof(msg_param));
    msg_param.buttonType = SCE_MSG_DIALOG_BUTTON_TYPE_OK;
    msg_param.msg = (SceChar8 *)msg;

    SceMsgDialogParam param;
    sceMsgDialogParamInit(&param);
    _sceCommonDialogSetMagicNumber(&param.commonParam);
    param.mode = SCE_MSG_DIALOG_MODE_USER_MSG;
    param.userMsgParam = &msg_param;

    return sceMsgDialogInit(&param);
}

int get_msg_dialog_result(void) {
    if (sceMsgDialogGetStatus() != SCE_COMMON_DIALOG_STATUS_FINISHED)
        return 0;
    sceMsgDialogTerm();
    return 1;
}

void fatal_error(const char *fmt, ...) {
    va_list list;
    char string[512];

    va_start(list, fmt);
    sceClibVsnprintf(string, sizeof(string), fmt, list);
    va_end(list);

    vglInit(0);

    init_msg_dialog(string);

    while (!get_msg_dialog_result())
        vglSwapBuffers(GL_TRUE);

    sceKernelExitProcess(0);

    sceKernelExitProcess(0);
    while (1);
}

// Copyright (C) 2015 Amlogic, Inc. All rights reserved.
//
// All information contained herein is Amlogic confidential.
//
// This software is provided to you pursuant to Software License
// Agreement (SLA) with Amlogic Inc ("Amlogic"). This software may be
// used only in accordance with the terms of this agreement.
//
// Redistribution and use in source and binary forms, with or without
// modification is strictly prohibited without prior written permission
// from Amlogic.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
// "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
// LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
// A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
// OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
// SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
// LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
// DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
// THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
// OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.


#include "vtm.h"

static VT_CONTEXTS_t mVtContexts;

void init_vt_context(void) {
    int i;
    int overscanMode;
    int blackPolicy;

    mVtContexts.mAspectMode = ASPECT_MODE_CUSTOM;
    for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
        mVtContexts.vs[i].path = -1;
        mVtContexts.vs[i].inst_id = -1;
        VT_Reset(&(mVtContexts.vs[i].vtc));
        mVtContexts.vs[i].handle = NULL;
        mVtContexts.vs[i].released = 0;
    }

    #ifdef ENABLE_INTERNAL_OVERSCAN
        overscanMode = OVER_SCAN_AUTO;
    #elif (defined ENABLE_PQ_OVERSCAN)
        overscanMode = OVER_SCAN_FIXED;
    #else
        overscanMode = OVER_SCAN_OFF;
    #endif
    #ifdef ENABLE_RECEIVER_BLACK_OVER_TRANSMITTER
        blackPolicy = 1;
    #else
        blackPolicy = 0;
    #endif
    VT_Set_Global_Overscan(overscanMode);
    VT_SetBlackPolicy(blackPolicy);
}

void* create_vtc(int path) {
    int i;
    VT_NODE_t *vt = find_vtc(path);

    if (vt) {
        if (vt->released) {
            vt->inst_id = 0;
            vt->handle = NULL;
            VT_Reset(&(vt->vtc));
            VT_SetVideoAlignmentPref(&(vt->vtc), mVtContexts.mAspectMode);
            vt->released = 0;
        }
        return vt;
    }

    for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
        if (mVtContexts.vs[i].path == -1 || mVtContexts.vs[i].released == 1) {
            mVtContexts.vs[i].path = path;
            mVtContexts.vs[i].inst_id = 0;
            mVtContexts.vs[i].handle = NULL;
            VT_Reset(&(mVtContexts.vs[i].vtc));
            VT_SetVideoAlignmentPref(&(mVtContexts.vs[i].vtc), mVtContexts.mAspectMode);
            mVtContexts.vs[i].released = 0;
            return &(mVtContexts.vs[i]);
        }
    }
    return NULL;
}

void* find_vtc(int path) {
    int i;
    VT_NODE_t *v = NULL;

    for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
        if (mVtContexts.vs[i].path == path) {
            v = &(mVtContexts.vs[i]);
            return v;
        }
    }
    return NULL;
}

void* find_vtc_inst(int inst_id) {
    int i;
    VT_NODE_t *v = NULL;

    for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
        if (mVtContexts.vs[i].inst_id == inst_id) {
            v = &(mVtContexts.vs[i]);
            return v;
        }
    }
    return NULL;
}

void* find_vtc_inst_by_handle(void * handle) {
    int i;
    VT_NODE_t *v = NULL;

    for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
        if (mVtContexts.vs[i].handle == handle) {
            v = &(mVtContexts.vs[i]);
            return v;
        }
    }
    return NULL;
}

int release_vtc(int path) {
    int i;

    for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
        if (mVtContexts.vs[i].path == path) {
            mVtContexts.vs[i].released = 1;
            return path;
        }
    }
    return -1;
}

void apply_aspect(int mode) {
    int i;

    mVtContexts.mAspectMode = mode;
    for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
        if (mVtContexts.vs[i].path != -1 && !mVtContexts.vs[i].released) {
            VT_SetVideoAlignmentPref(&(mVtContexts.vs[i].vtc), mVtContexts.mAspectMode);
        }
    }
}

void set_over_scan_mode(int mode) {
    int i;

    if (mode >= OVER_SCAN_OFF && mode <= OVER_SCAN_FIXED) {
        VT_Set_Global_Overscan((E_OVER_SCAN_MODE)mode);

        for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
            if (mVtContexts.vs[i].path != -1 && !mVtContexts.vs[i].released) {
                mVtContexts.vs[i].vtc.settings_changed = 1;
            }
        }
    }
}

void set_black_policy(int policy) {
    int i;

    VT_SetBlackPolicy(policy);

    for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
        if (mVtContexts.vs[i].path != -1 && !mVtContexts.vs[i].released) {
            mVtContexts.vs[i].vtc.settings_changed = 1;
        }
    }
}

unsigned int get_vtc_paths(int* array, unsigned int size) {
    int i, path;
    int index = 0;

    if (!array || size == 0)
        return 0;

    for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
        if (index < size) {
            path = mVtContexts.vs[i].path;
            if (path != -1 && !mVtContexts.vs[i].released) {
                array[index] = path;
                index ++;
            }
        }
    }

    return index;
}

void print_afd_value(char *buf, int count, int debug_val) {
    int value, i;
    char tmp_buf[32];

    if (!buf) return;

    for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
        if (mVtContexts.vs[i].path != -1 && !mVtContexts.vs[i].released) {
            value = mVtContexts.vs[i].vtc.afd;
            if (debug_val != 0xff)
                value = debug_val;
            memset(tmp_buf, 0, 32);
            snprintf(tmp_buf, 32, "%d-%d: %d\n", mVtContexts.vs[i].path, mVtContexts.vs[i].inst_id, value);
            strcat(buf, tmp_buf);
        }
    }
}

void print_vt_states(char *buf, int count) {
    int i;
    char *tmp_buf = kzalloc(512, GFP_KERNEL);
    if (!buf || !tmp_buf) {
        if (tmp_buf) kfree(tmp_buf);
        return;
    }

    for (i = 0; i < MAX_PLAYER_INSTANCES; i ++) {
        if (mVtContexts.vs[i].path != -1 && !mVtContexts.vs[i].released) {
            memset(tmp_buf, 0, 512);
            snprintf(tmp_buf, 512, "AFD: path %d, inst_id %d\n", mVtContexts.vs[i].path, mVtContexts.vs[i].inst_id);
            strcat(buf, tmp_buf);
            memset(tmp_buf, 0, 512);
            print_vt_state(&(mVtContexts.vs[i].vtc), tmp_buf, 512);
            strcat(buf, tmp_buf);
        }
    }
    kfree(tmp_buf);
}

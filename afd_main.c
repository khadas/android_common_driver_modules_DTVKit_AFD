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


#include <linux/amlogic/major.h>
#include <linux/cdev.h>
#include <linux/ctype.h>
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <linux/version.h>
#include <linux/vmalloc.h>
#include <linux/slab.h>
#include <linux/compat.h>

#include "AFD/afd_parse.h"
#include "AFD/vtm.h"
#include "afd_internal.h"

#define DRV_NAME "afd_module"
#define DEV_NAME "aml_afd"
#define BUS_NAME "afd_module"
#define CLS_NAME "afd_module"

static struct device *afd_module_dev;
static dev_t aml_afd_devno;
static struct cdev *aml_afd_cdevp;


static char afd_version_str[] = "AFD module: v2026.05.27c";
static unsigned int afd_debug_flag;
static unsigned int afd_debug_value_flag;


static int parse_para(const char *para, int para_num, int *result) {
    char *token = NULL;
    char *params, *params_base;
    int *out = result;
    int len = 0, count = 0;
    int res = 0;
    int ret = 0;

    if (!para) return 0;

    params = kstrdup(para, GFP_KERNEL);
    params_base = params;
    token = params;
    if (token) {
        len = strlen(token);
        do {
            token = strsep(&params, " ");
            if (!token) break;
            while (token && (isspace(*token) || !isgraph(*token)) && len) {
                token++;
                len--;
            }
            if (len == 0) break;
            ret = kstrtoint(token, 0, &res);
            if (ret < 0) break;
            len = strlen(token);
            *out++ = res;
            count++;
        } while ((count < para_num) && (len > 0));
    }

    kfree(params_base);
    return count;
}

static void update_scaling_rect(const char *para) {
    int parsed[8];
    int path;
    S_RECTANGLE rect;
    int scale_type;
    int res_width, res_height;
    VT_NODE_t* vt = NULL;
    S_VT_CONVERSION_STATE* vt_context = NULL;

    if (likely(parse_para(para, 8, parsed) == 8)) {
        if (afd_debug_flag) {
            pr_err("[AFD] receive scaling rect: [%d,%d,[%d,%d,%d,%d],[%d,%d]]",
                   parsed[0], parsed[1], parsed[2], parsed[3],parsed[4],
                   parsed[5], parsed[6], parsed[7]);
        }
        path = parsed[0];
        scale_type = parsed[1];
        rect.left = parsed[2];
        rect.top = parsed[3];
        rect.width = parsed[4];
        rect.height = parsed[5];
        res_width = parsed[6];
        res_height = parsed[7];
        vt = find_vtc(path);
        if (scale_type == 0) {
            if (vt && !vt->released) {
                vt_context = vt ? &(vt->vtc) : NULL;
                if (vt_context) {
                    VT_DisableScalingMode(vt_context);
                }
            }
        } else {
            if (!vt || vt->released) {
                vt = create_vtc(path);
            }
            vt_context = vt ? &(vt->vtc) : NULL;
            if (vt_context) {
                VT_SetAppScaling(vt_context, &rect, res_width, res_height);
            }
        }
    } else if (parse_para(para, 8, parsed) == 2) {
        //if two parameters passed, para[1] must 0
        if (afd_debug_flag) {
            pr_err("[AFD] receive scaling rect: [%d,%d]", parsed[0], parsed[1]);
        }
        path = parsed[0];
        scale_type = parsed[1];
        if (scale_type == 0) {
            vt = find_vtc(path);
            if (vt && !vt->released) {
                vt_context = vt ? &(vt->vtc) : NULL;
                if (vt_context) {
                    VT_DisableScalingMode(vt_context);
                }
            }
        }
    }
}

/*********************************************************
 * vpp afd callback APIs
 *********************************************************/
static void *afd_init_wrap(void) {
    struct afd_handle_s *handle = NULL;

    handle = vmalloc(sizeof(struct afd_handle_s));
    memset(handle, 0, sizeof(struct afd_handle_s));

    return (void *)handle;
}

static int afd_info_get_wrap(void *handle, struct afd_in_param *in,
                             struct afd_out_param *out) {
    int ret = AFD_RESULT_ERROR;
    unsigned char afd;
    int aspect;
    S_FRAME_DIS_INFO frame_info;
    VT_NODE_t* vt = NULL;
    S_VT_CONVERSION_STATE* vt_context = NULL;
    S_RECTANGLE crop, disp;
    afd_extra_info extra;
    int h264_field_changed;
    int source_type;
    int video_numerator;
    int video_denominator;
    int vdin_aspect;

    struct afd_handle_s *afd_h = (struct afd_handle_s *)handle;
    source_type = in->source_type;

    if (!handle || !in || !out) {
        if (afd_debug_flag)
            pr_err("[AFD] no handle, or no in or out info");
        return ret;
    }

    if (source_type == AFD_SOURCE_TYPE_OTHERS && !in->ud_param) {
        if (afd_debug_flag)
            pr_err("[AFD] [Decoder] ud param is null");
        return ret;
    }

    if (source_type == AFD_SOURCE_TYPE_OTHERS) {
        afd = getAfdFromMetaInfo((unsigned char *)in->ud_param, &extra, afd_debug_flag);
        vt = find_vtc_inst(extra.inst_id);
        video_numerator = in->video_ar.numerator;
        video_denominator = in->video_ar.denominator;
    } else {
        //adjust screen for dlg
        if (source_type == AFD_SOURCE_TYPE_HDMI) {
            if (in->screen_w * in->screen_ar.denominator * 10 / (in->screen_h * in->screen_ar.numerator) > 15) {
                if (afd_debug_flag) {
                    pr_err("[AFD] dlg on, skip afd. video(%u,%u), screen(%u,%u,%u:%u)",
                        in->video_w, in->video_h, in->screen_w, in->screen_h,
                        in->screen_ar.numerator, in->screen_ar.denominator);
                }
                return ret;
            }
        }
        vdin_aspect = (source_type != AFD_SOURCE_TYPE_HDMI) ? VDIN_RATIO_4_3 : ((in->afd_info >> 4) & 0x0f);
        afd = (in->afd_info) & 0x0f;
        vt = find_vtc(DEFAULT_VDIN_PATH);
        if (!vt) {
            vt = create_vtc(DEFAULT_VDIN_PATH);
            if (vt) {
                vt->inst_id = DEFAULT_VDIN_PATH;
                VT_Enter(&(vt->vtc));
            }
        }
        extra.inst_id = DEFAULT_VDIN_PATH;
        extra.pts = 0;
        extra.poc = 0;
        extra.video_format = 0;
        extra.frame_type = 0;
        if (afd == 0) {
            //no afd, show full screen
            video_numerator = in->disp_info.x_end - in->disp_info.x_start + 1;
            video_denominator = in->disp_info.y_end - in->disp_info.y_start + 1;
        } else {
            if (vdin_aspect == VDIN_RATIO_4_3) {
                video_numerator = 4;
                video_denominator = 3;
            } else if (vdin_aspect == VDIN_RATIO_16_9) {
                video_numerator = 16;
                video_denominator = 9;
            } else {
                //no video ar, hdmi suggest show full window
                video_numerator = in->disp_info.x_end - in->disp_info.x_start + 1;
                video_denominator = in->disp_info.y_end - in->disp_info.y_start + 1;
            }
        }
    }
    //for old path devices, decoder maybe has no instance info,
    //we will re-try to find path 0 vtc for main path
    if (!vt) {
        vt = find_vtc_inst_by_handle(handle);
        if (!vt) {
            if (afd_debug_flag) pr_err("[AFD] %s: invalid inst id from decoder, try to use path 0.", __func__);
            vt = find_vtc(0);
        } else {
            if (afd_debug_flag) pr_err("[AFD] %s: Found vt from handle.", __func__);
        }
        if (vt) {
            //for some platform not do afd_release, use inst_id to
            //check whether player changed
            if (extra.inst_id != vt->inst_id && vt->handle != NULL) {
                aspect = vt->vtc.alignment;
                VT_Reset(&(vt->vtc));
                VT_SetVideoAlignmentPref(&(vt->vtc), aspect);
                VT_Enter(&(vt->vtc));
            }
            vt->inst_id = extra.inst_id;
        }
    } else {
        if (vt->handle == NULL)
            vt->handle = handle;
    }

    if (afd_debug_flag) {
        pr_err("[AFD] %s: in inst(%u) with afd(%d) and vpts(%u), context: %p,(%d-%d), video ar(%d,%d), display in(%d,%d,%d,%d), screen(%d,%d,%d:%d)",
            __func__, extra.inst_id, (afd & 0x0f), extra.pts, vt, (vt?vt->path:-1), (vt?vt->inst_id:-1),
            video_numerator, video_denominator,
            in->disp_info.x_start, in->disp_info.y_start, in->disp_info.x_end, in->disp_info.y_end,
            in->screen_w, in->screen_h, in->screen_ar.numerator, in->screen_ar.denominator);
    }
    if ((int)(in->disp_info.x_end) == -1 || (int)(in->disp_info.y_end) == -1)
        return ret;//invalid width or height, skip afd process

    vt_context = vt ? &(vt->vtc) : NULL;
    if (!vt_context) return ret;

    if (!vt_context->afd_enabled && !afd_debug_flag) return ret;

    // adjust afd from frame info
    if (afd_debug_flag && afd_debug_value_flag != 0xff)
        afd = afd_debug_value_flag;
    else if (source_type == AFD_SOURCE_TYPE_OTHERS) {
    #if 0
        h264_field_changed = 0;
        if (afd == 0xff || afd == 0) afd = vt_context->afd;
    #else
        //try to fix afd not changed issue
        h264_field_changed = (extra.frame_type != FIELD_TOP || vt_context->frame_type == FIELD_TOP);
        if (afd == 0xff) {
            afd = vt_context->afd;
            vt_context->continuous_count = 0;
        } else if (afd != vt_context->afd) {
            if (afd_debug_flag) {
                pr_err("[AFD] afd changed from (%d) to (%d) times(%d)", vt_context->afd, afd, vt_context->continuous_count);
            }
            if (afd == 0) {
                //valid afd change to non afd, check poc == 0
                //for mpeg12, need I frame
                //for h264, frame or bottom field > top field
                if (extra.poc != 0 && vt_context->continuous_count < 10) {
                    afd = vt_context->afd;
                } else {
                    if (extra.video_format == VFORMAT_MPEG12) {
                        if (extra.frame_type != FRAME_I)
                            afd = vt_context->afd;
                    } else if (extra.video_format == VFORMAT_H264) {
                        if (!h264_field_changed)
                            afd = vt_context->afd;
                    }
                }
            } else if (vt_context->afd != 0) {
                if (extra.video_format == VFORMAT_H264 && !h264_field_changed) {
                    afd = vt_context->afd;
                }
            }
            vt_context->continuous_count = 0;
        } else {
            if (vt_context->continuous_count < 10) {
                vt_context->continuous_count++;
            }
            if (afd_debug_flag) {
                pr_err("[AFD] same afd(%d) for %d times", afd, vt_context->continuous_count);
            }
        }
    #endif
    }
    // call afd handle init
    // call afd handle process to get crop and position information.
    frame_info.source_type = source_type;
    frame_info.video_width = in->video_w;
    frame_info.video_height = in->video_h;
    frame_info.screen_width = in->disp_info.x_end - in->disp_info.x_start;
    frame_info.screen_height = in->disp_info.y_end - in->disp_info.y_start;
    frame_info.crop_type = (int)(in->select_mode);
    frame_info.src_crop.hs = (in->src_crop.left < 0xFF) ? in->src_crop.left : 0;
    frame_info.src_crop.vs = (in->src_crop.top < 0xFF) ? in->src_crop.top : 0;
    frame_info.src_crop.re = (in->src_crop.right < 0xFF) ? in->src_crop.right : 0;
    frame_info.src_crop.be = (in->src_crop.bottom < 0xFF) ? in->src_crop.bottom : 0;
    frame_info.over_scan.hs = (in->user_crop.left < 0xFF) ? in->user_crop.left : 0;
    frame_info.over_scan.vs = (in->user_crop.top < 0xFF) ? in->user_crop.top : 0;
    frame_info.over_scan.re = (in->user_crop.right < 0xFF) ? in->user_crop.right : 0;
    frame_info.over_scan.be = (in->user_crop.bottom < 0xFF) ? in->user_crop.bottom : 0;
    AFDHandle(vt_context, &frame_info, video_numerator, video_denominator, afd, extra.frame_type);
    crop = getInRectangle(vt_context);
    disp = getOutRectangle(vt_context);

    out->afd_enable = checkInScaling(vt_context);
    out->crop_info.top = crop.top;
    out->crop_info.left = crop.left;
    out->crop_info.bottom = in->video_h - crop.height - crop.top;
    out->crop_info.right = in->video_w - crop.width - crop.left;

    out->dst_pos.x_start = in->disp_info.x_start + disp.left;
    out->dst_pos.x_end = in->disp_info.x_start + disp.left + disp.width;
    out->dst_pos.y_start = in->disp_info.y_start + disp.top;
    out->dst_pos.y_end = in->disp_info.y_start + disp.top + disp.height;

#ifdef ADD_CROP_RATIO_TO_OUT
    out->dst_ar.numerator = getOutRatio(vt_context).numerator;
    out->dst_ar.denominator = getOutRatio(vt_context).denominator;
#endif

    ret = AFD_RESULT_OK;
    afd_h->cur_video_ar.denominator = in->video_ar.denominator;
    afd_h->cur_video_ar.numerator = in->video_ar.numerator;
    afd_h->cur_screen_ar.denominator = in->screen_ar.denominator;
    afd_h->cur_screen_ar.numerator = in->screen_ar.numerator;
    afd_h->cur_screen_w = in->screen_w;
    afd_h->cur_screen_h = in->screen_h;
    afd_h->cur_video_w = in->video_w;
    afd_h->cur_video_h = in->video_h;
    afd_h->cur_disp_info.x_start = in->disp_info.x_start;
    afd_h->cur_disp_info.x_end = in->disp_info.x_end;
    afd_h->cur_disp_info.y_start = in->disp_info.y_start;
    afd_h->cur_disp_info.y_end = in->disp_info.y_end;

    if (memcmp(&out->crop_info, &afd_h->cur_crop_info,
               sizeof(struct crop_rect_s))) {
        afd_h->cur_crop_info.top = out->crop_info.top;
        afd_h->cur_crop_info.left = out->crop_info.left;
        afd_h->cur_crop_info.bottom = out->crop_info.bottom;
        afd_h->cur_crop_info.right = out->crop_info.right;
        ret |= AFD_RESULT_CROP_CHANGED;
    }
    if (memcmp(&out->dst_pos, &afd_h->cur_dst_info,
               sizeof(struct pos_rect_s))) {
        afd_h->cur_dst_info.x_start = out->dst_pos.x_start;
        afd_h->cur_dst_info.x_end = out->dst_pos.x_end;
        afd_h->cur_dst_info.y_start = out->dst_pos.y_start;
        afd_h->cur_dst_info.y_end = out->dst_pos.y_end;
        ret |= AFD_RESULT_DISP_CHANGED;
    }

    if (afd_h->afd_enable != out->afd_enable) {
        afd_h->afd_enable = out->afd_enable;
        ret |= AFD_RESULT_ENABLE_CHANGED;
    }
    return ret;
}

static void afd_uninit_wrap(void *handle) {
    vfree(handle);
    return;
}

const struct VPP_AFD_Func_Ptr gAFD_Func = {
    afd_init_wrap,
    afd_info_get_wrap,
    afd_uninit_wrap,
};

/*********************************************************
 * /sys/class/afd_module APIs
 *********************************************************/
#if LINUX_VERSION_CODE <= KERNEL_VERSION(6, 3, 13)
#define P_CLASS_CONST
#else
#define P_CLASS_CONST const
#endif

static ssize_t debug_show(P_CLASS_CONST struct class *class, P_CLASS_CONST struct class_attribute *attr,
                          char *buf) {
    ssize_t size = 0;

    size = sprintf(buf, "%u\n", afd_debug_flag);

    return size;
}

static ssize_t debug_store(P_CLASS_CONST struct class *class, P_CLASS_CONST struct class_attribute *attr,
                           const char *buf, size_t size) {
    unsigned int val;
    ssize_t ret;

    val = 0;
    ret = kstrtoint(buf, 0, &val);
    if (ret != 0) return -EINVAL;

    afd_debug_flag = val;

    return size;
}

static ssize_t value_show(P_CLASS_CONST struct class *class, P_CLASS_CONST struct class_attribute *attr,
                          char *buf) {
    ssize_t size;
    char *tmp_buf = kzalloc(1024, GFP_KERNEL);

    if (!tmp_buf) return 0;

    print_afd_value(tmp_buf, 1024, (afd_debug_flag ? afd_debug_value_flag : 0xff));
    size = sprintf(buf, "%s%s\n", (afd_debug_flag ? "Debug on:\n" : ""), tmp_buf);
    kfree(tmp_buf);

    return size;
}

static ssize_t value_store(P_CLASS_CONST struct class *class, P_CLASS_CONST struct class_attribute *attr,
                           const char *buf, size_t size) {
    unsigned int val;
    ssize_t ret;

    val = 0;
    ret = kstrtoint(buf, 0, &val);
    if (ret != 0) return -EINVAL;

    //only support set in debug mode
    if (afd_debug_flag)
        afd_debug_value_flag = val;

    return size;
}

static ssize_t enable_show(P_CLASS_CONST struct class *class, P_CLASS_CONST struct class_attribute *attr,
                           char *buf) {
    return 0;
}

static ssize_t enable_store(P_CLASS_CONST struct class *class, P_CLASS_CONST struct class_attribute *attr,
                            const char *buf, size_t size) {
    int parsed[3];
    S_VT_CONVERSION_STATE* vt_context;

    if (likely(parse_para(buf, 3, parsed) == 3)) {
        int path = parsed[0];
        int inst_id = parsed[1];
        int enable = parsed[2];
        if (enable) {
            VT_NODE_t *vt = create_vtc(path);
            if (vt && vt->inst_id == -1)
                vt->inst_id = inst_id;
            vt_context = vt ? &(vt->vtc) : NULL;
            if (vt_context) VT_Enter(vt_context);
            if (afd_debug_flag) {
                pr_err("[AFD] enter afd %d-%d", path, inst_id);
            }
        } else {
            VT_NODE_t *vt = find_vtc(path);
            if (vt) {
                //S_VT_CONVERSION_STATE* vt_context = vt ? &(vt->vtc) : NULL;
                //if (vt_context) VT_Leave(vt_context); //Lazy release, remove this
                if (release_vtc(path) != path) {
                    pr_err("[AFD]: %s- no %d exist\n", __func__, path);
                }
                if (afd_debug_flag) {
                    pr_err("[AFD] leave afd %d-%d", path, inst_id);
                }
            }
        }
    }

    return size;
}

static ssize_t scaling_show(P_CLASS_CONST struct class *cla, P_CLASS_CONST struct class_attribute *attr,
                            char *buf) {
    return 0;
}

static ssize_t scaling_store(P_CLASS_CONST struct class *cla, P_CLASS_CONST struct class_attribute *attr,
                             const char *buf, size_t count) {
    update_scaling_rect(buf);
    return strnlen(buf, count);
}

static ssize_t aspect_mode_show(P_CLASS_CONST struct class *cla, P_CLASS_CONST struct class_attribute *attr,
                            char *buf) {
    return 0;
}

static ssize_t aspect_mode_store(P_CLASS_CONST struct class *cla, P_CLASS_CONST struct class_attribute *attr,
                             const char *buf, size_t size) {
    int parsed[2];

    if (likely(parse_para(buf, 2, parsed) == 2)) {
        apply_aspect(parsed[1]);
    }

    return size;
}

static ssize_t overscan_mode_show(P_CLASS_CONST struct class *class, P_CLASS_CONST struct class_attribute *attr,
                          char *buf) {
    return 0;
}

static ssize_t overscan_mode_store(P_CLASS_CONST struct class *class, P_CLASS_CONST struct class_attribute *attr,
                           const char *buf, size_t size) {
    unsigned int val;
    ssize_t ret;

    val = 0;
    ret = kstrtoint(buf, 0, &val);
    if (ret != 0) return -EINVAL;

    set_over_scan_mode(val);

    return size;
}

static ssize_t black_policy_show(P_CLASS_CONST struct class *class, P_CLASS_CONST struct class_attribute *attr,
                          char *buf) {
    return 0;
}

static ssize_t black_policy_store(P_CLASS_CONST struct class *class, P_CLASS_CONST struct class_attribute *attr,
                           const char *buf, size_t size) {
    unsigned int val;
    ssize_t ret;

    val = 0;
    ret = kstrtoint(buf, 0, &val);
    if (ret != 0) return -EINVAL;

    set_black_policy(val);

    return size;
}

static ssize_t state_show(P_CLASS_CONST struct class *cla, P_CLASS_CONST struct class_attribute *attr,
                            char *buf) {
    ssize_t size = 0;
    char* tmp_buf = kzalloc(512*6, GFP_KERNEL);

    if (tmp_buf) {
        print_vt_states(tmp_buf, 512*6);
        //check buff size
        //size = sprintf(buf, "%s\n%s\n%dBytes\n", afd_version_str, tmp_buf, strlen(tmp_buf));
        size = sprintf(buf, "%s\n%s\n", afd_version_str, tmp_buf);
        kfree(tmp_buf);
    }

    return size;
}

static ssize_t state_store(P_CLASS_CONST struct class *cla, P_CLASS_CONST struct class_attribute *attr,
                             const char *buf, size_t size) {
    return size;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 4, 0)
static CLASS_ATTR_RW(debug);
static CLASS_ATTR_RW(value);
static CLASS_ATTR_RW(enable);
static CLASS_ATTR_RW(scaling);
static CLASS_ATTR_RW(aspect_mode);
static CLASS_ATTR_RW(overscan_mode);
static CLASS_ATTR_RW(black_policy);
static CLASS_ATTR_RW(state);

static struct attribute *afd_module_class_attrs[] = {&class_attr_debug.attr,
                                                     &class_attr_value.attr,
                                                     &class_attr_enable.attr,
                                                     &class_attr_scaling.attr,
                                                     &class_attr_aspect_mode.attr,
                                                     &class_attr_overscan_mode.attr,
                                                     &class_attr_black_policy.attr,
                                                     &class_attr_state.attr,
                                                     NULL};

ATTRIBUTE_GROUPS(afd_module_class);

static struct class afd_module_class = {
    .name = CLS_NAME,
    .class_groups = afd_module_class_groups,
};
#else
static struct class_attribute afd_module_class_attrs[] = {
    __ATTR(debug, 0664, debug_show, debug_store),
    __ATTR(value, 0664, value_show, value_store),
    __ATTR(enable, 0664, enable_show, enable_store),
    __ATTR(scaling, 0664, scaling_show, scaling_store),
    __ATTR(aspect_mode, 0664, aspect_mode_show, aspect_mode_store),
    __ATTR(overscan_mode, 0664, overscan_mode_show, overscan_mode_store),
    __ATTR(black_policy, 0664, black_policy_show, black_policy_store),
    __ATTR(state, 0664, state_show, state_store),
    __ATTR_NULL
};

static struct class afd_module_class = {
    .name = CLS_NAME,
    .class_attrs = afd_module_class_attrs,
};
#endif

/*********************************************************
 * /dev/afd_module APIs
 *********************************************************/
static int afd_module_open(struct inode *inode, struct file *file) { return 0; }

static int afd_module_release(struct inode *inode, struct file *file) {
    return 0;
}

static void try_create_vtc(int path, int inst_id) {
    S_VT_CONVERSION_STATE* vt_context = NULL;
    VT_NODE_t *vt = create_vtc(path);

    if (vt)
        vt->inst_id = inst_id;
    vt_context = vt ? &(vt->vtc) : NULL;
    if (vt_context) VT_Enter(vt_context);
    if (afd_debug_flag) {
        pr_err("[AFD] enter afd %d-%d", path, vt->inst_id);
    }
}

static void try_release_vtc(int path) {
    //S_VT_CONVERSION_STATE* vt_context = NULL;
    VT_NODE_t *vt = find_vtc(path);

    //vt_context = vt ? &(vt->vtc) : NULL;
    //if (vt_context) VT_Leave(vt_context); //Lazy release, remove this
    if (release_vtc(path) != path) {
        pr_err("[AFD]: %s- failed to release %d\n", __func__, path);
    } else if (afd_debug_flag) {
        pr_err("[AFD] leave afd %d-%d", path, vt->inst_id);
    }
}

static void try_apply_scaling(struct afd_ctl_scaling_t *s) {
    VT_NODE_t *vt;
    S_RECTANGLE rect;
    S_VT_CONVERSION_STATE* vt_context = NULL;

    if (s) {
        rect.left = s->scaling.scaling_rect.a;
        rect.top = s->scaling.scaling_rect.b;
        rect.width = s->scaling.scaling_rect.c;
        rect.height = s->scaling.scaling_rect.d;

        vt = find_vtc(s->path);
        if (s->scaling.type == 0) {
            if (vt && !vt->released) {
                vt_context = vt ? &(vt->vtc) : NULL;
                if (vt_context) {
                    VT_DisableScalingMode(vt_context);
                }
            }
        } else {
            if (!vt || vt->released) {
                vt = create_vtc(s->path);
            }
            vt_context = vt ? &(vt->vtc) : NULL;
            if (vt_context) {
                VT_SetAppScaling(vt_context, &rect, s->scaling.resolution_width, s->scaling.resolution_height);
            }
        }
    }
}

static void try_apply_overscan(struct afd_ctl_overscan_t * ops) {
    //deprecated
}

static void get_vtc_state(int path, struct afd_recv_state_t *state_arg) {
    S_VT_CONVERSION_STATE* vt_context = NULL;
    VT_NODE_t *vt = find_vtc(path);
    S_RECTANGLE tmp_rect;

    vt_context = vt ? &(vt->vtc) : NULL;
    if (vt_context) {
        state_arg->valid = 1;
        state_arg->path = path;
        state_arg->instance_id = vt->inst_id;
        state_arg->enable = vt_context->afd_enabled;
        state_arg->aspect = vt_context->alignment;
        state_arg->video_aspect = vt_context->video_aspect_ratio;
        state_arg->afd_value = vt_context->afd;
        state_arg->scaling.type = vt_context->scaling_mode;
        state_arg->scaling.scaling_rect.a = getScalingRect(vt_context).left;
        state_arg->scaling.scaling_rect.b = getScalingRect(vt_context).top;
        state_arg->scaling.scaling_rect.c = getScalingRect(vt_context).width;
        state_arg->scaling.scaling_rect.d = getScalingRect(vt_context).height;
        state_arg->scaling.resolution_width = vt_context->resolution_width;
        state_arg->scaling.resolution_height = vt_context->resolution_height;
        state_arg->screen_width = vt_context->screen_width;
        state_arg->screen_height = vt_context->screen_height;
        state_arg->video_width = vt_context->video_width;
        state_arg->video_height = vt_context->video_height;
        tmp_rect = getInRectangle(vt_context);
        state_arg->video_out.a = tmp_rect.left;
        state_arg->video_out.b = tmp_rect.top;
        state_arg->video_out.c = tmp_rect.width;
        state_arg->video_out.d = tmp_rect.height;
        tmp_rect = getOutRectangle(vt_context);
        state_arg->display_out.a = tmp_rect.left;
        state_arg->display_out.b = tmp_rect.top;
        state_arg->display_out.c = tmp_rect.width;
        state_arg->display_out.d = tmp_rect.height;
    } else
        state_arg->valid = 0;
}

static long afd_module_ioctl(struct file *file, unsigned int cmd, ulong arg) {
    long ret = 0;
    int path, tmp, i;
    void* user_argp = (void __user *)arg;
    int path_list[MAX_PLAYER_INSTANCES];
    struct afd_ctl_create_t create_arg;
    struct afd_ctl_scaling_t scaling_arg;
    struct afd_recv_list_t list_arg;
    struct afd_ctl_overscan_t overscan_arg;
    struct afd_recv_state_t state_arg;

    switch (cmd) {
        case AFD_IOCTl_CREATE_CONTEXT: {
            if (copy_from_user(&create_arg, (struct afd_ctl_create_t *)user_argp,
                sizeof(struct afd_ctl_create_t)))
                return -EINVAL;
            try_create_vtc(create_arg.path, create_arg.instance_id);
        } break;
        case AFD_IOCTL_RELEASE_CONTEXT: {
            if (copy_from_user(&path, (int *)user_argp, sizeof(int)))
                return -EINVAL;
            try_release_vtc(path);
        } break;
        case AFD_IOCTL_SET_ASPECT: {
            if (copy_from_user(&tmp, (int *)user_argp, sizeof(int)))
                return -EINVAL;
            apply_aspect(tmp);
        } break;
        case AFD_IOCTL_SET_SCALE_TYPE: {
            if (copy_from_user(&scaling_arg, (struct afd_ctl_scaling_t *)user_argp,
                sizeof(struct afd_ctl_scaling_t)))
                return -EINVAL;
            try_apply_scaling(&scaling_arg);
        } break;
        case AFD_IOCTL_GET_PATHS: {
            if (copy_from_user(&list_arg, (struct afd_recv_list_t *)user_argp,
                sizeof(struct afd_recv_list_t)))
                return -EINVAL;
            memset(path_list, -1, sizeof(path_list));
            tmp = (int)get_vtc_paths(path_list, MAX_PLAYER_INSTANCES);
            list_arg.size = tmp;
            if (tmp) {
                for (i =0;i < tmp; i++) {
                    if (i < sizeof(list_arg.list))
                        list_arg.list[i] = path_list[i];
                }
            }
            if (copy_to_user(user_argp, &list_arg, sizeof(struct afd_recv_list_t)))
                return -EFAULT;
        } break;
        case AFD_IOCTL_SET_OVERSCAN: {
            if (copy_from_user(&overscan_arg, (struct afd_ctl_overscan_t *)user_argp,
                sizeof(struct afd_ctl_overscan_t)))
                return -EINVAL;
            try_apply_overscan(&overscan_arg);
        } break;
        case AFD_IOCTL_GET_STATE: {
            if (copy_from_user(&state_arg, (struct afd_recv_state_t *)user_argp,
                sizeof(struct afd_recv_state_t)))
                return -EINVAL;
            get_vtc_state(state_arg.path, &state_arg);
            if (copy_to_user(user_argp, &state_arg, sizeof(struct afd_recv_state_t)))
                return -EFAULT;
        } break;
        default:
            return -EINVAL;
    }
    return ret;
}

#ifdef CONFIG_COMPAT
static long afd_module_compat_ioctl(struct file *file, unsigned int cmd,
                                    ulong arg) {
    long ret = 0;

    ret = afd_module_ioctl(file, cmd, (ulong)compat_ptr(arg));
    return ret;
}
#endif
static const struct file_operations afd_module_fops = {
    .owner = THIS_MODULE,
    .open = afd_module_open,
    .release = afd_module_release,
    .unlocked_ioctl = afd_module_ioctl,
#ifdef CONFIG_COMPAT
    .compat_ioctl = afd_module_compat_ioctl,
#endif
    .poll = NULL,
};

static int afd_drv_init(void) {
    int error;

    error = class_register(&afd_module_class);
    if (error) {
        pr_err("%s: class_register failed\n", __func__);
        return error;
    }

    /* create afd device */
    error = alloc_chrdev_region(&aml_afd_devno, 0, 1, DEV_NAME);
    if (error < 0) {
        pr_err("Can't alloc chrdev afd device\n");
        unregister_chrdev_region(aml_afd_devno, 1);
        class_unregister(&afd_module_class);
        return error;
    }

    aml_afd_cdevp = kmalloc(sizeof(struct cdev), GFP_KERNEL);
    if (!aml_afd_cdevp) {
        pr_err("aml_afd_cdev: failed to allocate memory\n");
        unregister_chrdev_region(aml_afd_devno, 1);
        class_unregister(&afd_module_class);
        return -ENOMEM;
    }

    cdev_init(aml_afd_cdevp, &afd_module_fops);
    aml_afd_cdevp->owner = THIS_MODULE;
    error = cdev_add(aml_afd_cdevp, aml_afd_devno, 1);
    if (error) {
        pr_err("aml_afd_cdev: failed to add cdev\n");
        unregister_chrdev_region(aml_afd_devno, 1);
        cdev_del(aml_afd_cdevp);
        kfree(aml_afd_cdevp);
        class_unregister(&afd_module_class);
        return error;
    }

    afd_module_dev = device_create(&afd_module_class, NULL, MKDEV(MAJOR(aml_afd_devno), 0),
                                  NULL, DEV_NAME);

    if (IS_ERR(afd_module_dev)) {
        pr_err("Can't create aml afd module device\n");
        unregister_chrdev_region(aml_afd_devno, 1);
        class_unregister(&afd_module_class);
        return -ENODEV;
    }
    init_vt_context();
    afd_debug_value_flag = 0xff;
    return error;
}

static void afd_drv_exit(void) {
    unregister_chrdev_region(aml_afd_devno, 1);
    cdev_del(aml_afd_cdevp);
    kfree(aml_afd_cdevp);
    class_unregister(&afd_module_class);
}

static int __init amlogic_afd_module_init(void) {
    afd_drv_init();
    return register_afd_function((struct VPP_AFD_Func_Ptr *)&gAFD_Func,
                                 afd_version_str);
}

static void __exit amlogic_afd_module_exit(void) {
    unregister_afd_function((struct VPP_AFD_Func_Ptr *)&gAFD_Func);
    afd_drv_exit();
}
module_init(amlogic_afd_module_init);
module_exit(amlogic_afd_module_exit);

MODULE_DESCRIPTION("Amlogic AFD module Driver");
MODULE_AUTHOR("Amlogic SH Display team");
MODULE_LICENSE("GPL");

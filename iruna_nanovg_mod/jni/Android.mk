LOCAL_PATH := $(call my-dir)
NVG_PATH := $(LOCAL_PATH)/../../external/nanovg/src

include $(CLEAR_VARS)
LOCAL_MODULE := iruna_nanovg
LOCAL_SRC_FILES := \
    ../../external/nanovg/src/nanovg.c \
    menu.cpp \
    render_hook.cpp

LOCAL_C_INCLUDES := \
    $(NVG_PATH) \
    $(LOCAL_PATH)

LOCAL_LDLIBS := -lEGL -lGLESv3 -landroid -llog
include $(BUILD_SHARED_LIBRARY)

LOCAL_PATH := $(call my-dir)
NVG_PATH := $(LOCAL_PATH)/../../external/nanovg/src
DOBBY_PATH := $(LOCAL_PATH)/../../external/dobby

include $(CLEAR_VARS)
LOCAL_MODULE := dobby_prebuilt
LOCAL_SRC_FILES := $(DOBBY_PATH)/libraries/arm64-v8a/libdobby.a
include $(PREBUILT_STATIC_LIBRARY)

include $(CLEAR_VARS)
LOCAL_MODULE := iruna_nanovg
LOCAL_SRC_FILES := \
    ../../external/nanovg/src/nanovg.c \
    menu.cpp \
    render_hook.cpp

LOCAL_C_INCLUDES := \
    $(NVG_PATH) \
    $(DOBBY_PATH)/include \
    $(LOCAL_PATH)

LOCAL_STATIC_LIBRARIES := dobby_prebuilt
LOCAL_LDLIBS := -lEGL -lGLESv3 -landroid -llog
include $(BUILD_SHARED_LIBRARY)

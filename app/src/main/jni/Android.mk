LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := Imgui
LOCAL_SRC_FILES := \
    src1/Main.cpp \
    nanovg/nanovg.c \
    And64InlineHook/And64InlineHook.cpp

LOCAL_C_INCLUDES := \
    $(LOCAL_PATH) \
    $(LOCAL_PATH)/nanovg \
    $(LOCAL_PATH)/Includes \
    $(LOCAL_PATH)/And64InlineHook

LOCAL_CFLAGS += -DNANOVG_GLES2_IMPLEMENTATION -O2
LOCAL_LDLIBS := -llog -landroid -lEGL -lGLESv2
include $(BUILD_SHARED_LIBRARY)

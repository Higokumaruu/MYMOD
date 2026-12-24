LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE := PluginPertama
LOCAL_SRC_FILES := main.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH) $(LOCAL_PATH)/mod
LOCAL_LDLIBS := -llog
LOCAL_CPPFLAGS := -std=c++17 -O2

include $(BUILD_SHARED_LIBRARY)

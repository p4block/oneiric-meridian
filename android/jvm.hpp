#pragma once

#include <jni.h>
#include <stdexcept>

namespace worlds::android {
// The native app glue thread and the XR worker do not inherit the UI
// thread's JNIEnv. Only the worker accesses Android framework objects.
inline thread_local JNIEnv* env{};

class Attachment {
    JavaVM* vm;
public:
    explicit Attachment(JavaVM* vm):vm(vm) {
        if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK)
            throw std::runtime_error("Unable to attach the OpenXR thread to Android");
    }
    ~Attachment() {
        env=nullptr;
        vm->DetachCurrentThread();
    }
};

inline void checkJava() {
    if(env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
        throw std::runtime_error("Android framework call failed");
    }
}

// Long-running native threads must explicitly release local JNI references.
struct LocalFrame {
    LocalFrame() {
        if(env->PushLocalFrame(64)<0) throw std::runtime_error("JNI local frame allocation failed");
    }
    ~LocalFrame() { env->PopLocalFrame(nullptr); }
};
} // namespace worlds::android

#include <jni.h>

#include "command_policy.h"

JNIEXPORT jboolean JNICALL
Java_com_example_shellassistant_NativeCommandPolicy_nativeIsAllowed(
        JNIEnv *env, jobject instance, jstring command) {
    (void) instance;
    if (command == NULL) {
        return JNI_FALSE;
    }

    const char *value = (*env)->GetStringUTFChars(env, command, NULL);
    if (value == NULL) {
        return JNI_FALSE;
    }

    const int allowed = assistant_command_allowed(value);
    (*env)->ReleaseStringUTFChars(env, command, value);
    return allowed ? JNI_TRUE : JNI_FALSE;
}

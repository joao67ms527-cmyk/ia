package com.example.shellassistant

internal object NativeCommandPolicy {
    init {
        System.loadLibrary("shell_policy")
    }

    external fun nativeIsAllowed(command: String): Boolean

    fun isAllowed(command: String): Boolean = nativeIsAllowed(command)
}

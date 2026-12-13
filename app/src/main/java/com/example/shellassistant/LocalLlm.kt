package com.example.shellassistant

internal object LocalLlm {
    init {
        System.loadLibrary("local_llm")
    }

    external fun nativeLoadModel(path: String)
    external fun nativeGenerate(systemPrompt: String, userPrompt: String): String
    external fun nativeUnloadModel()
}

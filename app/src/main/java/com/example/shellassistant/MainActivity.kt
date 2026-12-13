package com.example.shellassistant

import android.app.Activity
import android.content.Intent
import android.net.Uri
import android.os.Bundle
import android.provider.Settings
import android.view.Gravity
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.TextView
import java.io.BufferedInputStream
import java.io.File
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import java.security.NoSuchAlgorithmException
import java.util.concurrent.Executors

class MainActivity : Activity() {
    private lateinit var searchKeyInput: EditText
    private lateinit var modelStatus: TextView
    private lateinit var downloadButton: Button
    private val ioExecutor = Executors.newSingleThreadExecutor()
    private var launchWhenPermissionGranted = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val preferences = getSharedPreferences(PREFERENCES, MODE_PRIVATE)
        val layout = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(32, 32, 32, 32)
        }

        layout.addView(TextView(this).apply {
            text = "Assistente local"
            textSize = 24f
        })
        layout.addView(TextView(this).apply {
            text = "A IA roda no aparelho. O modelo compacto Qwen3 0,6B Q2_K ocupa cerca de 296 MB."
            textSize = 14f
        })
        searchKeyInput = EditText(this).apply {
            hint = "Chave da API de busca Tavily"
            inputType = android.text.InputType.TYPE_CLASS_TEXT or
                android.text.InputType.TYPE_TEXT_VARIATION_PASSWORD
            setText(preferences.getString(SEARCH_API_KEY, ""))
        }
        layout.addView(searchKeyInput, matchWidth())

        downloadButton = Button(this).apply {
            text = if (modelFile().isFile) "Baixar novamente o modelo compacto" else "Baixar modelo compacto (296 MB)"
            setOnClickListener { downloadModel() }
        }
        layout.addView(downloadButton, matchWidth())
        modelStatus = TextView(this).apply {
            text = modelStatusText()
            textSize = 14f
            setPadding(0, 8, 0, 8)
        }
        layout.addView(modelStatus, matchWidth())

        layout.addView(TextView(this).apply {
            text = "A busca web é opcional e exige uma chave Tavily. Sem chave, você ainda pode usar o modelo local."
            textSize = 14f
            setPadding(0, 8, 0, 16)
        })
        layout.addView(Button(this).apply {
            text = "Salvar e abrir janela flutuante"
            setOnClickListener { requestOverlayAndStart() }
        }, matchWidth())

        setContentView(layout)
    }

    override fun onResume() {
        super.onResume()
        if (launchWhenPermissionGranted && Settings.canDrawOverlays(this)) {
            launchWhenPermissionGranted = false
            startAssistant()
        }
    }

    override fun onDestroy() {
        ioExecutor.shutdownNow()
        super.onDestroy()
    }

    private fun downloadModel() {
        downloadButton.isEnabled = false
        modelStatus.text = "Baixando o modelo compacto..."
        ioExecutor.execute {
            val temporary = File(filesDir, "$MODEL_FILE.part")
            var connection: HttpURLConnection? = null
            try {
                val activeConnection = URL(MODEL_DOWNLOAD_URL)
                    .openConnection() as HttpURLConnection
                connection = activeConnection
                activeConnection.connectTimeout = 15_000
                activeConnection.readTimeout = 60_000
                activeConnection.instanceFollowRedirects = true

                val status = activeConnection.responseCode
                if (status !in 200..299) {
                    throw IOException("O servidor do modelo respondeu HTTP $status.")
                }

                val digest = MessageDigest.getInstance("SHA-256")
                var downloaded = 0L
                var lastReportedPercent = 0
                BufferedInputStream(activeConnection.inputStream).use { input ->
                    temporary.outputStream().buffered().use { output ->
                        val buffer = ByteArray(DOWNLOAD_BUFFER_SIZE)
                        while (true) {
                            val count = input.read(buffer)
                            if (count < 0) break
                            downloaded += count
                            if (downloaded > MODEL_SIZE_BYTES) {
                                throw IOException("O arquivo baixado excede o tamanho esperado.")
                            }
                            digest.update(buffer, 0, count)
                            output.write(buffer, 0, count)
                            val percent = (downloaded * 100 / MODEL_SIZE_BYTES).toInt()
                            if (percent >= lastReportedPercent + 10) {
                                lastReportedPercent = percent
                                runOnUiThread {
                                    modelStatus.text = "Baixando o modelo compacto... $percent%"
                                }
                            }
                        }
                    }
                }

                val actualHash = digest.digest().joinToString("") {
                    "%02x".format(it.toInt() and 0xff)
                }
                if (downloaded != MODEL_SIZE_BYTES || actualHash != MODEL_SHA256) {
                    throw IOException("A verificação do modelo falhou; o arquivo foi descartado.")
                }

                val model = modelFile()
                if (model.exists() && !model.delete()) {
                    throw IOException("Não foi possível substituir o modelo anterior.")
                }
                if (!temporary.renameTo(model)) {
                    throw IOException("Não foi possível salvar o modelo no armazenamento do app.")
                }
                runOnUiThread {
                    downloadButton.isEnabled = true
                    modelStatus.text = modelStatusText()
                }
            } catch (error: IOException) {
                temporary.delete()
                runOnUiThread {
                    downloadButton.isEnabled = true
                    modelStatus.text = "Falha ao baixar o modelo: ${error.message ?: "erro de rede"}"
                }
            } catch (error: NoSuchAlgorithmException) {
                temporary.delete()
                runOnUiThread {
                    downloadButton.isEnabled = true
                    modelStatus.text = "Este aparelho não disponibiliza SHA-256."
                }
            } finally {
                connection?.disconnect()
            }
        }
    }

    private fun requestOverlayAndStart() {
        if (!Settings.canDrawOverlays(this)) {
            launchWhenPermissionGranted = true
            startActivity(
                Intent(
                    Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                    Uri.parse("package:$packageName")
                )
            )
            return
        }
        startAssistant()
    }

    private fun startAssistant() {
        val key = searchKeyInput.text.toString().trim()
        if (!modelFile().isFile) {
            modelStatus.text = "Baixe o modelo compacto antes de iniciar."
            return
        }

        val preferences = getSharedPreferences(PREFERENCES, MODE_PRIVATE).edit()
        if (key.isEmpty()) {
            preferences.remove(SEARCH_API_KEY)
        } else {
            preferences.putString(SEARCH_API_KEY, key)
        }
        preferences.apply()
        startForegroundService(Intent(this, FloatingAssistantService::class.java))
    }

    private fun modelFile() = File(filesDir, MODEL_FILE)

    private fun modelStatusText(): String =
        if (modelFile().isFile) {
            "Modelo compacto pronto."
        } else {
            "Modelo ainda não baixado; será salvo no armazenamento privado do app."
        }

    private fun matchWidth() = LinearLayout.LayoutParams(
        ViewGroup.LayoutParams.MATCH_PARENT,
        ViewGroup.LayoutParams.WRAP_CONTENT
    ).apply {
        gravity = Gravity.CENTER_HORIZONTAL
    }

    companion object {
        const val PREFERENCES = "assistant_preferences"
        const val SEARCH_API_KEY = "tavily_api_key"
        const val MODEL_FILE = "assistant-model.gguf"
        private const val MODEL_DOWNLOAD_URL =
            "https://huggingface.co/unsloth/Qwen3-0.6B-GGUF/resolve/main/Qwen3-0.6B-Q2_K.gguf"
        private const val MODEL_SHA256 =
            "26d035ea15c4a2853e8d20ffc56a76f6164e17dbb6c9e532c5766700c404519d"
        private const val MODEL_SIZE_BYTES = 296_238_784L
        private const val DOWNLOAD_BUFFER_SIZE = 64 * 1024
    }
}

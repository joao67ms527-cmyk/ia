package com.example.shellassistant

import org.json.JSONObject
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URI
import java.net.URISyntaxException
import java.net.URL

internal data class ResearchSource(
    val id: Int,
    val title: String,
    val url: String,
    val excerpt: String
)

internal object WebSearchClient {
    fun search(apiKey: String, query: String): List<ResearchSource> {
        val connection = URL("https://api.tavily.com/search")
            .openConnection() as HttpURLConnection
        connection.requestMethod = "POST"
        connection.connectTimeout = 8_000
        connection.readTimeout = 12_000
        connection.doOutput = true
        connection.setRequestProperty("Content-Type", "application/json")

        val request = JSONObject()
            .put("api_key", apiKey)
            .put("query", query)
            .put("search_depth", "fast")
            .put("max_results", MAX_RESULTS)
            .put("include_answer", false)
            .put("include_raw_content", false)

        try {
            connection.outputStream.use {
                it.write(request.toString().toByteArray(Charsets.UTF_8))
            }
            val status = connection.responseCode
            val responseStream = if (status in 200..299) {
                connection.inputStream
            } else {
                connection.errorStream
            }
            val responseText = responseStream?.bufferedReader()?.use { it.readText() }.orEmpty()
            if (status !in 200..299) {
                throw IOException("O serviço de busca respondeu HTTP $status.")
            }

            val results = JSONObject(responseText).optJSONArray("results")
                ?: throw IOException("A resposta do serviço de busca não contém resultados.")
            val sources = mutableListOf<ResearchSource>()
            for (index in 0 until results.length()) {
                val result = results.optJSONObject(index) ?: continue
                val title = result.optString("title").trim()
                val url = result.optString("url").trim()
                val excerpt = result.optString("content").trim()
                if (title.isBlank() || excerpt.isBlank() || !isUsableHttpsUrl(url)) {
                    continue
                }
                sources += ResearchSource(
                    id = sources.size + 1,
                    title = title.take(MAX_TITLE_CHARS),
                    url = url,
                    excerpt = excerpt.take(MAX_EXCERPT_CHARS)
                )
                if (sources.size == MAX_RESULTS) {
                    break
                }
            }
            return sources
        } finally {
            connection.disconnect()
        }
    }

    private fun isUsableHttpsUrl(value: String): Boolean {
        val uri = try {
            URI(value)
        } catch (_: URISyntaxException) {
            return false
        }
        return uri.scheme.equals("https", ignoreCase = true) &&
            !uri.host.isNullOrBlank() &&
            uri.userInfo == null
    }

    private const val MAX_RESULTS = 3
    private const val MAX_TITLE_CHARS = 180
    private const val MAX_EXCERPT_CHARS = 800
}

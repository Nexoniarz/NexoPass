package com.nexoniarz.nexopass.core

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.contentOrNull
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URI
import java.security.MessageDigest
import java.time.LocalDate

/**
 * Have I Been Pwned, asked in a way that tells it nothing about the vault:
 * the whole public catalogue is downloaded and matched here, and a password is
 * looked up by the first 5 characters of its SHA-1, which fit about 2000 others.
 */
object BreachFeed {
    private const val CATALOGUE = "https://haveibeenpwned.com/api/v3/breaches"
    private const val RANGE = "https://api.pwnedpasswords.com/range/"
    private const val TIMEOUT_MS = 15_000
    /** The catalogue is about 1.2 MB in 2026; anything far bigger is not the catalogue. */
    private const val MAX_BYTES = 16 * 1024 * 1024
    /** A shorter list would silently hide alerts, so it is refused. The bundled one has over 600 domains. */
    private const val MIN_DOMAINS = 300
    private const val PREFIX_LENGTH = 5
    private val DOMAIN = Regex("[a-z0-9-]+(?:\\.[a-z0-9-]+)+")
    private val SKIPPED = listOf("IsSpamList", "IsFabricated", "IsRetired", "IsMalware", "IsStealerLog")

    /** Downloads the current catalogue in the form of breaches.tsv. */
    fun download(today: LocalDate = LocalDate.now()) = index(get(CATALOGUE).decodeToString(), today)

    /** Same filter as tools/update-breaches.py: verified reports with passwords, the latest one per domain. */
    fun index(json: String, today: LocalDate, minDomains: Int = MIN_DOMAINS): String {
        val latest = sortedMapOf<String, LocalDate>()
        try {
            for (item in Json.parseToJsonElement(json) as JsonArray) {
                val report = item as JsonObject
                val domain = report.text("Domain").trim().lowercase()
                val leaked = (report["DataClasses"] as? JsonArray).orEmpty().map { (it as JsonPrimitive).content }
                if (!report.flag("IsVerified") || "Passwords" !in leaked) continue
                if (SKIPPED.any { report.flag(it) } || !DOMAIN.matches(domain)) continue
                val date = LocalDate.parse(report.text("BreachDate"))
                latest.merge(domain, date) { a, b -> maxOf(a, b) }
            }
        } catch (e: RuntimeException) {
            // Bad JSON, unexpected types and bad dates all mean the same here.
            throw IOException("Unexpected answer from Have I Been Pwned", e)
        }
        if (latest.size < minDomains) throw IOException("The breach list is too short: ${latest.size}")
        return "$today\n" + latest.entries.joinToString("") { "${it.key}\t${it.value}\n" }
    }

    private fun JsonObject.text(key: String) = (get(key) as? JsonPrimitive)?.contentOrNull.orEmpty()
    private fun JsonObject.flag(key: String) = text(key) == "true"

    /** How many times this exact password was seen in breaches. */
    fun timesLeaked(password: String): Int {
        val sha1 = MessageDigest.getInstance("SHA-1").digest(password.toByteArray())
            .joinToString("") { "%02X".format(it) }
        return count(get(RANGE + sha1.take(PREFIX_LENGTH)).decodeToString(), sha1.drop(PREFIX_LENGTH))
    }

    /** Lines are "REST_OF_SHA1:COUNT"; padding lines have the count 0. */
    fun count(answer: String, suffix: String): Int {
        val lines = answer.lines().filter { it.isNotBlank() }
        if (lines.isEmpty() || lines.any { ':' !in it }) throw IOException("Unexpected answer from Pwned Passwords")
        val line = lines.firstOrNull { it.substringBefore(':').equals(suffix, ignoreCase = true) } ?: return 0
        return line.substringAfter(':').trim().toIntOrNull() ?: throw IOException("Unexpected answer from Pwned Passwords")
    }

    private fun get(url: String): ByteArray {
        val connection = URI(url).toURL().openConnection() as HttpURLConnection
        try {
            connection.connectTimeout = TIMEOUT_MS
            connection.readTimeout = TIMEOUT_MS
            connection.instanceFollowRedirects = false
            connection.setRequestProperty("User-Agent", "NexoPass") // required by the service
            connection.setRequestProperty("Add-Padding", "true") // hides the size of the answer
            if (connection.responseCode != HttpURLConnection.HTTP_OK) throw IOException("HTTP ${connection.responseCode}")
            val out = ByteArrayOutputStream()
            connection.inputStream.use { input ->
                val buffer = ByteArray(1 shl 16)
                while (true) {
                    val n = input.read(buffer)
                    if (n < 0) break
                    out.write(buffer, 0, n)
                    if (out.size() > MAX_BYTES) throw IOException("The answer is too big")
                }
            }
            return out.toByteArray()
        } finally {
            connection.disconnect()
        }
    }
}

package com.nexoniarz.nexopass.core

import java.io.File
import java.io.IOException
import java.util.Base64
import javax.crypto.Mac
import javax.crypto.spec.SecretKeySpec

/** Device-local choices, kept separate from the script-compatible vault and exports. */
class SiteOptions(private val file: File, private val vaultKey: ByteArray) {
    private fun key() = Mac.getInstance("HmacSHA256").run {
        init(SecretKeySpec(vaultKey, "HmacSHA256"))
        doFinal("nexopass:site-options:v1".toByteArray())
    }

    /** True when the file is there and this key opens it. */
    fun opens() = file.isFile && AesVaultCodec.decode(key(), file.readBytes()) != null

    fun read(): Set<String> {
        if (!file.exists()) return emptySet()
        val text = AesVaultCodec.decode(key(), file.readBytes()) ?: throw IOException("Unreadable site options")
        return text.lineSequence().filter { it.isNotEmpty() }.toSet()
    }

    fun write(values: Set<String>) {
        VaultFiles.write(file, AesVaultCodec.encode(key(), values.joinToString("\n")), false)
    }

    companion object {
        private fun id(r: Rec) = Base64.getEncoder().encodeToString("${r.site}:${r.user}".toByteArray())
        fun favorite(r: Rec) = "star:${id(r)}"
        fun dismissal(r: Rec, report: BreachReport) =
            "dismiss:${id(r)}:${r.version}:${r.mode}:${report.domain}:${report.date}"
    }
}

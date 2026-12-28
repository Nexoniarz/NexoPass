package com.nexoniarz.nexopass

import com.nexoniarz.nexopass.app.KeyValue
import com.nexoniarz.nexopass.app.Prefs
import com.nexoniarz.nexopass.app.Session
import com.nexoniarz.nexopass.core.*
import java.io.File
import java.io.IOException
import kotlin.test.*

/** Site lists must survive a second window, a damaged file and a lock at a bad moment. */
class VaultSafetyTest {
    private val key = ByteArray(32) { it.toByte() }
    private val dir: File = kotlin.io.path.createTempDirectory("vault-safety").toFile()
    private val file = dir.resolve("vault.gpg")

    @AfterTest fun cleanUp() { dir.deleteRecursively() }

    private fun vault(k: ByteArray = key) = Vault(file, k, PgpVaultCodec)
    private fun sites() = vault().also { it.load() }.records.map { it.site }

    @Test fun twoWindowsKeepEachOthersChanges() {
        vault().create()
        val first = vault().also { it.load() }
        val second = vault().also { it.load() }
        second.add("second", "", 1, "words")
        val r = first.add("first", "", 1, "words")
        assertEquals(listOf("second", "first"), sites())
        second.remove(r)
        assertEquals(listOf("second"), sites())
        assertFailsWith<IOException>("rotated an entry that is gone") { first.rotate(r) }
        assertEquals(listOf("second"), sites())
    }

    @Test fun damagedFileComesBackFromTheBackup() {
        vault().create()
        vault().also { it.load() }.add("one", "", 1, "words")
        vault().also { it.load() }.add("two", "", 1, "words")
        file.writeBytes(ByteArray(0))
        assertEquals(Vault.Opened.WRONG_KEY, vault(ByteArray(32)).open())
        assertEquals(0L, file.length(), "a wrong key must not touch the files")
        assertEquals(Vault.Opened.RESTORED, vault().open())
        assertEquals(Vault.Opened.OK, vault().open())
        assertEquals(listOf("one"), sites())
        assertTrue(dir.resolve("vault.gpg.damaged").isFile)
    }

    @Test fun damageIsNotReportedAsAWrongMaster() {
        vault().create()
        vault().options.write(setOf("star:x"))
        file.writeText("garbage")
        assertEquals(Vault.Opened.DAMAGED, vault().open(), "site options prove the key")
        assertEquals(Vault.Opened.WRONG_KEY, vault(ByteArray(32)).open())
        assertEquals(Vault.Opened.DAMAGED, vault(ByteArray(32)).open(keyIsRight = true))
        assertFailsWith<IOException>("overwrote a damaged list") { vault().add("x", "", 1, "words") }
        assertEquals("garbage", file.readText())
    }

    private object NoPrefs : KeyValue {
        override fun getInt(key: String, def: Int) = def
        override fun putInt(key: String, value: Int) = Unit
        override fun getString(key: String, def: String) = def
        override fun putString(key: String, value: String) = Unit
        override fun getBool(key: String, def: Boolean) = def
        override fun putBool(key: String, value: Boolean) = Unit
    }

    @Test fun lockedAccountNeverExports() {
        val master = "test master zmyslony".toByteArray()
        vault().create()
        val s = Session("main", vault(), emptyList(), Prefs(NoPrefs), master, BreachIndex("2026-12-01\n"))
        assertTrue(s.load())
        assertNotNull(Export.decrypt(NexoPass.exportPassphrase(master), s.exportBytes()))
        s.close()
        assertFailsWith<IOException> { s.exportBytes() }
    }

    @Test fun sharedNamesGetADistinctSuggestion() {
        mapOf(
            "https://bank.co.nz/login" to "bank-co-nz",
            "shop.com.tr" to "shop-com-tr",
            "192.168.1.1" to "192-168-1-1",
            "someone.github.io" to "someone-github-io",
            "github.com" to null,
            "allegro.pl" to null,
            "onet.com.pl" to null,
            "discord" to null,
            "my-site-pl" to null,
        ).forEach { (raw, want) -> assertEquals(want, NexoPass.distinctSite(raw), raw) }
    }
}

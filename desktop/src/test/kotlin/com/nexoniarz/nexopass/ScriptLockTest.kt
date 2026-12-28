package com.nexoniarz.nexopass

import com.nexoniarz.nexopass.app.UnlockResult
import com.nexoniarz.nexopass.app.Unlocked
import com.nexoniarz.nexopass.app.Prefs
import com.nexoniarz.nexopass.desktop.ConfigKV
import com.nexoniarz.nexopass.desktop.Paths
import com.nexoniarz.nexopass.desktop.ScriptLock
import kotlin.test.*

/** Gradle points NEXOPASS_HOME at a scratch folder, never at the user's accounts. */
class ScriptLockTest {
    private fun entry(s: String) = Unlocked(ByteArray(32), s.toByteArray())

    @BeforeTest fun empty() {
        assertTrue("nexopass-test" in Paths.data.path, "refusing to touch ${Paths.data}")
        Paths.data.deleteRecursively()
    }

    @Test fun keyringKeepsAccountsAddedElsewhere() {
        val prefs = Prefs(ConfigKV())
        val mine = ScriptLock(prefs)
        mine.setup("password", "correct horse", mapOf("a" to entry("m a"), "b" to entry("m b")))
        val window = (mine.unlock("correct horse") as UnlockResult.Ok)
        val other = ScriptLock(prefs)
        val fresh = (other.unlock("correct horse") as UnlockResult.Ok)
        other.save(fresh.innerKey, fresh.keyring + ("c" to entry("m c")))
        mine.save(window.innerKey, window.keyring - "b")
        val now = (ScriptLock(prefs).unlock("correct horse") as UnlockResult.Ok).keyring
        assertEquals(setOf("a", "c"), now.keys)
    }

    @Test fun pinsAreOutdated() {
        val lock = ScriptLock(Prefs(ConfigKV()))
        assertFalse(lock.outdated)
        lock.setup("pin", "123456", mapOf("a" to entry("m a")))
        assertTrue(lock.outdated)
        assertNotNull(lock.problem("password", "12345678"))
        assertNull(lock.problem("password", "correct horse"))
        lock.setup("password", "correct horse", mapOf("a" to entry("m a")))
        assertFalse(lock.outdated)
    }
}

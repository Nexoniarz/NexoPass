package com.nexoniarz.nexopass.app

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import com.nexoniarz.nexopass.core.VaultFiles
import com.nexoniarz.nexopass.core.BreachFeed
import com.nexoniarz.nexopass.core.BreachIndex
import com.nexoniarz.nexopass.core.BreachReport
import com.nexoniarz.nexopass.core.SiteOptions
import com.nexoniarz.nexopass.core.Export
import com.nexoniarz.nexopass.core.NexoPass
import com.nexoniarz.nexopass.core.Rec
import com.nexoniarz.nexopass.core.Vault
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File
import java.time.LocalDate
import java.util.concurrent.ConcurrentHashMap

/**
 * The whole app: accounts on disk, the app unlock, and the keyring (every
 * account's vault key and master) while unlocked. Nothing secret is written
 * anywhere except encrypted.
 */
class AppState(val platform: Platform, val words: List<String>) {
    val prefs = platform.prefs
    val lock = platform.lock
    private val accountsDir = platform.accountsDir
    /** The last downloaded breach list. It is public data, so it is not encrypted. */
    private val breachFile = File(accountsDir.absoluteFile.parentFile, "breaches.tsv")
    private var breaches = loadBreaches()
    var breachStatus by mutableStateOf(BreachStatus.IDLE)
        private set

    enum class BreachStatus { IDLE, UPDATING, FAILED }

    private fun loadBreaches(): BreachIndex {
        val bundled = BreachIndex(platform.resource("breaches.tsv").decodeToString())
        val downloaded = try {
            if (breachFile.isFile) BreachIndex(breachFile.readText()) else null
        } catch (e: java.io.IOException) {
            null
        } catch (e: java.time.DateTimeException) {
            null // A damaged download is replaced by the next one.
        }
        return listOfNotNull(downloaded, bundled).maxBy { it.updated }
    }

    /** Downloads the current list, at most once a day unless [force]d. Keeps the old one when it fails. */
    suspend fun refreshBreaches(force: Boolean = false) {
        if (breachStatus == BreachStatus.UPDATING) return
        if (!force && (!prefs.liveBreaches || !prefs.breachAlerts || breaches.updated >= LocalDate.now())) return
        breachStatus = BreachStatus.UPDATING
        var result = BreachStatus.IDLE
        try {
            breaches = withContext(Dispatchers.IO) {
                val text = BreachFeed.download()
                val index = BreachIndex(text)
                VaultFiles.write(breachFile, text.toByteArray(), false)
                index
            }
            session?.breaches = breaches
        } catch (e: java.io.IOException) {
            result = BreachStatus.FAILED
        } finally {
            breachStatus = result // also when the screen closed in the middle
        }
    }

    var accounts by mutableStateOf(listOf<String>())
        private set
    var appUnlocked by mutableStateOf(false)
        private set
    /** Unlocked with a master (recovery, first run, update): an app unlock must be set now. */
    var needsAppSetup by mutableStateOf(false)
        private set
    var session by mutableStateOf<Session?>(null)
        private set
    /** Set when the account's master isn't in the keyring yet. */
    var needsMaster by mutableStateOf<String?>(null)
        private set
    var migrated by mutableStateOf(platform.migration == VaultFiles.Migration.MOVED)
        private set
    var firstRunCheck by mutableStateOf<String?>(null)
    /** Accounts whose site list came back from the backup; the user is told once. */
    var restored by mutableStateOf<String?>(null)

    private var keyring: MutableMap<String, Unlocked> = LinkedHashMap()
    private var innerKey: ByteArray? = null

    init {
        refreshAccounts()
    }

    val current get() = prefs.currentAccount

    fun refreshAccounts() {
        accounts = accountsDir.listFiles()
            ?.filter { File(it, platform.codec.fileName).isFile }
            ?.map { it.name }?.sorted() ?: emptyList()
        if (accounts.isNotEmpty() && current !in accounts) prefs.currentAccount = accounts.first()
    }

    private fun vault(name: String, key: ByteArray) = Vault(File(accountsDir, "$name/${platform.codec.fileName}"), key, platform.codec)

    /** After the PIN/password/pattern or biometrics. */
    fun unlockApp(r: UnlockResult.Ok) {
        innerKey = r.innerKey
        keyring = r.keyring
        needsAppSetup = false
        openAccount(current)
        appUnlocked = true
    }

    /**
     * Opens an account with its master (recovery, update, or an account not in
     * the keyring yet). Slow. Anything but OK and RESTORED means it stays closed.
     */
    fun unlockWithMaster(name: String, master: ByteArray): Vault.Opened {
        val u = Unlocked(NexoPass.vaultKey(master), master)
        val known = keyring[name]?.vaultKey?.contentEquals(u.vaultKey) == true
        val opened = vault(name, u.vaultKey).open(known)
        if (opened == Vault.Opened.RESTORED) restored = name
        if (opened != Vault.Opened.OK && opened != Vault.Opened.RESTORED) return opened
        keyring[name] = u
        if (innerKey == null) needsAppSetup = true else saveKeyring()
        needsMaster = null
        open(name, u)
        appUnlocked = true
        return opened
    }

    /** New account: empty vault, master into the keyring. Slow. */
    fun createAccount(name: String, master: ByteArray) {
        val u = Unlocked(NexoPass.vaultKey(master), master)
        vault(name, u.vaultKey).create()
        keyring[name] = u
        refreshAccounts()
        firstRunCheck = NexoPass.checkWords(master, words)
        if (innerKey == null) needsAppSetup = true else saveKeyring()
        needsMaster = null
        open(name, u)
        appUnlocked = true
    }

    fun openAccount(name: String) {
        prefs.currentAccount = name
        session?.close()
        session = null
        val u = keyring[name]
        needsMaster = if (u != null && open(name, u)) null else name
    }

    private fun open(name: String, u: Unlocked): Boolean {
        val s = Session(name, vault(name, u.vaultKey.copyOf()), words, prefs, u.master, breaches)
        when (s.open()) {
            Vault.Opened.OK -> {}
            Vault.Opened.RESTORED -> restored = name
            else -> return false
        }
        session?.close()
        session = s
        prefs.currentAccount = name
        return true
    }

    /** Slow (Argon2). */
    fun setupApp(method: String, secret: String) {
        innerKey = lock.setup(method, secret, keyring)
    }

    /** The unlock used a method that is no longer offered: a new one must be set before anything else. */
    fun requireNewUnlock() {
        needsAppSetup = true
    }

    fun finishAppSetup() {
        needsAppSetup = false
    }

    fun innerKey() = innerKey!!

    fun masterOf(name: String) = keyring[name]?.master?.decodeToString()

    fun renameAccount(old: String, new: String): Boolean {
        val source = File(accountsDir, old).toPath()
        val target = File(accountsDir, new).toPath()
        val updated = LinkedHashMap(keyring)
        updated.remove(old)?.let { updated[new] = it }
        try {
            java.nio.file.Files.move(source, target)
            try {
                innerKey?.let { lock.save(it, updated) }
            } catch (e: java.io.IOException) {
                java.nio.file.Files.move(target, source)
                throw e
            }
        } catch (e: java.io.IOException) {
            refreshAccounts()
            if (old !in accounts && new in accounts) openAccount(new)
            return false
        }
        keyring = updated
        refreshAccounts()
        openAccount(new)
        return true
    }

    /** True when [master] opens [name]. Slow. */
    fun checkMaster(name: String, master: ByteArray) = vault(name, NexoPass.vaultKey(master)).load()

    fun detachAccount(name: String) {
        if (session?.name == name) {
            session?.close()
            session = null
        }
        File(accountsDir, name).deleteRecursively()
        keyring.remove(name)?.let { it.master.fill(0); it.vaultKey.fill(0) }
        saveKeyring()
        refreshAccounts()
        if (accounts.isEmpty()) {
            // Nothing left: start over.
            lock.wipe()
            lock()
        } else {
            openAccount(accounts.first())
        }
    }

    private fun saveKeyring() {
        innerKey?.let { lock.save(it, keyring) }
    }

    fun lock() {
        session?.close()
        session = null
        keyring.values.forEach { it.master.fill(0); it.vaultKey.fill(0) }
        keyring = LinkedHashMap()
        innerKey?.fill(0)
        innerKey = null
        needsMaster = null
        needsAppSetup = false
        appUnlocked = false
        migrated = false
    }
}

/** One open account and its local display choices. */
class Session(val name: String, private val vault: Vault, val words: List<String>, val prefs: Prefs, master: ByteArray, breaches: BreachIndex) {
    var breaches by mutableStateOf(breaches)
    private val master = master.copyOf()
    private val cache = ConcurrentHashMap<Rec, String>()
    var records by mutableStateOf(listOf<Rec>())
        private set

    private var choices by mutableStateOf(emptySet<String>())
    var optionsUnavailable by mutableStateOf(false)
        private set

    fun favorite(r: Rec) = SiteOptions.favorite(r) in choices
    fun dismissed(r: Rec, report: BreachReport) = SiteOptions.dismissal(r, report) in choices
    fun alerts(r: Rec) = if (!prefs.breachAlerts) emptyList() else breaches.reports(r.site)
        .filter { it.needsReview(r) && !dismissed(r, it) }

    fun toggleChoice(id: String) {
        if (optionsUnavailable) throw java.io.IOException("Site options unavailable")
        val next = if (id in choices) choices - id else choices + id
        vault.options.write(next)
        choices = next
    }

    @Volatile private var closed = false

    fun load() = open().let { it == Vault.Opened.OK || it == Vault.Opened.RESTORED }

    fun open(): Vault.Opened {
        // The keyring's keys have opened this vault before, so a failure means damage.
        val opened = vault.open(keyIsRight = true)
        if (opened != Vault.Opened.OK && opened != Vault.Opened.RESTORED) return opened
        try {
            choices = vault.options.read()
        } catch (_: java.io.IOException) {
            optionsUnavailable = true
        }
        records = vault.records.toList()
        return opened
    }

    fun close() {
        closed = true
        master.fill(0)
        cache.clear()
    }

    val current get() = records.filter { it.current }.sortedWith(compareBy({ it.site }, { it.user }))

    fun password(r: Rec) = cache.getOrPut(r) {
        NexoPass.password(master, words, r.site, r.user, r.version, r.mode)
    }

    fun checkWords() = NexoPass.checkWords(master, words)

    fun add(site: String, user: String, version: Int, mode: String) = edit { add(site, user, version, mode) }
    fun rotate(r: Rec, mode: String) = edit { rotate(r, mode) }
    fun remove(r: Rec) = edit { remove(r); r }
    fun removeVersion(r: Rec) = edit { removeVersion(r); r }

    /**
     * Encrypted copy of the site list; slow (Argon2). Closing wipes the master, and
     * an export made with a wiped one would never open, so it is checked before and after.
     */
    fun exportBytes(): ByteArray {
        failIfClosed()
        val passphrase = NexoPass.exportPassphrase(master)
        failIfClosed()
        return Export.encrypt(passphrase, Vault.text(vault.records).toByteArray())
    }

    private fun failIfClosed() {
        if (closed) throw java.io.IOException("The account is locked")
    }

    /** Merges an export into the list. Number of new entries, or null if it doesn't open. Slow. */
    fun importBytes(data: ByteArray): Int? {
        failIfClosed()
        val plain = Export.decrypt(NexoPass.exportPassphrase(master), data) ?: return null
        val n = vault.mergeIn(Vault.parse(plain.decodeToString()))
        records = vault.records.toList()
        return n
    }

    private fun edit(block: Vault.() -> Rec): Rec {
        val r = vault.block()
        records = vault.records.toList()
        return r
    }
}

sealed interface Screen {
    data object List : Screen
    data object Add : Screen
    data object Settings : Screen
    data object NewAccount : Screen
    data class Detail(val site: String, val user: String) : Screen
}

package com.nexoniarz.nexopass.desktop

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.isCtrlPressed
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.unit.DpSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Window
import androidx.compose.ui.window.WindowPosition
import androidx.compose.ui.window.application
import androidx.compose.ui.window.rememberWindowState
import com.nexoniarz.nexopass.app.AppState
import com.nexoniarz.nexopass.app.LocalPlatform
import com.nexoniarz.nexopass.app.Platform
import com.nexoniarz.nexopass.app.Prefs
import com.nexoniarz.nexopass.core.VaultFiles
import com.nexoniarz.nexopass.core.NexoPass
import com.nexoniarz.nexopass.core.PgpVaultCodec
import com.nexoniarz.nexopass.ui.App
import com.nexoniarz.nexopass.ui.NexoTheme
import com.nexoniarz.nexopass.ui.ParticleBackground
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.awt.Dimension
import java.awt.FileDialog
import java.awt.Frame
import java.awt.Toolkit
import java.awt.datatransfer.Clipboard
import java.awt.datatransfer.DataFlavor
import java.awt.datatransfer.StringSelection
import java.awt.datatransfer.SystemFlavorMap
import java.awt.datatransfer.Transferable
import java.io.File
import java.util.Timer
import kotlin.concurrent.schedule

fun main() = application {
    val platform = remember { DesktopPlatform() }
    val app = remember { AppState(platform, NexoPass.loadWords(platform.resource("eff_large_wordlist.txt"))) }
    val state = rememberWindowState(size = DpSize(1100.dp, 760.dp), position = WindowPosition(Alignment.Center))
    Window(
        onCloseRequest = ::exitApplication,
        title = "NexoPass",
        state = state,
        icon = painterResource("nexopass.png"),
        onPreviewKeyEvent = { e ->
            // Esc goes back, like the back gesture on the phone.
            when {
                e.type != KeyEventType.KeyDown -> false
                e.key == Key.Escape -> platform.back()
                e.isCtrlPressed && e.key == Key.L && app.appUnlocked && !app.needsAppSetup -> {
                    app.lock()
                    true
                }
                e.isCtrlPressed && e.key == Key.F -> platform.search()
                e.isCtrlPressed && e.key == Key.N -> platform.addSite()
                else -> false
            }
        },
    ) {
        LaunchedEffect(Unit) {
            window.minimumSize = Dimension(380, 520)
            platform.window = window
        }
        val dark = when (platform.prefs.theme) {
            "dark" -> true
            "light" -> false
            else -> isSystemInDarkTheme()
        }
        CompositionLocalProvider(LocalPlatform provides platform) {
            NexoTheme(dark) {
                ParticleBackground(dark = dark, animated = platform.prefs.particles) {
                    App(app)
                }
            }
        }
    }
}

class DesktopPlatform : Platform {
    override val prefs = Prefs(ConfigKV())
    override val lock = ScriptLock(prefs)
    override val codec = PgpVaultCodec
    override val accountsDir: File = Paths.accounts
    override val migration = VaultFiles.migrate(File(Paths.data, codec.fileName), accountsDir)
    override val minAutoLockMinutes = 1
    override val animationsEnabled = true
    override val aboutText =
        if (Paths.windows) "Same passwords as the phone app and the nexopass command on Linux."
        else "Shares accounts, site lists and the app password with the nexopass command. Same passwords as the phone app."

    var window: Frame? = null
    private var onBack: (() -> Unit)? = null

    private var searchAction: (() -> Unit)? = null
    private var addAction: (() -> Unit)? = null

    fun search() = searchAction?.invoke() != null
    fun addSite() = addAction?.invoke() != null

    @Composable
    override fun VaultShortcuts(onSearch: () -> Unit, onAdd: () -> Unit) {
        val currentSearch by rememberUpdatedState(onSearch)
        val add by rememberUpdatedState(onAdd)
        DisposableEffect(Unit) {
            searchAction = { currentSearch() }
            addAction = { add() }
            onDispose {
                searchAction = null
                addAction = null
            }
        }
    }

    fun back(): Boolean {
        val b = onBack ?: return false
        b()
        return true
    }

    init {
        if (migration == VaultFiles.Migration.MOVED) {
            File(Paths.data, "quick.gpg").delete()
            File(Paths.data, "quick.meta").delete()
        }
    }

    override fun resource(name: String): ByteArray =
        DesktopPlatform::class.java.getResourceAsStream("/$name")!!.use { it.readBytes() }

    override fun copySecret(text: String, seconds: Int) {
        val clipboard: Clipboard = Toolkit.getDefaultToolkit().systemClipboard
        clipboard.setContents(SecretSelection(text), null)
        Timer(true).schedule(seconds * 1000L) {
            runCatching {
                if (clipboard.getData(DataFlavor.stringFlavor) == text) clipboard.setContents(StringSelection(""), null)
            }
        }
    }

    @Composable
    override fun BackHandler(enabled: Boolean, onBack: () -> Unit) {
        val current by rememberUpdatedState(onBack)
        DisposableEffect(enabled) {
            val handler = { current() }
            if (enabled) this@DesktopPlatform.onBack = handler
            onDispose { if (this@DesktopPlatform.onBack === handler) this@DesktopPlatform.onBack = null }
        }
    }

    @Composable
    override fun AutoLock(app: AppState) {
        val focused by rememberUpdatedState(LocalWindowInfo.current.isWindowFocused)
        LaunchedEffect(Unit) {
            var awaySince = 0L
            while (true) {
                delay(2_000)
                val limit = maxOf(prefs.autoLockMinutes, minAutoLockMinutes) * 60_000L
                if (focused) {
                    awaySince = 0
                } else {
                    if (awaySince == 0L) awaySince = System.currentTimeMillis()
                    if (app.appUnlocked && !app.needsAppSetup && System.currentTimeMillis() - awaySince >= limit) app.lock()
                }
            }
        }
    }

    @Composable
    override fun rememberExport(content: () -> ByteArray, onDone: (Boolean) -> Unit): (String) -> Unit {
        val scope = rememberCoroutineScope()
        return { name ->
            val d = FileDialog(window, "Export site list", FileDialog.SAVE).apply {
                file = name
                isVisible = true
            }
            if (d.file != null) {
                val target = File(d.directory, d.file)
                scope.launch {
                    val ok = withContext(Dispatchers.IO) { runCatching { writeAtomically(target, content()) }.isSuccess }
                    onDone(ok)
                }
            }
        }
    }

    @Composable
    override fun rememberImport(onBytes: (ByteArray?) -> Unit): () -> Unit = {
        val d = FileDialog(window, "Import site list", FileDialog.LOAD).apply { isVisible = true }
        if (d.file != null) onBytes(runCatching { File(d.directory, d.file).readBytes() }.getOrNull())
    }
}

/**
 * Plain text plus KDE's password hint, so Klipper keeps the password out of
 * its clipboard history. Other desktops just see text.
 */
private class SecretSelection(private val text: String) : Transferable {
    private val hint = DataFlavor("application/x-kde-passwordManagerHint;class=java.io.InputStream")

    init {
        (SystemFlavorMap.getDefaultFlavorMap() as SystemFlavorMap).apply {
            addUnencodedNativeForFlavor(hint, "x-kde-passwordManagerHint")
            addFlavorForUnencodedNative("x-kde-passwordManagerHint", hint)
        }
    }

    override fun getTransferDataFlavors() = arrayOf(DataFlavor.stringFlavor, hint)
    override fun isDataFlavorSupported(flavor: DataFlavor) = flavor == DataFlavor.stringFlavor || flavor == hint
    override fun getTransferData(flavor: DataFlavor): Any = when (flavor) {
        DataFlavor.stringFlavor -> text
        else -> "secret".byteInputStream()
    }
}

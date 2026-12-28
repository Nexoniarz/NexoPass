package com.nexoniarz.nexopass.ui

import com.nexoniarz.nexopass.app.*
import com.nexoniarz.nexopass.core.*

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

// --- site list -----------------------------------------------------------------------------

enum class SiteFilter { All, Favorites, Alerts }

@Composable
fun ListScreen(
    app: AppState, session: Session, all: List<Rec>, alerts: Set<Rec>,
    query: String, onQuery: (String) -> Unit, filter: SiteFilter, onFilter: (SiteFilter) -> Unit,
    listState: LazyListState, search: FocusRequester, active: Screen, onOpen: (Rec) -> Unit,
    onAdd: () -> Unit, onSettings: () -> Unit, onNewAccount: () -> Unit,
) {
    val scope = rememberCoroutineScope()
    val prefs = session.prefs
    var checkWords by remember { mutableStateOf<String?>(null) }
    val q = query.trim().lowercase()
    val selected = if (filter == SiteFilter.Alerts && !prefs.breachAlerts) SiteFilter.All else filter
    val pool = when (selected) {
        SiteFilter.All -> all
        SiteFilter.Alerts -> all.filter { it in alerts }
        SiteFilter.Favorites -> all.filter { session.favorite(it) }
    }
    val guess = NexoPass.normalizeSite(query)
    val matches = pool.filter { q in it.site || q in it.user || ('.' in q && '@' !in q && it.site == guess) }
    val list = when (prefs.siteOrder) {
        "recent" -> matches.sortedByDescending { it.since }
        "oldest" -> matches.sortedBy { it.since }
        else -> matches
    }
    val suggestions = if (list.isEmpty() && guess != null) NexoPass.suggestions(guess, "", pool) else emptyList()
    LaunchedEffect(prefs.breachAlerts) { if (!prefs.breachAlerts && filter == SiteFilter.Alerts) onFilter(SiteFilter.All) }

    Scaffold(containerColor = Color.Transparent) { pad ->
        Column(Modifier.fillMaxSize().padding(pad).padding(horizontal = 16.dp)) {
            Row(Modifier.fillMaxWidth().padding(top = 12.dp), verticalAlignment = Alignment.CenterVertically) {
                Logo(38.dp)
                Text("NexoPass", Modifier.weight(1f).padding(start = 10.dp),
                    style = MaterialTheme.typography.titleLarge.copy(brush = BrandBrush, fontWeight = FontWeight.Bold))
                IconButton(onClick = onSettings) { Icon(Icons.Rounded.Settings, "Settings") }
                FilledTonalIconButton(onClick = app::lock) { Icon(Icons.Rounded.Lock, "Lock") }
            }
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Box(Modifier.weight(1f)) { AccountSwitcher(app, session, all.size, onNewAccount) }
                IconButton(onClick = { scope.launch { checkWords = withContext(Dispatchers.Default) { session.checkWords() } } }) {
                    Icon(Icons.Rounded.Verified, "Check words", tint = MaterialTheme.colorScheme.primary)
                }
            }
            OutlinedTextField(
                query, onQuery, Modifier.fillMaxWidth().focusRequester(search),
                placeholder = { Text("Search sites or logins") },
                leadingIcon = { Icon(Icons.Rounded.Search, null) },
                trailingIcon = { if (query.isNotEmpty()) IconButton(onClick = { onQuery("") }) { Icon(Icons.Rounded.Close, "Clear") } },
                singleLine = true, shape = MaterialTheme.shapes.medium,
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
                keyboardActions = KeyboardActions(onSearch = { list.firstOrNull()?.let(onOpen) }),
            )
            Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                FilterChip(selected == SiteFilter.All, { onFilter(SiteFilter.All) }, { Text("All") })
                FilterChip(selected == SiteFilter.Favorites, { onFilter(SiteFilter.Favorites) }, { Text("Favorites") })
                if (prefs.breachAlerts) FilterChip(selected == SiteFilter.Alerts, { onFilter(SiteFilter.Alerts) },
                    { Text("Alerts · ${alerts.size}") })
            }
            if (session.optionsUnavailable) Text("Favorites and dismissals couldn't be loaded.", color = MaterialTheme.colorScheme.error)
            if (alerts.isNotEmpty() || selected == SiteFilter.Alerts) BreachSource(session)
            LazyColumn(Modifier.weight(1f).fillMaxWidth().imePadding(), state = listState,
                verticalArrangement = Arrangement.spacedBy(if (prefs.compactRows) 3.dp else 8.dp)) {
                if (suggestions.isNotEmpty()) item { SectionTitle("Did you mean") }
                if (list.isEmpty() && suggestions.isEmpty()) item {
                    EmptyState(when {
                        q.isNotEmpty() -> "No matching sites"
                        selected == SiteFilter.Favorites -> "Star a site to keep it here."
                        selected == SiteFilter.Alerts -> "No pending matches in the breach list."
                        else -> "Add your first site to get started."
                    })
                }
                items(list.ifEmpty { suggestions }, key = { it.site + "\u001f" + it.user }) { r ->
                    SiteRow(r, session, active == Screen.Detail(r.site, r.user), r in alerts) { onOpen(r) }
                }
            }
            Button(onClick = onAdd, modifier = Modifier.fillMaxWidth().padding(vertical = 12.dp).height(48.dp)) {
                Icon(Icons.Rounded.Add, null)
                Spacer(Modifier.width(6.dp))
                Text("Add site")
            }
        }
    }

    app.firstRunCheck?.let { words ->
        AlertDialog(
            onDismissRequest = {},
            icon = { Icon(Icons.Rounded.Verified, null) },
            confirmButton = { TextButton(onClick = { app.firstRunCheck = null }) { Text("Got it") } },
            title = { Text("Check words") },
            text = { Text("$words\n\nYour PC shows the same two words for the same master. If they differ, the masters differ.") },
        )
    }
    checkWords?.let {
        AlertDialog(
            onDismissRequest = { checkWords = null },
            icon = { Icon(Icons.Rounded.Verified, null) },
            confirmButton = { TextButton(onClick = { checkWords = null }) { Text("OK") } },
            title = { Text("Check words") },
            text = { Text(it, style = MaterialTheme.typography.titleLarge) },
        )
    }
}

@Composable
private fun SiteRow(r: Rec, session: Session, selected: Boolean, alert: Boolean, onClick: () -> Unit) {
    val compact = session.prefs.compactRows
    val colors = MaterialTheme.colorScheme
    Surface(onClick = onClick, shape = MaterialTheme.shapes.small,
        color = if (selected) colors.primaryContainer else colors.surfaceContainer.copy(alpha = .85f),
        border = if (selected) BorderStroke(1.dp, colors.primary) else null) {
        Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = if (compact) 7.dp else 13.dp),
            verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Avatar(r.site, if (compact) 32.dp else 42.dp)
            Column(Modifier.weight(1f)) {
                Text(r.site, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold,
                    maxLines = 1, overflow = TextOverflow.Ellipsis)
                if (r.user.isNotEmpty()) Text(if (session.prefs.hideLogins) "••••••" else r.user,
                    style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
            if (session.favorite(r)) Icon(Icons.Rounded.Star, "Favorite", Modifier.size(18.dp), tint = colors.primary)
            if (alert) Icon(Icons.Rounded.WarningAmber, "Possible site breach", Modifier.size(20.dp), tint = colors.error)
            Tag("v${r.version}", colors.secondaryContainer)
        }
    }
}

@Composable
fun Overview(session: Session, sites: List<Rec>, alerts: Set<Rec>, onOpen: (Rec) -> Unit, onAdd: () -> Unit) {
    val recent = sites.filterNot { it in alerts }.sortedByDescending { it.since }.take(5)
    LazyColumn(Modifier.fillMaxSize().systemBarsPadding(), contentPadding = PaddingValues(28.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)) {
        item {
            SectionTitle("Account · ${session.name}")
            Text("Your vault", style = MaterialTheme.typography.headlineLarge, fontWeight = FontWeight.Bold)
        }
        item {
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                for ((label, count) in listOf("Sites" to sites.size, "Favorites" to sites.count { session.favorite(it) },
                    "Archived" to session.records.count { !it.current })) {
                    GlassCard(Modifier.weight(1f), padding = 16.dp) {
                        Text("$count", style = MaterialTheme.typography.headlineMedium, color = MaterialTheme.colorScheme.primary)
                        Text(label, style = MaterialTheme.typography.bodyMedium)
                    }
                }
            }
        }
        if (alerts.isNotEmpty()) {
            item {
                SectionTitle("Review possible breaches")
                BreachSource(session)
            }
            items(alerts.take(3)) { SiteRow(it, session, false, true) { onOpen(it) } }
        }
        if (sites.isEmpty()) {
            item {
                GlassCard {
                    Text("Add a site and choose a password format. You can copy the result here whenever you need it.")
                    Spacer(Modifier.height(16.dp))
                    Button(onClick = onAdd) { Text("Add your first site") }
                }
            }
        } else {
            if (recent.isNotEmpty()) item { SectionTitle("Recently updated") }
            items(recent) { r ->
                Surface(onClick = { onOpen(r) }, shape = MaterialTheme.shapes.small,
                    color = MaterialTheme.colorScheme.surfaceContainer.copy(alpha = .85f)) {
                    Row(Modifier.fillMaxWidth().padding(14.dp), verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        Avatar(r.site, 36.dp)
                        Column(Modifier.weight(1f)) {
                            Text(r.site, fontWeight = FontWeight.SemiBold, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            Text(if (!session.prefs.hideLogins && r.user.isNotEmpty()) r.user else modeLabel(r.mode),
                                style = MaterialTheme.typography.bodySmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                        Text(r.since, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
                        Icon(Icons.Rounded.ChevronRight, "Open")
                    }
                }
            }
        }
    }
}

/** "main ▾ · 12 sites": tap to switch account or add one. */
@Composable
private fun AccountSwitcher(app: AppState, session: Session, sites: Int, onNewAccount: () -> Unit) {
    var open by remember { mutableStateOf(false) }
    Box {
        Row(
            Modifier.clip(CircleShape).clickable { open = true }.padding(end = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(session.name, Modifier.weight(1f, fill = false), maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.labelLarge, color = MaterialTheme.colorScheme.primary)
            Icon(Icons.Rounded.ArrowDropDown, "Switch account", tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(18.dp))
            Text(" · $sites site${if (sites == 1) "" else "s"}", style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
            app.accounts.forEach { a ->
                DropdownMenuItem(
                    text = { Text(a, fontWeight = if (a == session.name) FontWeight.Bold else FontWeight.Normal) },
                    leadingIcon = { Icon(if (a == session.name) Icons.Rounded.CheckCircle else Icons.Rounded.AccountCircle, null) },
                    onClick = { open = false; if (a != session.name) app.openAccount(a) },
                )
            }
            HorizontalDivider()
            DropdownMenuItem(text = { Text("Add account") }, leadingIcon = { Icon(Icons.Rounded.PersonAdd, null) }, onClick = { open = false; onNewAccount() })
        }
    }
}

// --- add site ------------------------------------------------------------------------------

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun AddScreen(session: Session, onBack: () -> Unit, onOpen: (Rec) -> Unit) {
    var saveFailed by remember { mutableStateOf(false) }
    var site by remember { mutableStateOf("") }
    var user by remember { mutableStateOf("") }
    var version by remember { mutableStateOf("1") }
    var mode by remember { mutableStateOf(session.prefs.defaultMode) }
    val normSite = NexoPass.normalizeSite(site)
    val normUser = NexoPass.normalizeUser(user)
    val ver = version.toIntOrNull()?.takeIf { it in 1..9999 }
    val existing = if (normSite != null && normUser != null) session.current.firstOrNull { it.site == normSite && it.user == normUser } else null
    val similar = if (normSite != null && normUser != null) NexoPass.suggestions(normSite, normUser, session.current) else emptyList()

    Scaffold(
        containerColor = Color.Transparent,
        topBar = {
            TopAppBar(
                title = { Text("Add site") },
                navigationIcon = { IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, "Back") } },
                colors = TopAppBarDefaults.topAppBarColors(containerColor = Color.Transparent),
            )
        },
    ) { pad ->
        Column(Modifier.padding(pad).imePadding().verticalScroll(rememberScrollState()).padding(16.dp)) {
            GlassCard {
                OutlinedTextField(
                    site, { site = it }, Modifier.fillMaxWidth(), singleLine = true,
                    label = { Text("Site") },
                    placeholder = { Text("discord, allegro.pl, …") },
                    leadingIcon = { Icon(Icons.Rounded.Language, null) },
                    supportingText = {
                        Text(
                            when {
                                site.isBlank() -> "Case doesn't matter. Links work too."
                                normSite == null -> "Not a valid site name."
                                else -> "Saved as: $normSite"
                            },
                        )
                    },
                    isError = site.isNotBlank() && normSite == null,
                    shape = MaterialTheme.shapes.medium,
                )
                NexoPass.distinctSite(site)?.let { distinct ->
                    Text(
                        "Unrelated sites also shorten to \"$normSite\" and would get the same password for the same login.",
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.error,
                    )
                    TextButton(onClick = { site = distinct }) { Text("Use \"$distinct\" instead") }
                }
                OutlinedTextField(
                    user, { user = it }, Modifier.fillMaxWidth(), singleLine = true,
                    label = { Text("Account name (optional)") },
                    leadingIcon = { Icon(Icons.Rounded.Person, null) },
                    supportingText = { Text("Only if you have several accounts on this site.") },
                    shape = MaterialTheme.shapes.medium,
                )
                OutlinedTextField(
                    version, { version = it.filter(Char::isDigit) }, Modifier.fillMaxWidth(), singleLine = true,
                    label = { Text("Start at version") },
                    leadingIcon = { Icon(Icons.Rounded.History, null) },
                    supportingText = { Text("Keep 1, unless you already rotated this site on your PC.") },
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                    isError = ver == null,
                    shape = MaterialTheme.shapes.medium,
                )
                Spacer(Modifier.height(4.dp))
                ModePicker(mode) { mode = it }
            }

            AnimatedVisibility(existing != null || similar.isNotEmpty()) {
                GlassCard(Modifier.padding(top = 12.dp)) {
                    if (existing != null) {
                        Text("${existing.label} is already on your list.", style = MaterialTheme.typography.titleSmall)
                        TextButton(onClick = { onOpen(existing) }) { Text("Open it") }
                    } else {
                        Text("Did you mean:", style = MaterialTheme.typography.titleSmall)
                        similar.forEach { r ->
                            Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth().clickable { onOpen(r) }.padding(vertical = 6.dp)) {
                                Avatar(r.site, 32.dp)
                                Text(r.label, Modifier.weight(1f).padding(start = 10.dp))
                                Text("Open", color = MaterialTheme.colorScheme.primary)
                            }
                        }
                        Text(
                            "If not, \"$normSite\" is a different site and you can add it below.",
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
            }

            Spacer(Modifier.height(16.dp))
            if (saveFailed) Text("Could not save this site. Check storage and try again.", color = MaterialTheme.colorScheme.error)
            GradientButton(
                "Add",
                enabled = normSite != null && normUser != null && ver != null && existing == null,
                onClick = {
                    try {
                        onOpen(session.add(normSite!!, normUser!!, ver!!, mode))
                    } catch (e: java.io.IOException) {
                        saveFailed = true
                    }
                },
            )
        }
    }
}

@Composable
fun ModePicker(mode: String, onChange: (String) -> Unit) {
    val words = NexoPass.wordCount(mode)
    val chars = words == null
    val length = if (chars) mode.removePrefix("chars").toInt() else 20
    val count = words ?: 5
    Text("Password type", style = MaterialTheme.typography.titleSmall)
    Row(Modifier.padding(vertical = 6.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        FilterChip(selected = !chars, onClick = { onChange(NexoPass.wordsMode(count)) }, label = { Text("Words") })
        FilterChip(selected = chars, onClick = { onChange("chars$length") }, label = { Text("Characters") })
    }
    if (chars) {
        Text(
            "$length random characters, for sites with a length limit",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Slider(
            value = length.toFloat(),
            onValueChange = { onChange("chars${it.toInt()}") },
            valueRange = NexoPass.MIN_LENGTH.toFloat()..NexoPass.MAX_LENGTH.toFloat(),
            steps = NexoPass.MAX_LENGTH - NexoPass.MIN_LENGTH - 1,
        )
    } else {
        Text(
            "$count words, easy to type. More words, stronger password.",
            style = MaterialTheme.typography.bodySmall,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Slider(
            value = count.toFloat(),
            onValueChange = { onChange(NexoPass.wordsMode(it.toInt())) },
            valueRange = NexoPass.MIN_WORDS.toFloat()..NexoPass.MAX_WORDS.toFloat(),
            steps = NexoPass.MAX_WORDS - NexoPass.MIN_WORDS - 1,
        )
    }
}

// --- site detail ---------------------------------------------------------------------------

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun DetailScreen(session: Session, site: String, user: String, onBack: () -> Unit) {
    val history = session.records.filter { it.site == site && it.user == user }.sortedByDescending { it.version }
    val current = history.firstOrNull { it.current }
    var archiveVersion by remember { mutableStateOf<Int?>(null) }
    var confirmRotate by remember { mutableStateOf(false) }
    var confirmRemove by remember { mutableStateOf(false) }
    var deleteVersion by remember { mutableStateOf<Rec?>(null) }
    val snackbar = remember { SnackbarHostState() }
    val scope = rememberCoroutineScope()
    val platform = LocalPlatform.current
    val seconds = session.prefs.clipSeconds
    val onCopy: (String) -> Unit = { pw ->
        platform.copySecret(pw, seconds)
        scope.launch { snackbar.currentSnackbarData?.dismiss(); snackbar.showSnackbar("Copied. Clipboard clears in $seconds s.") }
    }

    fun saveChange(change: () -> Unit) {
        try {
            change()
        } catch (e: java.io.IOException) {
            scope.launch { snackbar.showSnackbar("Could not save the change. Check storage and try again.") }
        }
    }

    if (current == null) {
        LaunchedEffect(Unit) { onBack() }
        return
    }

    Scaffold(
        containerColor = Color.Transparent,
        snackbarHost = { SnackbarHost(snackbar) },
        topBar = {
            TopAppBar(
                title = { Text("Site details") },
                navigationIcon = { IconButton(onClick = onBack) { Icon(Icons.AutoMirrored.Rounded.ArrowBack, "Back") } },
                actions = {
                    val starred = session.favorite(current)
                    IconButton(onClick = { saveChange { session.toggleChoice(SiteOptions.favorite(current)) } }) {
                        Icon(if (starred) Icons.Rounded.Star else Icons.Rounded.StarBorder,
                            if (starred) "Remove favorite" else "Add favorite", tint = MaterialTheme.colorScheme.primary)
                    }
                    IconButton(onClick = { confirmRemove = true }) { Icon(Icons.Rounded.DeleteOutline, "Remove") }
                },
                colors = TopAppBarDefaults.topAppBarColors(containerColor = Color.Transparent),
            )
        },
    ) { pad ->
        LazyColumn(
            Modifier.padding(pad),
            contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 32.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            item {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Avatar(site, 64.dp)
                    Column(Modifier.weight(1f).padding(start = 16.dp)) {
                        Text(site, style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold)
                        if (user.isNotEmpty()) Text(user, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                    if (user.isNotEmpty()) IconButton(onClick = {
                        platform.copySecret(user, seconds)
                        scope.launch { snackbar.showSnackbar("Login copied for $seconds s.") }
                    }) { Icon(Icons.Rounded.ContentCopy, "Copy login") }
                }
            }
            item { PasswordCard(session, current, highlight = true, onCopy = onCopy) }
            if (session.prefs.breachAlerts && session.breaches.reports(site).isNotEmpty()) {
                item { BreachNotices(session, current) { id -> saveChange { session.toggleChoice(id) } } }
            }
            item {
                OutlinedButton(onClick = { confirmRotate = true }, modifier = Modifier.fillMaxWidth()) {
                    Icon(Icons.Rounded.Autorenew, null)
                    Spacer(Modifier.width(8.dp))
                    Text("Change password · v${current.version + 1}")
                }
            }
            val old = history.filter { !it.current }
            if (old.isNotEmpty()) {
                item { SectionTitle("Password history · ${old.size}") }
                items(old, key = { it.version }) { record ->
                    if (archiveVersion == record.version) {
                        TextButton(onClick = { archiveVersion = null }) { Text("Close v${record.version}") }
                        PasswordCard(session, record, highlight = false, onCopy = onCopy, onDelete = { deleteVersion = record })
                    } else {
                        Surface(onClick = { archiveVersion = record.version }, shape = MaterialTheme.shapes.small,
                            color = MaterialTheme.colorScheme.surfaceContainer) {
                            Row(Modifier.fillMaxWidth().padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                                Text("v${record.version} · ${modeLabel(record.mode)}", Modifier.weight(1f))
                                Text(record.until, style = MaterialTheme.typography.bodySmall)
                                Icon(Icons.Rounded.ExpandMore, "Open archived version")
                            }
                        }
                    }
                }
            }

        }
    }

    if (confirmRotate) {
        var mode by remember { mutableStateOf(current.mode) }
        AlertDialog(
            onDismissRequest = { confirmRotate = false },
            icon = { Icon(Icons.Rounded.Autorenew, null) },
            title = { Text("Switch to version ${current.version + 1}?") },
            text = {
                Column {
                    Text("Version ${current.version} goes to the archive. Then change the password on the site to the new one.")
                    Spacer(Modifier.height(12.dp))
                    ModePicker(mode) { mode = it }
                }
            },
            confirmButton = {
                TextButton(onClick = {
                    confirmRotate = false
                    saveChange { session.rotate(current, mode) }
                }) { Text("Switch") }
            },
            dismissButton = { TextButton(onClick = { confirmRotate = false }) { Text("Cancel") } },
        )
    }
    deleteVersion?.let { r ->
        AlertDialog(
            onDismissRequest = { deleteVersion = null },
            icon = { Icon(Icons.Rounded.Delete, null) },
            title = { Text("Delete v${r.version} from the archive?") },
            text = { Text("Only this old version disappears from the list. The current password doesn't change.") },
            confirmButton = {
                TextButton(onClick = {
                    deleteVersion = null
                    saveChange { session.removeVersion(r) }
                }) { Text("Delete") }
            },
            dismissButton = { TextButton(onClick = { deleteVersion = null }) { Text("Cancel") } },
        )
    }
    if (confirmRemove) {
        AlertDialog(
            onDismissRequest = { confirmRemove = false },
            icon = { Icon(Icons.Rounded.Delete, null) },
            title = { Text("Remove ${current.label}?") },
            text = { Text("Removes the site and its archive from the list. The passwords themselves don't change, you can add the site again any time.") },
            confirmButton = {
                TextButton(onClick = {
                    confirmRemove = false
                    saveChange { session.remove(current); onBack() }
                }) { Text("Remove") }
            },
            dismissButton = { TextButton(onClick = { confirmRemove = false }) { Text("Cancel") } },
        )
    }
}

@Composable
private fun PasswordCard(session: Session, r: Rec, highlight: Boolean, onCopy: (String) -> Unit, onDelete: (() -> Unit)? = null) {
    var pw by remember(r) { mutableStateOf<String?>(null) }
    var revealed by remember(r) { mutableStateOf(false) }
    val timeout = session.prefs.revealSeconds
    LaunchedEffect(r, revealed, timeout) {
        if (revealed && timeout > 0) {
            kotlinx.coroutines.delay(timeout * 1000L)
            revealed = false
        }
    }
    LaunchedEffect(r) { pw = withContext(Dispatchers.Default) { session.password(r) } }

    val border = if (highlight) Modifier.border(1.5.dp, BrandBrush, MaterialTheme.shapes.large) else Modifier
    GlassCard(border, alpha = if (highlight) .85f else .55f) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Tag("v${r.version}", if (highlight) MaterialTheme.colorScheme.secondaryContainer else MaterialTheme.colorScheme.surfaceVariant)
            Spacer(Modifier.width(8.dp))
            Text(
                modeLabel(r.mode) + " · " + if (r.current) "since ${r.since}" else "${r.since} → ${r.until}",
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        Spacer(Modifier.height(12.dp))
        AnimatedContent(
            targetState = if (pw == null) 0 else if (revealed) 2 else 1,
            transitionSpec = { fadeIn(tween(250)) togetherWith fadeOut(tween(150)) },
            label = "pw",
        ) { state ->
            when (state) {
                0 -> LinearProgressIndicator(Modifier.fillMaxWidth().padding(vertical = 12.dp))
                2 -> Text(pw.orEmpty(), fontFamily = FontFamily.Monospace, fontSize = if (highlight) 19.sp else 16.sp, lineHeight = 26.sp)
                else -> Text("•".repeat(16), fontFamily = FontFamily.Monospace, fontSize = if (highlight) 19.sp else 16.sp, letterSpacing = 2.sp)
            }
        }
        Spacer(Modifier.height(12.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            FilledTonalIconButton(enabled = pw != null, onClick = { revealed = !revealed }) {
                Icon(if (revealed) Icons.Rounded.VisibilityOff else Icons.Rounded.Visibility, if (revealed) "Hide" else "Show")
            }
            if (highlight) {
                Button(enabled = pw != null, onClick = { onCopy(pw!!) }, modifier = Modifier.weight(1f)) {
                    Icon(Icons.Rounded.ContentCopy, null, Modifier.size(18.dp))
                    Spacer(Modifier.width(8.dp))
                    Text("Copy password")
                }
            } else {
                FilledTonalIconButton(enabled = pw != null, onClick = { onCopy(pw!!) }) { Icon(Icons.Rounded.ContentCopy, "Copy") }
                Spacer(Modifier.weight(1f))
                if (onDelete != null) IconButton(onClick = onDelete) { Icon(Icons.Rounded.DeleteOutline, "Delete this version") }
            }
        }
        if (highlight) LeakCheck(r, pw)
    }
}

/** Asks Pwned Passwords about this exact password, only when tapped. */
@Composable
private fun LeakCheck(r: Rec, password: String?) {
    val scope = rememberCoroutineScope()
    var busy by remember(r) { mutableStateOf(false) }
    var leaks by remember(r) { mutableStateOf<Int?>(null) }
    var failed by remember(r) { mutableStateOf(false) }
    val colors = MaterialTheme.colorScheme
    TextButton(enabled = password != null && !busy, onClick = {
        busy = true
        failed = false
        scope.launch {
            try {
                leaks = withContext(Dispatchers.IO) { BreachFeed.timesLeaked(password!!) }
            } catch (e: java.io.IOException) {
                failed = true
            } finally {
                busy = false
            }
        }
    }) { Text(if (busy) "Checking…" else "Check if this password leaked") }
    val count = leaks
    when {
        failed -> Text("Could not reach Pwned Passwords. Nothing was checked.", color = colors.error)
        count == null -> Text("Sends only the first 5 characters of the password's SHA-1 hash.",
            style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant)
        count == 0 -> Text("Not found in known leaks.", color = colors.primary)
        else -> Text("This password is in known leaks. Change it on the site now.", color = colors.error)
    }
}

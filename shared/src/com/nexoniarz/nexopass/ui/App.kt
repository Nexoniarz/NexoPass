package com.nexoniarz.nexopass.ui

import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.nexoniarz.nexopass.app.*
import com.nexoniarz.nexopass.core.Rec

@Composable
fun App(app: AppState) {
    LocalPlatform.current.AutoLock(app)
    Box(Modifier.fillMaxSize(), contentAlignment = Alignment.TopCenter) {
        if (!app.appUnlocked || app.needsAppSetup) {
            Box(Modifier.widthIn(max = 520.dp).fillMaxHeight()) {
                if (!app.appUnlocked) LockScreen(app) else AppUnlockSetupScreen(app)
            }
        } else {
            UnlockedApp(app)
        }
        app.restored?.let { name ->
            AlertDialog(
                onDismissRequest = { app.restored = null },
                title = { Text("Site list restored") },
                text = { Text("The site list of '$name' was damaged, so NexoPass went back to the previous copy. Your last change may be missing. The damaged file was kept.") },
                confirmButton = { TextButton(onClick = { app.restored = null }) { Text("OK") } },
            )
        }
    }
}

@Composable
private fun UnlockedApp(app: AppState) {
    val session = app.session
    var screen by remember(session) { mutableStateOf<Screen>(Screen.List) }
    val back = { screen = Screen.List }
    LaunchedEffect(app) { app.refreshBreaches() }
    LocalPlatform.current.BackHandler(screen != Screen.List, back)
    if (screen == Screen.NewAccount || app.needsMaster != null || session == null) {
        Box(Modifier.widthIn(max = 580.dp).fillMaxHeight()) {
            if (screen == Screen.NewAccount) NewAccountScreen(app, back, back)
            else AccountMasterScreen(app, app.needsMaster ?: app.current) { screen = Screen.NewAccount }
        }
        return
    }

    key(session) {
        var query by remember { mutableStateOf("") }
        var filter by remember { mutableStateOf(SiteFilter.All) }
        val listState = rememberLazyListState()
        val open: (Rec) -> Unit = { screen = Screen.Detail(it.site, it.user) }
        val add = { screen = Screen.Add }
        val settings = { screen = Screen.Settings }
        val active = screen
        val current = remember(session.records) { session.current }
        val alerts by remember(current) { derivedStateOf { current.filter { session.alerts(it).isNotEmpty() }.toSet() } }
        val search = remember { FocusRequester() }
        var focusSearch by remember { mutableStateOf(false) }
        LaunchedEffect(query, filter, session.prefs.siteOrder) { listState.scrollToItem(0) }
        BoxWithConstraints(Modifier.widthIn(max = 1320.dp).fillMaxSize()) {
            val wide = maxWidth >= 900.dp && session.prefs.splitView
            val listWidth = (maxWidth * .38f).coerceIn(364.dp, 460.dp)
            LocalPlatform.current.VaultShortcuts(onSearch = {
                if (!wide) screen = Screen.List
                focusSearch = true
            }, onAdd = add)
            if (focusSearch && (wide || active == Screen.List)) {
                LaunchedEffect(Unit) {
                    search.requestFocus()
                    focusSearch = false
                }
            }
            Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.Center) {
                if (wide || active == Screen.List) {
                    val width = if (wide) Modifier.width(listWidth)
                        else Modifier.widthIn(max = 660.dp).fillMaxWidth()
                    Surface(width.fillMaxHeight(), color = if (wide) MaterialTheme.colorScheme.surface.copy(alpha = .92f)
                        else androidx.compose.ui.graphics.Color.Transparent) {
                        ListScreen(app, session, current, alerts, query, { query = it }, filter, { filter = it },
                            listState, search, active, open, add, settings) { screen = Screen.NewAccount }
                    }
                }
                if (wide) VerticalDivider()
                if (wide || active != Screen.List) {
                    Box(Modifier.weight(1f).fillMaxHeight(), contentAlignment = Alignment.TopCenter) {
                        Box(Modifier.widthIn(max = 760.dp).fillMaxHeight()) {
                            when (active) {
                                Screen.List -> Overview(session, current, alerts, open, add)
                                Screen.Add -> AddScreen(session, back, open)
                                Screen.Settings -> SettingsScreen(app, session, back)
                                Screen.NewAccount -> Unit
                                is Screen.Detail -> key(active) { DetailScreen(session, active.site, active.user, back) }
                            }
                        }
                    }
                }
            }
        }
    }
}

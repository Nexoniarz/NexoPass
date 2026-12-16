package com.nexoniarz.nexopass.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalUriHandler
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.unit.dp
import com.nexoniarz.nexopass.app.Session
import com.nexoniarz.nexopass.core.Rec
import com.nexoniarz.nexopass.core.SiteOptions

@Composable
fun BreachSource(session: Session) {
    val handler = LocalUriHandler.current
    var unavailable by remember { mutableStateOf(false) }
    Text(
        if (unavailable) "https://haveibeenpwned.com/" else "Have I Been Pwned · offline · ${session.breaches.updated}",
        modifier = Modifier.clickable {
            runCatching { handler.openUri("https://haveibeenpwned.com/") }.onFailure { unavailable = true }
        }.padding(vertical = 6.dp),
        style = MaterialTheme.typography.bodySmall, textDecoration = TextDecoration.Underline,
        color = MaterialTheme.colorScheme.primary,
    )
}

@Composable
fun BreachNotices(session: Session, r: Rec, change: (String) -> Unit) {
    val reports = session.breaches.reports(r.site)
    if (!session.prefs.breachAlerts || reports.isEmpty()) return
    val pending = session.alerts(r)
    var expanded by remember(r) { mutableStateOf(false) }
    GlassCard(padding = 16.dp) {
        Text(if (pending.isEmpty()) "Site breach history" else "Possible password exposure",
            style = MaterialTheme.typography.titleMedium,
            color = if (pending.isEmpty()) MaterialTheme.colorScheme.onSurface else MaterialTheme.colorScheme.error)
        if (pending.isNotEmpty() || expanded) {
            Text("Only the site name matched. This does not confirm your login or password was exposed.",
                style = MaterialTheme.typography.bodySmall)
            for (report in if (expanded) reports else pending) {
                val dismissed = session.dismissed(r, report)
                Spacer(Modifier.height(8.dp))
                Text("${report.domain} · ${report.date}", style = MaterialTheme.typography.titleSmall)
                if (report.needsReview(r)) {
                    Text("Passwords were listed in this report. If this was your site, review your account and change its password there.")
                    TextButton(onClick = { change(SiteOptions.dismissal(r, report)) }) {
                        Text(if (dismissed) "Restore alert" else "Dismiss this match")
                    }
                } else {
                    Text("Reported incident predates this saved version.", style = MaterialTheme.typography.bodySmall)
                }
            }
        }
        if (reports.size > pending.size || expanded) {
            TextButton(onClick = { expanded = !expanded }) {
                Text(if (expanded) "Show less" else "View older or dismissed reports")
            }
        }
        BreachSource(session)
    }
}

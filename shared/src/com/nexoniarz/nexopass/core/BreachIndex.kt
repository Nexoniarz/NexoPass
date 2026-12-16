package com.nexoniarz.nexopass.core

import java.time.LocalDate

/** Records only store a short site name, so a domain match is always tentative. */
data class BreachReport(val domain: String, val date: LocalDate) {
    fun needsReview(record: Rec): Boolean {
        val since = runCatching { LocalDate.parse(record.since) }.getOrNull()
        return since == null || !date.isBefore(since)
    }
}

class BreachIndex(text: String) {
    val updated: LocalDate = LocalDate.parse(text.lineSequence().first())
    private val bySite = text.lineSequence().drop(1).filter { it.isNotBlank() }.mapNotNull { line ->
        val domain = line.substringBefore('\t')
        val site = NexoPass.normalizeSite(domain) ?: return@mapNotNull null
        // Avoid generic labels from country suffixes outside the script's suffix list.
        if (site in setOf("com", "co", "org", "edu", "net", "gov", "ac")) return@mapNotNull null
        site to BreachReport(domain, LocalDate.parse(line.substringAfter('\t')))
    }.groupBy({ it.first }, { it.second }).mapValues { (_, rows) -> rows.sortedByDescending { it.date } }

    fun reports(site: String): List<BreachReport> = bySite[site].orEmpty()
}

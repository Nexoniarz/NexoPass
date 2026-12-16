package com.nexoniarz.nexopass

import com.nexoniarz.nexopass.core.*
import java.io.IOException
import java.time.LocalDate
import kotlin.test.*

class SiteOptionsTest {
    private val r = Rec("example", "alice@example.test", 1, "words", "2026-03-01")
    private val index = BreachIndex("2026-12-01\nexample.com\t2026-03-01\nexample.org\t2025-01-02\n")
    private val report = index.reports("example").first()

    @Test fun matchesNamesAndConsidersVersionDates() {
        assertEquals("example.com", report.domain)
        assertEquals(2, index.reports("example").size)
        assertTrue(report.needsReview(r))
        assertFalse(report.needsReview(r.copy(since = "2026-03-02")))
        assertTrue(report.needsReview(r.copy(since = "unknown")))
        assertTrue(index.reports("examples").isEmpty())
    }

    @Test fun bundledDataLoads() {
        val text = javaClass.getResourceAsStream("/breaches.tsv")!!.bufferedReader().use { it.readText() }
        val catalog = BreachIndex(text)
        assertTrue(catalog.reports("adobe").any { it.domain == "adobe.com" })
    }

    @Test fun choicesStayLocalAndReportSpecific() {
        val dir = kotlin.io.path.createTempDirectory("site-options").toFile()
        try {
            val file = dir.resolve("options")
            val key = ByteArray(32) { it.toByte() }
            val options = SiteOptions(file, key)
            assertTrue(options.read().isEmpty())
            val ids = setOf(SiteOptions.favorite(r), SiteOptions.dismissal(r, report))
            options.write(ids)
            val read = SiteOptions(file, key).read()
            assertEquals(ids, read)
            assertTrue(ids.none { it in file.readBytes().decodeToString() })
            assertFailsWith<IOException> { SiteOptions(file, ByteArray(32)).read() }
            assertFalse(SiteOptions.dismissal(r.copy(user = "bob"), report) in read)
            assertFalse(SiteOptions.dismissal(r, report.copy(domain = "example.org")) in read)
            assertFalse(SiteOptions.dismissal(r, report.copy(date = LocalDate.parse("2026-04-02"))) in read)
            assertFalse(SiteOptions.dismissal(r.copy(version = 2), report) in read)
            assertTrue(SiteOptions.favorite(r.copy(version = 2)) in read)
            options.write(read - SiteOptions.dismissal(r, report))
            assertEquals(setOf(SiteOptions.favorite(r)), options.read())
        } finally {
            dir.deleteRecursively()
        }
    }
}

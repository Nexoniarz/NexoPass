package com.nexoniarz.nexopass

import com.nexoniarz.nexopass.core.BreachFeed
import com.nexoniarz.nexopass.core.BreachIndex
import java.io.IOException
import java.time.LocalDate
import kotlin.test.*

/** Fixed answers only: the tests don't depend on the network. */
class BreachFeedTest {
    private val today = LocalDate.parse("2026-12-28")
    private fun report(domain: String, date: String, extra: String = "", verified: Boolean = true, data: String = "Passwords") =
        """{"Domain":"$domain","BreachDate":"$date","IsVerified":$verified,"DataClasses":["Email addresses","$data"]$extra}"""

    @Test fun keepsTheLatestVerifiedPasswordBreach() {
        val json = listOf(
            report("Example.com", "2025-01-02"),
            report("example.com", "2026-03-04"),
            report("spam.com", "2026-01-01", ""","IsSpamList":true"""),
            report("unverified.com", "2026-01-01", verified = false),
            report("mails.com", "2026-01-01", data = "Names"),
            report("", "2026-01-01"),
        ).joinToString(",", "[", "]")
        val text = BreachFeed.index(json, today, minDomains = 1)
        assertEquals("2026-12-28\nexample.com\t2026-03-04\n", text)
        assertEquals(LocalDate.parse("2026-03-04"), BreachIndex(text).reports("example").single().date)
    }

    @Test fun refusesAnythingThatIsNotTheCatalogue() {
        for (bad in listOf("", "<html>", "{}", "[1]", "[${report("a.com", "soon")}]")) {
            assertFailsWith<IOException>(bad) { BreachFeed.index(bad, today, minDomains = 0) }
        }
        assertFailsWith<IOException>("a short list hides alerts") { BreachFeed.index("[${report("a.com", "2026-01-01")}]", today) }
    }

    @Test fun countsOnlyTheExactPassword() {
        val answer = "0018A45C4D1DEF81644B54AB7F969B88D65:12\r\n00D4F6E8FA6EECAD2A3AA415EEC418D38EC:0\r\n"
        assertEquals(12, BreachFeed.count(answer, "0018A45C4D1DEF81644B54AB7F969B88D65"))
        assertEquals(0, BreachFeed.count(answer, "00D4F6E8FA6EECAD2A3AA415EEC418D38EC"))
        assertEquals(0, BreachFeed.count(answer, "FFFF"))
        assertFailsWith<IOException>("an error page is not 'no leaks'") { BreachFeed.count("<html>", "FFFF") }
        assertFailsWith<IOException> { BreachFeed.count("", "FFFF") }
    }
}

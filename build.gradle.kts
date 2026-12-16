plugins {
    id("com.android.application") version "8.7.3" apply false
    id("org.jetbrains.kotlin.android") version "2.0.21" apply false
    id("org.jetbrains.kotlin.jvm") version "2.0.21" apply false
    id("org.jetbrains.kotlin.plugin.compose") version "2.0.21" apply false
    id("org.jetbrains.compose") version "1.7.3" apply false
}

val appVersion = file("shared/resources/nexopass-version.txt").readText().trim()
require(appVersion.matches(Regex("""[0-9]{2}\.(0[1-9]|1[0-2])\.(0[1-9]|[1-9][0-9])(\.(0[1-9]|[1-9][0-9]))?""")))
require((findProperty("appVersion") ?: appVersion) == appVersion) {
    "Release tag must match nexopass-version.txt ($appVersion)"
}
val parts = appVersion.split(".").map { it.toInt() }
// MSI compares three numeric fields. Reserve two digits for patches.
val buildNumber = parts[2] * 100 + parts.getOrElse(3) { 0 }
extra["appVersion"] = appVersion
extra["installerVersion"] = "${parts[0]}.${parts[1]}.$buildNumber"
extra["androidVersionCode"] = parts[0] * 1000000 + parts[1] * 10000 + buildNumber

<p align="center"><img src="desktop/icons/nexopass.png" width="96" alt=""></p>

# NexoPass

NexoPass is a password generator that works offline for Android, Linux and Windows, made by **Nexoniarz**. On Linux you can also use it from the terminal with `nexopass`.

## How it works

Say you have two GitHub accounts. Add GitHub twice, once for each login. Choose a passphrase or a string of characters for each one. NexoPass uses your master password, site, login, version and format to generate the same password whenever you need it.

When you change a password, rotate the entry in NexoPass and set the new password on the website. You can still find the previous version in the archive.

Each NexoPass account has its own master password and encrypted site list. One app unlock opens all your accounts on that device. Keep your masters somewhere safe. If you run out of unlock attempts, you’ll need them to regain access.

## Finding a login

Search by site, login or a pasted URL. Use the star in a site's details to put it in **Favorites**. On a wide screen, the list stays on the left while you work on the right. You can turn off two panes, mask login names, sort by date or fit more rows on screen in Settings.

On a PC, **Ctrl+F** focuses search, **Ctrl+N** adds a site, **Ctrl+L** locks the vault and **Esc** goes back. Revealed passwords hide after 15 seconds by default. You can adjust that timer separately from clipboard clearing.

## What an alert means

Once a day NexoPass downloads the public list of breaches from [Have I Been Pwned](https://haveibeenpwned.com/) and compares it with your sites on your device. Your site names and logins are never sent. You can turn the download off in Settings; a list that comes with the app is used then.

**Check if this password leaked** in a site's details asks [Pwned Passwords](https://haveibeenpwned.com/Passwords) about that exact password. Only the first 5 characters of its SHA-1 hash are sent, and only when you tap it.

An alert means the reported breach date is on or after the date of your saved version, or the version date is unknown. Different domains can share a short name. Check the domain in the alert before acting. This cannot tell whether your specific password leaked, and an empty list doesn't guarantee that a site is safe.

Choose **Dismiss this match** to hide a false positive for that login and version. Open **View older or dismissed reports** to restore it. A later incident can still appear. Older incidents are available in the site's history.

Maintainers can refresh the list that comes with the app by saving the [public catalogue](https://haveibeenpwned.com/api/v3/breaches) and running `python3 tools/update-breaches.py breaches.json`. The [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) data is filtered to the latest eligible incident per domain.

## Updating or moving devices

Install the update over your current copy. On Android, use a newer APK signed with the same key. If Android rejects the update, keep the installed app and export your data before troubleshooting. Uninstalling or clearing app data can erase your local copy.

Before updating, export each account separately. To move to another device, create an account with the same master and import its encrypted file. The export includes site details and version history. App settings, favorites, dismissed alerts and device unlock methods stay on the original device. Favorites and dismissals are encrypted separately in each account folder.

## Download

Grab the files from [Releases](../../releases):

| | File |
|---|---|
| Android 8.0+ | `NexoPass-<version>-android.apk` |
| Windows | `NexoPass-<version>.msi` (installer) or `...-windows-portable.zip` |
| Debian/Ubuntu | `nexopass-gui_<version>_amd64.deb` |
| Fedora/openSUSE | `nexopass-gui-<version>.x86_64.rpm` |
| NixOS | see [nexoniarz-config-nixos](https://github.com/Nexoniarz/nexoniarz-config-nixos) |

The PC versions bring their own Java runtime: nothing else to install.

## The PC app and the `nexopass` command

On Linux the window and the command use the same files, so accounts, site lists and the app password are shared:

```
~/.local/share/nexopass/accounts/<name>/vault.gpg   site list
~/.local/share/nexopass/keyring.gpg + keyring.meta  app password
~/.config/nexopass/config                           settings
```

On Windows the same layout lives in `%APPDATA%\NexoPass`.

## Project layout

```
shared/     code both apps compile
  src/.../core/   passwords, vault, export (no UI)
  src/.../app/    app state and the platform interface
  src/.../ui/     Compose UI: every screen
  resources/      word list, breach index, version and license
android/    Android app: Keystore unlock, biometrics, file pickers
desktop/    Linux/Windows app (Compose Multiplatform): script-compatible storage
```

## Build

```
./gradlew :android:assembleRelease          # APK
./gradlew :desktop:run                      # run the PC app
./gradlew :desktop:packageDeb               # or packageRpm, packageMsi (on Windows)
./gradlew :desktop:test                     # passwords must match the script
```

## Releases

Set the version in [nexopass-version.txt](shared/resources/nexopass-version.txt). Use two digits each for the year, month and release number. For example, `26.12.01` is a regular release. Its first two patches are `26.12.01.01` and `26.12.01.02`.

Push a matching tag such as `v26.12.01` to publish through GitHub Actions. The workflow tests the desktop app on Linux and Windows, opens the packaged Windows app and requires the Android signing key for releases. Native installers use three numeric fields internally, so `26.12.01.02` becomes `26.12.102` in the package manager.

## Compatibility

`shared/src/.../core/Core.kt` must stay byte-for-byte compatible with the script: same Argon2id parameters, salts, word list (EFF Large Wordlist, checked by SHA-256), site-name rules and password layout. `CompatibilityTest` holds values produced by the script; changing any of them changes every password.

## License

Apache License 2.0, see [LICENSE](LICENSE) and [NOTICE](NOTICE).

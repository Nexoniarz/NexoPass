<p align="center"><img src="desktop/icons/nexopass.png" width="96" alt=""></p>

# NexoPass

NexoPass is a password generator for Android, Linux and Windows, made by **Nexoniarz**. It works offline and uses the network only to check for breaches. On Linux you can also use it from the terminal with `nexopass`.

## How it works

Say you have two GitHub accounts. Add GitHub twice, once for each login. Choose a passphrase or a string of characters for each one. NexoPass uses your master password, site, login, version and format to generate the same password whenever you need it.

When you change a password, rotate the entry in NexoPass and set the new password on the website. You can still find the previous version in the archive.

Each NexoPass account has its own master password and encrypted site list. One app unlock opens all your accounts on that device. Keep your masters somewhere safe. If you run out of unlock attempts, you’ll need them to regain access.

## The app password and the TPM

On a PC you unlock NexoPass with an app password. If the computer has a TPM 2.0 chip, the saved masters are also locked to that chip, so copied files can't be opened anywhere else. The app shows on its first page whether the TPM is on. On Linux your user needs access to `/dev/tpmrm0`, usually through the group `tss`; without it, only the app password protects the masters.

**WRITE YOUR MASTERS DOWN ON PAPER. IF THE TPM IS CLEARED OR THE MAINBOARD IS REPLACED, THE APP CAN'T OPEN THE SAVED MASTERS ANYMORE. THE ONLY WAY BACK IS TO TYPE THE MASTER AGAIN.**

A BIOS update doesn't lock you out: the key isn't bound to PCRs, the TPM's record of the BIOS and the boot.

## Finding a login

Search by site, login or a pasted URL. Use the star in a site's details to put it in **Favorites**. On a wide screen, the list stays on the left while you work on the right. You can turn off two panes, mask login names, sort by date or fit more rows on screen in Settings.

On a PC, **Ctrl+F** focuses search, **Ctrl+N** adds a site, **Ctrl+L** locks the vault and **Esc** goes back. Revealed passwords hide after 15 seconds by default. You can adjust that timer separately from clipboard clearing.

## What an alert means

Once a day NexoPass downloads the public list of breaches from [Have I Been Pwned](https://haveibeenpwned.com/) and compares it with your sites on your device. Your site names and logins are never sent. You can turn the download off in Settings; a list that comes with the app is used then.

**Check if this password leaked** in a site's details asks [Pwned Passwords](https://haveibeenpwned.com/Passwords) about that exact password. Only the first 5 of the 40 characters of its SHA-1 hash are sent, only when you ask for it, and the comparison happens on your device. Masters are never checked. NexoPass passwords are random and different for each site, so a hit practically means that this site leaked it: make a new version. No hit is no proof that it never leaked, and without a connection the app says that nothing was checked.

An alert means the reported breach date is on or after the date of your saved version, or the version date is unknown. Different domains can share a short name. Check the domain in the alert before acting. The alert alone cannot tell whether your specific password leaked, and an empty list doesn't guarantee that a site is safe.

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

The PC files up to 26.12.02 are the older Java version of the app. The current one is built from source for now, see [Build](#build).

## The PC app and the `nexopass` command

On Linux the window and the command use the same files, so accounts, site lists and settings are shared. The app password is the window's own; the command asks for the master:

```
~/.local/share/nexopass/accounts/<name>/vault.gpg   site list
~/.local/share/nexopass/keyring.nxk                 masters, locked with the app password (and TPM)
~/.config/nexopass/config                           settings
```

On Windows the same layout lives in `%APPDATA%\NexoPass`.

## Project layout

```
src/        the PC app: C++, window made with NTK
  core/       passwords, vaults, app password, breaches
  platform/   TPM 2.0, HTTPS
  app/        what is unlocked, and the window
tests/      tests of the PC app
po/         translations
android/    the Android app (Kotlin)
shared/     its core and screens, and the word list, breach list and version for all
desktop/    the older Java PC app, for Windows until the new one is ready there
```

## Build

```
cmake -B build -G Ninja -DCMAKE_PREFIX_PATH="path/to/botan;path/to/ntk"
cmake --build build                         # build/nexopass-gui
ctest --test-dir build -j8                  # passwords must match the script
```

You need a C++20 compiler, CMake, gettext, zlib, Botan 3, libcurl and a current [NTK](https://github.com/Nexoniarz/novatoolkit). `-DNEXOPASS_GUI=OFF` leaves out the window and NTK, `-DNEXOPASS_SANITIZE=ON` adds AddressSanitizer and UBSan. The TPM tests use `swtpm`, never the computer's own chip.

```
./gradlew :android:assembleRelease          # APK
./gradlew :desktop:packageMsi               # the older PC app, on Windows
./gradlew :desktop:test
```

## Releases

Set the version in [nexopass-version.txt](shared/resources/nexopass-version.txt). Use two digits each for the year, month and release number. For example, `26.12.01` is a regular release. Its first two patches are `26.12.01.01` and `26.12.01.02`.

Push a matching tag such as `v26.12.01` to publish through GitHub Actions. The workflow tests the desktop app on Linux and Windows, opens the packaged Windows app and requires the Android signing key for releases. Native installers use three numeric fields internally, so `26.12.01.02` becomes `26.12.102` in the package manager.

## Compatibility

`src/core/passwords.cc` and `shared/src/.../core/Core.kt` must stay byte-for-byte compatible with the script: same Argon2id parameters, salts, word list (EFF Large Wordlist, checked by SHA-256), site-name rules and password layout. `tests/test_core.cc` and `CompatibilityTest` hold values produced by the script; changing any of them changes every password.

## License

Apache License 2.0, see [LICENSE](LICENSE) and [NOTICE](NOTICE).

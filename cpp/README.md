# NexoPass in C++

The same passwords, vaults and exports as the Kotlin app and the script, with a
window made with [NTK](https://github.com/Nexoniarz/novatoolkit). The Kotlin app
stays until this one covers Android, too.

    cmake -S cpp -B build -G Ninja -DCMAKE_PREFIX_PATH="path/to/botan;path/to/ntk"
    cmake --build build
    ctest --test-dir build

Needs a C++20 compiler, CMake, gettext, zlib, Botan 3, a current NTK, and libcurl
(not on Windows). `-DNEXOPASS_GUI=OFF` builds only the core and its tests, without
NTK. `-DNEXOPASS_SANITIZE=ON` adds AddressSanitizer and UBSan. The TPM tests need
`swtpm`; they never touch the computer's own TPM.

- `src/core`: passwords, vaults, the app password, breaches
- `src/platform`: TPM 2.0 and HTTPS
- `src/app`: what is unlocked (`state`), and the window
- `po`: translations; `third_party`: nlohmann/json (MIT)

On Linux, the TPM is used if you may open `/dev/tpmrm0`: usually the group `tss`.
Without that, the app password alone protects the masters.

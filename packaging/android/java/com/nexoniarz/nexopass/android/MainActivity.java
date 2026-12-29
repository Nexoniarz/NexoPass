// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
package com.nexoniarz.nexopass.android;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.hardware.biometrics.BiometricManager;
import android.hardware.biometrics.BiometricPrompt;
import android.os.Build;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;
import android.os.PersistableBundle;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyInfo;
import android.security.keystore.KeyPermanentlyInvalidatedException;
import android.security.keystore.KeyProperties;
import android.view.WindowManager;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.security.ProviderException;
import java.security.UnrecoverableKeyException;
import java.util.Arrays;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.SecretKeyFactory;
import javax.crypto.spec.GCMParameterSpec;
import javax.net.ssl.HttpsURLConnection;
import org.novatoolkit.ntk.NtkActivity;

/**
 * What only Java can do on Android: the key store, the clipboard, HTTPS. The
 * app itself is C++ and calls the static methods (src/platform/android.cc).
 * The class keeps its name from the Kotlin app: icons on home screens point to it.
 */
public class MainActivity extends NtkActivity {
  private static final String STORE = "AndroidKeyStore", GCM = "AES/GCM/NoPadding";
  private static final String KEY = "nexopass.app", TOUCH_KEY = "nexopass.touch";
  /** The key of the Kotlin app, only to open its unlock one last time. */
  private static final String OLD_KEY = "nexopass.quick", OLD_BIOMETRIC_KEY = "nexopass.bio";
  private static final int IV = 12, TAG_BITS = 128;
  private static final int TIMEOUT_MS = 15_000, MAX_BYTES = 16 << 20;
  private static final Handler main = new Handler(Looper.getMainLooper());
  private static final Runnable clear = MainActivity::clearSecret;
  private static Context app;
  /** How often the app came to the front, and whether it is there now. */
  private static volatile int fronts;
  private static volatile boolean inFront;

  @Override protected void onCreate(Bundle state) {
    app = getApplicationContext();
    // No screenshots and no preview among the recent apps. Debug builds allow them, to check the pages.
    if ((getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) == 0)
      getWindow().setFlags(WindowManager.LayoutParams.FLAG_SECURE, WindowManager.LayoutParams.FLAG_SECURE);
    // Other apps can't draw over this one, to catch taps or fake a password field.
    if (Build.VERSION.SDK_INT >= 31) getWindow().setHideOverlayWindows(true);
    super.onCreate(state);
  }

  @Override protected void onResume() {
    super.onResume();
    fronts++;  // only this thread writes it
    inFront = true;
  }

  @Override protected void onPause() {
    inFront = false;
    super.onPause();
  }

  static int front() { return inFront ? fronts : 0; }

  // ------------------------------------------------------------------ key store

  private static KeyStore store() throws GeneralSecurityException, IOException {
    KeyStore s = KeyStore.getInstance(STORE);
    s.load(null);
    return s;
  }

  private static SecretKey newKey(String alias, boolean strongBox) throws GeneralSecurityException {
    KeyGenParameterSpec.Builder b = new KeyGenParameterSpec.Builder(alias, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
        .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setKeySize(256);
    if (strongBox && Build.VERSION.SDK_INT >= 28) b.setIsStrongBoxBacked(true);
    if (alias.equals(TOUCH_KEY)) {
      // One finger, one use. A finger added later destroys the key.
      b.setUserAuthenticationRequired(true).setInvalidatedByBiometricEnrollment(true);
      if (Build.VERSION.SDK_INT >= 30) b.setUserAuthenticationParameters(0, KeyProperties.AUTH_BIOMETRIC_STRONG);
    }
    KeyGenerator g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, STORE);
    g.init(b.build());
    return g.generateKey();
  }

  /** In a separate security chip, where there is one. */
  private static SecretKey newKey(String alias) throws GeneralSecurityException {
    try {
      return newKey(alias, true);
    } catch (ProviderException e) {
      return newKey(alias, false);
    }
  }

  /** The IV, then the encrypted data. */
  private static byte[] encrypt(Cipher c, byte[] secret) throws GeneralSecurityException {
    byte[] iv = c.getIV(), data = c.doFinal(secret);
    byte[] out = Arrays.copyOf(iv, iv.length + data.length);
    System.arraycopy(data, 0, out, iv.length, data.length);
    return out;
  }

  /** Encrypts with a key that never leaves the phone's hardware. Null when the key store fails. */
  static byte[] seal(byte[] secret) {
    try {
      SecretKey key = (SecretKey) store().getKey(KEY, null);
      if (key == null) key = newKey(KEY);
      Cipher c = Cipher.getInstance(GCM);
      c.init(Cipher.ENCRYPT_MODE, key);
      return encrypt(c, secret);
    } catch (GeneralSecurityException | IOException | ProviderException e) {
      return null;
    }
  }

  private static byte[] open(String alias, byte[] data) {
    try {
      SecretKey key = (SecretKey) store().getKey(alias, null);
      if (key == null || data.length <= IV) return null;  // never a new key here: it couldn't open this
      Cipher c = Cipher.getInstance(GCM);
      c.init(Cipher.DECRYPT_MODE, key, new GCMParameterSpec(TAG_BITS, data, 0, IV));
      return c.doFinal(data, IV, data.length - IV);
    } catch (GeneralSecurityException | IOException | ProviderException e) {
      return null;
    }
  }

  static byte[] unseal(byte[] data) { return open(KEY, data); }

  /** False when the key store is only software, as in an emulator. */
  static boolean inHardware() {
    try {
      SecretKey key = (SecretKey) store().getKey(KEY, null);
      if (key == null) return true;  // not known before the first key
      KeyInfo i = (KeyInfo) SecretKeyFactory.getInstance(key.getAlgorithm(), STORE).getKeySpec(key, KeyInfo.class);
      if (Build.VERSION.SDK_INT >= 31)
        return i.getSecurityLevel() != KeyProperties.SECURITY_LEVEL_SOFTWARE;
      return i.isInsideSecureHardware();
    } catch (GeneralSecurityException | IOException | ProviderException e) {
      return false;
    }
  }

  // ------------------------------------------------------------------ fingerprint

  /** As enum Touch in hardware_key.h. */
  private static final int OK = 0, CANCELLED = 1, UNAVAILABLE = 2, GONE = 3;
  /** The system ends its question long before; this only keeps the app from waiting forever. */
  private static final int TOUCH_MINUTES = 5;

  /** True when a finger is set up and its reader is good enough for keys. Android 8 has no question of its own to show. */
  static boolean hasTouch() {
    if (Build.VERSION.SDK_INT < 28) return false;
    // Android 9 can't tell more: without a finger, making the key fails.
    if (Build.VERSION.SDK_INT < 29) return app.getPackageManager().hasSystemFeature(PackageManager.FEATURE_FINGERPRINT);
    BiometricManager m = app.getSystemService(BiometricManager.class);
    if (m == null) return false;
    int can = Build.VERSION.SDK_INT >= 30 ? m.canAuthenticate(BiometricManager.Authenticators.BIOMETRIC_STRONG) : m.canAuthenticate();
    return can == BiometricManager.BIOMETRIC_SUCCESS;
  }

  static void forgetTouch() {
    try {
      store().deleteEntry(TOUCH_KEY);
    } catch (GeneralSecurityException | IOException | ProviderException e) {
      // Its file is gone already: the key opens nothing.
    }
  }

  private static byte[] answer(int result, byte[] data) {
    byte[] out = new byte[1 + data.length];
    out[0] = (byte) result;
    System.arraycopy(data, 0, out, 1, data.length);
    return out;
  }

  /**
   * Encrypts with a new key, or decrypts, after the user touched the reader. The
   * hardware checks the finger, not this code. Returns the result and the data.
   * Waits for the user: never call it on the main thread.
   */
  static byte[] touch(boolean seal, byte[] data, String title, String cancel) {
    final byte[] none = {};
    try {
      SecretKey key = seal ? newKey(TOUCH_KEY) : (SecretKey) store().getKey(TOUCH_KEY, null);
      if (key == null || (!seal && data.length <= IV)) return answer(GONE, none);
      Cipher c = Cipher.getInstance(GCM);
      if (seal) c.init(Cipher.ENCRYPT_MODE, key);
      else c.init(Cipher.DECRYPT_MODE, key, new GCMParameterSpec(TAG_BITS, data, 0, IV));
      int result = askForTouch(c, title, cancel);
      if (result != OK) return answer(result, none);
      return answer(OK, seal ? encrypt(c, data) : c.doFinal(data, IV, data.length - IV));
    } catch (KeyPermanentlyInvalidatedException | UnrecoverableKeyException e) {
      return answer(GONE, none);
    } catch (GeneralSecurityException | IOException | RuntimeException e) {
      return answer(UNAVAILABLE, none);
    }
  }

  private static int askForTouch(Cipher cipher, String title, String cancel) {
    final CountDownLatch done = new CountDownLatch(1);
    final AtomicInteger result = new AtomicInteger(CANCELLED);
    final CancellationSignal stop = new CancellationSignal();
    main.post(() -> {
      try {
        BiometricPrompt.Builder b = new BiometricPrompt.Builder(app).setTitle(title)
            .setNegativeButton(cancel, app.getMainExecutor(), (dialog, which) -> done.countDown());
        if (Build.VERSION.SDK_INT >= 30) b.setAllowedAuthenticators(BiometricManager.Authenticators.BIOMETRIC_STRONG);
        b.build().authenticate(new BiometricPrompt.CryptoObject(cipher), stop, app.getMainExecutor(), new BiometricPrompt.AuthenticationCallback() {
          @Override public void onAuthenticationSucceeded(BiometricPrompt.AuthenticationResult r) {
            result.set(OK);
            done.countDown();
          }
          @Override public void onAuthenticationError(int code, CharSequence text) {
            boolean ended = code == BiometricPrompt.BIOMETRIC_ERROR_CANCELED || code == BiometricPrompt.BIOMETRIC_ERROR_USER_CANCELED
                || code == BiometricPrompt.BIOMETRIC_ERROR_TIMEOUT;
            result.set(ended ? CANCELLED : UNAVAILABLE);
            done.countDown();
          }
        });
      } catch (RuntimeException e) {
        result.set(UNAVAILABLE);
        done.countDown();
      }
    });
    try {
      if (done.await(TOUCH_MINUTES, TimeUnit.MINUTES)) return result.get();
    } catch (InterruptedException e) {
      Thread.currentThread().interrupt();
    }
    main.post(stop::cancel);
    return CANCELLED;
  }

  // ------------------------------------------------------------------ the Kotlin app's unlock

  static byte[] unsealOld(byte[] data) { return open(OLD_KEY, data); }

  /** pin, password or pattern. */
  static String oldMethod() {
    return app.getSharedPreferences("nexopass", Context.MODE_PRIVATE).getString("quick_method", "none");
  }

  static void forgetOld() {
    try {
      KeyStore s = store();
      for (String a : new String[] {OLD_KEY, OLD_BIOMETRIC_KEY}) if (s.containsAlias(a)) s.deleteEntry(a);
    } catch (GeneralSecurityException | IOException | ProviderException e) {
      // Its file is gone already: the key opens nothing.
    }
  }

  // ------------------------------------------------------------------ clipboard

  /** Copies without a preview or keyboard history, and clears it after some seconds. */
  static void copySecret(String text, int seconds) {
    main.post(() -> {
      ClipData clip = ClipData.newPlainText("NexoPass", text);
      PersistableBundle extras = new PersistableBundle();
      extras.putBoolean("android.content.extra.IS_SENSITIVE", true);
      clip.getDescription().setExtras(extras);
      app.getSystemService(ClipboardManager.class).setPrimaryClip(clip);
      main.removeCallbacks(clear);
      main.postDelayed(clear, seconds * 1000L);
    });
  }

  /** Clears whatever is there: in the background Android doesn't tell what it is. */
  static void clearSecret() {
    main.removeCallbacks(clear);
    ClipboardManager c = app.getSystemService(ClipboardManager.class);
    if (Build.VERSION.SDK_INT >= 28) c.clearPrimaryClip();
    else c.setPrimaryClip(ClipData.newPlainText("", ""));
  }

  // ------------------------------------------------------------------ HTTPS

  /** The answer, or null unless it is 200. No redirects. */
  static byte[] get(String url) {
    HttpsURLConnection c = null;
    try {
      c = (HttpsURLConnection) new URL(url).openConnection();
      c.setInstanceFollowRedirects(false);
      c.setConnectTimeout(TIMEOUT_MS);
      c.setReadTimeout(TIMEOUT_MS);
      c.setRequestProperty("User-Agent", "NexoPass");
      c.setRequestProperty("Add-Padding", "true");  // hides the size of the answer
      if (c.getResponseCode() != 200) return null;
      ByteArrayOutputStream out = new ByteArrayOutputStream();
      byte[] part = new byte[1 << 14];
      try (InputStream in = c.getInputStream()) {
        for (int n; (n = in.read(part)) >= 0; ) {
          out.write(part, 0, n);
          if (out.size() > MAX_BYTES) return null;
        }
      }
      return out.toByteArray();
    } catch (IOException | RuntimeException e) {
      return null;
    } finally {
      if (c != null) c.disconnect();
    }
  }
}

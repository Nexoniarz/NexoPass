// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
package com.nexoniarz.nexopass.android;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PersistableBundle;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyInfo;
import android.security.keystore.KeyProperties;
import android.view.WindowManager;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.security.ProviderException;
import java.util.Arrays;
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
  private static final String KEY = "nexopass.app";
  /** The key of the Kotlin app, only to open its unlock one last time. */
  private static final String OLD_KEY = "nexopass.quick", OLD_BIOMETRIC_KEY = "nexopass.bio";
  private static final int IV = 12, TAG_BITS = 128;
  private static final int TIMEOUT_MS = 15_000, MAX_BYTES = 16 << 20;
  private static final Handler main = new Handler(Looper.getMainLooper());
  private static final Runnable clear = MainActivity::clearSecret;
  private static Context app;

  @Override protected void onCreate(Bundle state) {
    app = getApplicationContext();
    // No screenshots and no preview among the recent apps. Debug builds allow them, to check the pages.
    if ((getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) == 0)
      getWindow().setFlags(WindowManager.LayoutParams.FLAG_SECURE, WindowManager.LayoutParams.FLAG_SECURE);
    // Other apps can't draw over this one, to catch taps or fake a password field.
    if (Build.VERSION.SDK_INT >= 31) getWindow().setHideOverlayWindows(true);
    super.onCreate(state);
  }

  // ------------------------------------------------------------------ key store

  private static KeyStore store() throws GeneralSecurityException, IOException {
    KeyStore s = KeyStore.getInstance(STORE);
    s.load(null);
    return s;
  }

  private static SecretKey newKey(boolean strongBox) throws GeneralSecurityException {
    KeyGenParameterSpec.Builder b = new KeyGenParameterSpec.Builder(KEY, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
        .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setKeySize(256);
    if (strongBox && Build.VERSION.SDK_INT >= 28) b.setIsStrongBoxBacked(true);
    KeyGenerator g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, STORE);
    g.init(b.build());
    return g.generateKey();
  }

  /** Encrypts with a key that never leaves the phone's hardware. Null when the key store fails. */
  static byte[] seal(byte[] secret) {
    try {
      SecretKey key = (SecretKey) store().getKey(KEY, null);
      if (key == null) {
        try {
          key = newKey(true);  // a separate security chip, where there is one
        } catch (ProviderException e) {
          key = newKey(false);
        }
      }
      Cipher c = Cipher.getInstance(GCM);
      c.init(Cipher.ENCRYPT_MODE, key);
      byte[] iv = c.getIV(), data = c.doFinal(secret);
      byte[] out = Arrays.copyOf(iv, iv.length + data.length);
      System.arraycopy(data, 0, out, iv.length, data.length);
      return out;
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

// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Nexoniarz
//
// The phone's key store, clipboard and HTTPS, through MainActivity.java.
#include "platform/android.h"

#include "platform/hardware_key.h"
#include "platform/http.h"

#include <NTK/platform.H>

#include <jni.h>

#include <stdexcept>

namespace nexopass {

namespace {

/// Frees the local references of one call: threads of the app live long.
class Frame {
 public:
  explicit Frame(JNIEnv *e) : e_(e) {
    constexpr jint kReferences = 8;
    if (e_->PushLocalFrame(kReferences) != 0) {
      e_->ExceptionClear();
      throw std::runtime_error("Out of memory");
    }
  }
  ~Frame() { e_->PopLocalFrame(nullptr); }
  Frame(const Frame &) = delete;
  Frame &operator=(const Frame &) = delete;

 private:
  JNIEnv *e_;
};

/// MainActivity. Found once through the activity itself: other threads can't look up an app's classes.
jclass activity_class(JNIEnv *e) {
  static const jclass found = [e] {
    const jobject a = n_android_activity();
    if (!a) throw std::runtime_error("No activity");
    return static_cast<jclass>(e->NewGlobalRef(e->GetObjectClass(a)));
  }();
  return found;
}

/// Calls a static method. An exception in Java becomes one here.
template <class Call>
auto java(const char *name, const char *signature, Call call) {
  JNIEnv *e = n_android_env();
  const Frame frame(e);
  const jclass c = activity_class(e);
  const jmethodID m = e->GetStaticMethodID(c, name, signature);
  const auto check = [&] {
    if (!e->ExceptionCheck()) return;
    e->ExceptionClear();
    throw std::runtime_error(std::string("Android: ") + name + " failed");
  };
  check();
  if constexpr (std::is_void_v<decltype(call(e, c, m))>) {
    call(e, c, m);
    check();
  } else {
    auto r = call(e, c, m);
    check();
    return r;
  }
}

jbyteArray to_java(JNIEnv *e, View data) {
  const jbyteArray a = e->NewByteArray(static_cast<jsize>(data.size()));
  if (a) e->SetByteArrayRegion(a, 0, static_cast<jsize>(data.size()), reinterpret_cast<const jbyte *>(data.data()));  // jbyte is a signed char
  return a;
}

template <class Out>
Out from_java(JNIEnv *e, jobject array) {
  const auto a = static_cast<jbyteArray>(array);
  if (!a || e->ExceptionCheck()) return {};
  Out out(static_cast<std::size_t>(e->GetArrayLength(a)));
  e->GetByteArrayRegion(a, 0, static_cast<jsize>(out.size()), reinterpret_cast<jbyte *>(out.data()));
  return out;
}

template <class Out>
Out crypt(const char *name, View data) {
  Out out = java(name, "([B)[B", [&](JNIEnv *e, jclass c, jmethodID m) { return from_java<Out>(e, e->CallStaticObjectMethod(c, m, to_java(e, data))); });
  if (out.empty()) throw std::runtime_error("The phone's key store failed");
  return out;
}

class KeystoreKey : public HardwareKey {
 public:
  std::uint8_t kind() const override { return kAndroidKeystore; }
  Bytes seal(View secret) override { return crypt<Bytes>("seal", secret); }
  Secret unseal(View blob) override { return crypt<Secret>("unseal", blob); }

  bool has_touch() const override {
    return java("hasTouch", "()Z", [](JNIEnv *e, jclass c, jmethodID m) { return e->CallStaticBooleanMethod(c, m) == JNI_TRUE; });
  }
  TouchAnswer seal_touch(View secret, const TouchPrompt &p) override { return touch(true, secret, p); }
  TouchAnswer unseal_touch(View blob, const TouchPrompt &p) override { return touch(false, blob, p); }
  void forget_touch() override {
    java("forgetTouch", "()V", [](JNIEnv *e, jclass c, jmethodID m) { e->CallStaticVoidMethod(c, m); });
  }

  std::string old_method() const override {
    return java("oldMethod", "()Ljava/lang/String;", [](JNIEnv *e, jclass c, jmethodID m) {
      const auto s = static_cast<jstring>(e->CallStaticObjectMethod(c, m));
      if (!s || e->ExceptionCheck()) return std::string();
      const char *chars = e->GetStringUTFChars(s, nullptr);
      if (!chars) return std::string();
      std::string out = chars;
      e->ReleaseStringUTFChars(s, chars);
      return out;
    });
  }
  Secret unseal_old(View blob) override { return crypt<Secret>("unsealOld", blob); }
  void forget_old() override {
    java("forgetOld", "()V", [](JNIEnv *e, jclass c, jmethodID m) { e->CallStaticVoidMethod(c, m); });
  }
  bool in_hardware() const override {
    return java("inHardware", "()Z", [](JNIEnv *e, jclass c, jmethodID m) { return e->CallStaticBooleanMethod(c, m) == JNI_TRUE; });
  }

 private:
  /// The first byte of Java's answer is the result, the data follows.
  static TouchAnswer touch(bool seal, View data, const TouchPrompt &p) {
    auto out = java("touch", "(Z[BLjava/lang/String;Ljava/lang/String;)[B", [&](JNIEnv *e, jclass c, jmethodID m) {
      return from_java<Secret>(e, e->CallStaticObjectMethod(c, m, static_cast<jboolean>(seal ? JNI_TRUE : JNI_FALSE), to_java(e, data),
                                                            e->NewStringUTF(p.title.c_str()), e->NewStringUTF(p.cancel.c_str())));
    });
    if (out.empty() || out[0] > static_cast<std::uint8_t>(Touch::Gone)) return {};
    const auto result = static_cast<Touch>(out[0]);
    out.erase(out.begin());
    return {result, std::move(out)};
  }
};

}  // namespace

Hardware find_hardware() { return {HardwareState::Ready, std::make_unique<KeystoreKey>()}; }

std::string https_get(const std::string &url) {
  if (!url.starts_with("https://")) throw std::runtime_error("Only HTTPS is allowed");
  const auto answer = java("get", "(Ljava/lang/String;)[B", [&](JNIEnv *e, jclass c, jmethodID m) {
    return from_java<Bytes>(e, e->CallStaticObjectMethod(c, m, e->NewStringUTF(url.c_str())));
  });
  if (answer.empty()) throw std::runtime_error("No answer");
  return text(answer);
}

void android_copy_secret(const std::string &text, int seconds) {
  // Generated passwords are ASCII, so Java's own form of UTF-8 is the same.
  java("copySecret", "(Ljava/lang/String;I)V", [&](JNIEnv *e, jclass c, jmethodID m) { e->CallStaticVoidMethod(c, m, e->NewStringUTF(text.c_str()), seconds); });
}

void android_clear_secret() {
  java("clearSecret", "()V", [](JNIEnv *e, jclass c, jmethodID m) { e->CallStaticVoidMethod(c, m); });
}

int android_front() {
  return java("front", "()I", [](JNIEnv *e, jclass c, jmethodID m) { return static_cast<int>(e->CallStaticIntMethod(c, m)); });
}

void android_to_background() {
  JNIEnv *e = n_android_env();
  const Frame frame(e);
  const jobject activity = n_android_activity();
  if (!activity) return;
  const jmethodID m = e->GetMethodID(activity_class(e), "moveTaskToBack", "(Z)Z");
  if (m) e->CallBooleanMethod(activity, m, JNI_TRUE);
  if (e->ExceptionCheck()) e->ExceptionClear();  // it stays in front then
}

}  // namespace nexopass

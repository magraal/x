#include <jni.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <dlfcn.h>
#include <unistd.h>

#include <cstdio>
#include <string>

#ifndef EGL_OPENGL_ES3_BIT_KHR
#define EGL_OPENGL_ES3_BIT_KHR 0x0040
#endif

namespace {

constexpr const char* kTag = "EnforcerShell";

std::string hexValue(unsigned int value) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "0x%04X", value);
    return std::string(buffer);
}

std::string abiName() {
#if defined(__aarch64__)
    return "arm64-v8a";
#elif defined(__arm__)
    return "armeabi-v7a";
#elif defined(__x86_64__)
    return "x86_64";
#elif defined(__i386__)
    return "x86";
#else
    return "unknown";
#endif
}

std::string glString(GLenum name) {
    const GLubyte* value = glGetString(name);
    if (value == nullptr) {
        return "(null)";
    }
    return std::string(reinterpret_cast<const char*>(value));
}

std::string probeContext(EGLDisplay display, EGLSurface surface, EGLConfig config, int version) {
    const EGLint contextAttributes[] = {
        EGL_CONTEXT_CLIENT_VERSION, version,
        EGL_NONE
    };
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttributes);
    if (context == EGL_NO_CONTEXT) {
        return "GLES " + std::to_string(version) + " context: unavailable (" +
               hexValue(static_cast<unsigned int>(eglGetError())) + ")\n";
    }
    if (!eglMakeCurrent(display, surface, surface, context)) {
        std::string result = "GLES " + std::to_string(version) +
                             " context: created but eglMakeCurrent failed (" +
                             hexValue(static_cast<unsigned int>(eglGetError())) + ")\n";
        eglDestroyContext(display, context);
        return result;
    }

    std::string result = "GLES " + std::to_string(version) + " context: created\n";
    result += "  GL_VENDOR=" + glString(GL_VENDOR) + "\n";
    result += "  GL_RENDERER=" + glString(GL_RENDERER) + "\n";
    result += "  GL_VERSION=" + glString(GL_VERSION) + "\n";
    result += "  GL_SHADING_LANGUAGE_VERSION=" + glString(GL_SHADING_LANGUAGE_VERSION) + "\n";

    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(display, context);
    return result;
}

} // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_dev_enforcer_shell_NativeProbe_abiInfo(JNIEnv* env, jclass) {
    std::string out;
    out += "compileTimeAbi=" + abiName() + "\n";
    out += "ndkApiLevel=" + std::to_string(__ANDROID_API__) + "\n";
    out += "pointerSizeBytes=" + std::to_string(sizeof(void*)) + "\n";
    long pageSize = sysconf(_SC_PAGESIZE);
    out += "pageSizeBytes=" + std::to_string(pageSize > 0 ? pageSize : -1) + "\n";
    out += "pageSizeNote=";
    if (pageSize == 16384) {
        out += "16 KB pages: every loaded shared library must be 16 KB aligned";
    } else {
        out += "page size is not 16 KB";
    }
    out += "\n";
    __android_log_print(ANDROID_LOG_INFO, kTag, "abiInfo: %s", out.c_str());
    return env->NewStringUTF(out.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_dev_enforcer_shell_NativeProbe_rendererProbe(JNIEnv* env, jclass) {
    std::string out;
    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display == EGL_NO_DISPLAY) {
        out = "EGL display: unavailable (eglGetDisplay failed, " +
              hexValue(static_cast<unsigned int>(eglGetError())) + ")\n";
        __android_log_print(ANDROID_LOG_INFO, kTag, "rendererProbe: %s", out.c_str());
        return env->NewStringUTF(out.c_str());
    }

    EGLint major = 0;
    EGLint minor = 0;
    if (!eglInitialize(display, &major, &minor)) {
        out = "EGL display: eglInitialize failed (" +
              hexValue(static_cast<unsigned int>(eglGetError())) + ")\n";
        __android_log_print(ANDROID_LOG_INFO, kTag, "rendererProbe: %s", out.c_str());
        return env->NewStringUTF(out.c_str());
    }
    out += "EGL version=" + std::to_string(major) + "." + std::to_string(minor) + "\n";
    if (!eglBindAPI(EGL_OPENGL_ES_API)) {
        out += "eglBindAPI(EGL_OPENGL_ES_API) returned false\n";
    }

    for (int version = 2; version <= 3; version++) {
        EGLint renderableType = (version == 2) ? EGL_OPENGL_ES2_BIT : EGL_OPENGL_ES3_BIT_KHR;
        const EGLint configAttributes[] = {
            EGL_RENDERABLE_TYPE, renderableType,
            EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
            EGL_RED_SIZE, 8,
            EGL_GREEN_SIZE, 8,
            EGL_BLUE_SIZE, 8,
            EGL_NONE
        };
        EGLConfig config = nullptr;
        EGLint configCount = 0;
        if (!eglChooseConfig(display, configAttributes, &config, 1, &configCount) ||
            configCount < 1 || config == nullptr) {
            out += "GLES " + std::to_string(version) + " config: unavailable (" +
                   hexValue(static_cast<unsigned int>(eglGetError())) + ")\n";
            continue;
        }

        const EGLint pbufferAttributes[] = {
            EGL_WIDTH, 16,
            EGL_HEIGHT, 16,
            EGL_NONE
        };
        EGLSurface surface = eglCreatePbufferSurface(display, config, pbufferAttributes);
        if (surface == EGL_NO_SURFACE) {
            out += "GLES " + std::to_string(version) + " pbuffer: unavailable (" +
                   hexValue(static_cast<unsigned int>(eglGetError())) + ")\n";
            continue;
        }

        out += probeContext(display, surface, config, version);
        eglDestroySurface(display, surface);
    }

    eglTerminate(display);
    __android_log_print(ANDROID_LOG_INFO, kTag, "rendererProbe: %s", out.c_str());
    return env->NewStringUTF(out.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_dev_enforcer_shell_NativeProbe_vulkanProbe(JNIEnv* env, jclass) {
    std::string out;
    void* handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        const char* error = dlerror();
        out = "Vulkan loader: not loadable (" +
              std::string(error == nullptr ? "dlopen failed" : error) + ")\n";
        __android_log_print(ANDROID_LOG_INFO, kTag, "vulkanProbe: %s", out.c_str());
        return env->NewStringUTF(out.c_str());
    }

    using EnumerateVersionFn = int (*)(unsigned int*);
    EnumerateVersionFn enumerate = reinterpret_cast<EnumerateVersionFn>(
        dlsym(handle, "vkEnumerateInstanceVersion")
    );
    if (enumerate == nullptr) {
        out = "Vulkan loader: loadable, vkEnumerateInstanceVersion missing\n";
        dlclose(handle);
        __android_log_print(ANDROID_LOG_INFO, kTag, "vulkanProbe: %s", out.c_str());
        return env->NewStringUTF(out.c_str());
    }

    unsigned int version = 0;
    const int result = enumerate(&version);
    out = "Vulkan loader: loadable\n";
    if (result == 0) {
        out += "  instanceVersion=" +
               std::to_string((version >> 22U) & 0x7FU) + "." +
               std::to_string((version >> 12U) & 0x3FFU) + "." +
               std::to_string(version & 0xFFFU) + "\n";
        out += "  note=loader presence does not prove a working GPU driver\n";
    } else {
        out += "  vkEnumerateInstanceVersion result=" + std::to_string(result) + "\n";
    }

    dlclose(handle);
    __android_log_print(ANDROID_LOG_INFO, kTag, "vulkanProbe: %s", out.c_str());
    return env->NewStringUTF(out.c_str());
}

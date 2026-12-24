// explorer_jni.cpp: JNI + EGL/OpenGL ES 3 host for the level explorer.
//
// It renders the world BSP of an X-COM: Enforcer .xcm map with its original
// textures and lets the touch overlay move a fly camera through it.
// It does not run game logic (no weapons, enemies, or mission rules).
#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <jni.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "ue1/ue1.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "EnforcerExplorer", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "EnforcerExplorer", __VA_ARGS__)

namespace {

struct TextureData {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    bool ok = false;
};

struct InputState {
    float moveX = 0, moveY = 0;
    float lookX = 0, lookY = 0;
    bool fire = false, jump = false, alt = false;
};

struct Shared {
    std::mutex geoMutex;
    ue1::Geometry geo;
    std::vector<TextureData> textures;
    int geoVersion = 0;
    std::string loadReport;

    std::mutex inputMutex;
    InputState input;

    std::atomic<bool> running{false};
    ANativeWindow* window = nullptr;
    int width = 0, height = 0;
    std::thread renderThread;
    std::atomic<bool> surfaceReady{false};
    std::string status = "no map loaded";
};

Shared g;

// ---------- small file helpers ----------

std::string lowerStr(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    }
    return s;
}

// Finds a file in a directory whose name matches (case-insensitive).
std::string findFileIgnoreCase(const std::string& dir, const std::string& name) {
    std::string want = lowerStr(name);
    DIR* d = opendir(dir.c_str());
    if (!d) return std::string();
    std::string found;
    while (dirent* e = readdir(d)) {
        if (lowerStr(e->d_name) == want) {
            found = dir + "/" + e->d_name;
            break;
        }
    }
    closedir(d);
    return found;
}

// ---------- GL state (render thread only) ----------

struct GlState {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
    GLuint program = 0;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLint uMVP = -1;
    GLint uUVScale = -1;
    GLint uTex = -1;
    std::vector<GLuint> glTextures;
    int uploadedVersion = -1;
    int drawnBatches = 0;
    int missingTextures = 0;
};

const char* kVertSrc =
    "#version 300 es\n"
    "layout(location=0) in vec3 aPos;\n"
    "layout(location=1) in vec2 aUV;\n"
    "layout(location=2) in float aShade;\n"
    "uniform mat4 uMVP;\n"
    "uniform vec2 uUVScale;\n"
    "out vec2 vUV;\n"
    "out float vShade;\n"
    "void main() {\n"
    "  gl_Position = uMVP * vec4(aPos, 1.0);\n"
    "  vUV = aUV * uUVScale;\n"
    "  vShade = aShade;\n"
    "}\n";

const char* kFragSrc =
    "#version 300 es\n"
    "precision mediump float;\n"
    "in vec2 vUV;\n"
    "in float vShade;\n"
    "uniform sampler2D uTex;\n"
    "out vec4 fragColor;\n"
    "void main() {\n"
    "  vec4 c = texture(uTex, vUV);\n"
    "  fragColor = vec4(c.rgb * vShade, 1.0);\n"
    "}\n";

GLuint compileShader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        LOGE("shader compile failed: %s", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool initGl(GlState& gl) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, kVertSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, kFragSrc);
    if (!vs || !fs) return false;
    gl.program = glCreateProgram();
    glAttachShader(gl.program, vs);
    glAttachShader(gl.program, fs);
    glLinkProgram(gl.program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint linked = 0;
    glGetProgramiv(gl.program, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[512];
        glGetProgramInfoLog(gl.program, sizeof(log), nullptr, log);
        LOGE("program link failed: %s", log);
        return false;
    }
    gl.uMVP = glGetUniformLocation(gl.program, "uMVP");
    gl.uUVScale = glGetUniformLocation(gl.program, "uUVScale");
    gl.uTex = glGetUniformLocation(gl.program, "uTex");

    glGenVertexArrays(1, &gl.vao);
    glGenBuffers(1, &gl.vbo);
    glBindVertexArray(gl.vao);
    glBindBuffer(GL_ARRAY_BUFFER, gl.vbo);
    const GLsizei stride = 6 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (const void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, (const void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, stride, (const void*)(5 * sizeof(float)));
    glBindVertexArray(0);
    return true;
}

void uploadGeometry(GlState& gl) {
    // Drop old GL textures.
    if (!gl.glTextures.empty()) {
        glDeleteTextures(GLsizei(gl.glTextures.size()), gl.glTextures.data());
        gl.glTextures.clear();
    }
    std::vector<uint8_t> fallback = {128, 128, 128, 255};
    {
        std::lock_guard<std::mutex> lock(g.geoMutex);
        gl.glTextures.resize(g.textures.size());
        glGenTextures(GLsizei(gl.glTextures.size()), gl.glTextures.data());
        gl.missingTextures = 0;
        for (size_t i = 0; i < g.textures.size(); i++) {
            glBindTexture(GL_TEXTURE_2D, gl.glTextures[i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
            const TextureData& t = g.textures[i];
            if (t.ok && t.w > 0 && t.h > 0) {
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t.w, t.h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                             t.rgba.data());
                glGenerateMipmap(GL_TEXTURE_2D);
            } else {
                gl.missingTextures++;
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                             fallback.data());
            }
        }
        glBindTexture(GL_TEXTURE_2D, 0);
        glBindBuffer(GL_ARRAY_BUFFER, gl.vbo);
        glBufferData(GL_ARRAY_BUFFER,
                     GLsizeiptr(g.geo.vertices.size() * sizeof(float)),
                     g.geo.vertices.empty() ? nullptr : g.geo.vertices.data(), GL_STATIC_DRAW);
        gl.drawnBatches = int(g.geo.batches.size());
    }
    gl.uploadedVersion = g.geoVersion;
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glClearColor(0.05f, 0.05f, 0.08f, 1.0f);
}

struct Camera {
    float pos[3] = {0, 0, 0};
    float yaw = 0, pitch = 0;
    bool placed = false;
};

void setCameraFromStart(Camera& cam) {
    std::lock_guard<std::mutex> lock(g.geoMutex);
    if (g.geo.hasStart) {
        cam.pos[0] = g.geo.startPos[0];
        cam.pos[1] = g.geo.startPos[1];
        cam.pos[2] = g.geo.startPos[2];
        cam.yaw = g.geo.startYaw;
        cam.pitch = g.geo.startPitch;
        cam.placed = true;
    }
}

void buildMvp(const Camera& cam, float aspect, float* out) {
    float cp = std::cos(cam.pitch), sp = std::sin(cam.pitch);
    float cy = std::cos(cam.yaw), sy = std::sin(cam.yaw);
    float fwd[3] = {cp * cy, cp * sy, sp};
    float right[3] = {-sy, cy, 0};
    float up[3] = {-sp * cy, -sp * sy, cp};

    float V[4][4];
    V[0][0] = right[0]; V[0][1] = right[1]; V[0][2] = right[2];
    V[0][3] = -(right[0] * cam.pos[0] + right[1] * cam.pos[1] + right[2] * cam.pos[2]);
    V[1][0] = up[0]; V[1][1] = up[1]; V[1][2] = up[2];
    V[1][3] = -(up[0] * cam.pos[0] + up[1] * cam.pos[1] + up[2] * cam.pos[2]);
    V[2][0] = fwd[0]; V[2][1] = fwd[1]; V[2][2] = fwd[2];
    V[2][3] = -(fwd[0] * cam.pos[0] + fwd[1] * cam.pos[1] + fwd[2] * cam.pos[2]);
    V[3][0] = 0; V[3][1] = 0; V[3][2] = 0; V[3][3] = 1;

    const float nearZ = 2.0f, farZ = 80000.0f;
    const float f = 1.0f / std::tan(0.5f * 80.0f * 3.14159265f / 180.0f);
    float P[4][4] = {};
    P[0][0] = f / aspect;
    P[1][1] = f;
    P[2][2] = (farZ + nearZ) / (nearZ - farZ);
    P[2][3] = 2.0f * farZ * nearZ / (nearZ - farZ);
    P[3][2] = -1.0f;

    float M[4][4];
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += P[i][k] * V[k][j];
            M[i][j] = s;
        }
    }
    // Column-major for OpenGL.
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) out[j * 4 + i] = M[i][j];
    }
}

void updateCamera(Camera& cam, const InputState& in, float dt) {
    const float kLook = 1.1f;
    cam.yaw += in.lookX * kLook;
    cam.pitch -= in.lookY * kLook;
    const float maxPitch = 1.45f;
    if (cam.pitch > maxPitch) cam.pitch = maxPitch;
    if (cam.pitch < -maxPitch) cam.pitch = -maxPitch;

    float cy = std::cos(cam.yaw), sy = std::sin(cam.yaw);
    // Ground-plane forward and right (no pitch, so the camera does not sink).
    float fx = cy, fy = sy;
    float rx = -sy, ry = cy;
    float speed = in.fire ? 1500.0f : 800.0f;
    float fwdAmt = -in.moveY;
    float strafeAmt = in.moveX;
    cam.pos[0] += (fx * fwdAmt + rx * strafeAmt) * speed * dt;
    cam.pos[1] += (fy * fwdAmt + ry * strafeAmt) * speed * dt;
    float vz = 0;
    if (in.jump) vz += 650.0f;
    if (in.alt) vz -= 650.0f;
    cam.pos[2] += vz * dt;
}

void destroyEgl(GlState& gl) {
    if (gl.display != EGL_NO_DISPLAY) {
        eglMakeCurrent(gl.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (gl.surface != EGL_NO_SURFACE) eglDestroySurface(gl.display, gl.surface);
        if (gl.context != EGL_NO_CONTEXT) eglDestroyContext(gl.display, gl.context);
        eglTerminate(gl.display);
    }
    gl.display = EGL_NO_DISPLAY;
    gl.surface = EGL_NO_SURFACE;
    gl.context = EGL_NO_CONTEXT;
    gl.program = 0;
    gl.vao = 0;
    gl.vbo = 0;
    gl.glTextures.clear();
    gl.uploadedVersion = -1;
}

bool createEgl(GlState& gl) {
    gl.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (gl.display == EGL_NO_DISPLAY) return false;
    if (!eglInitialize(gl.display, nullptr, nullptr)) return false;
    const EGLint configAttrs[] = {
        EGL_RENDERABLE_TYPE, 0x0040 /* EGL_OPENGL_ES3_BIT_KHR */,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_DEPTH_SIZE, 24,
        EGL_NONE
    };
    EGLConfig config = nullptr;
    EGLint numConfig = 0;
    if (!eglChooseConfig(gl.display, configAttrs, &config, 1, &numConfig) || numConfig < 1) {
        return false;
    }
    EGLNativeWindowType win = g.window;
    gl.surface = eglCreateWindowSurface(gl.display, config, win, nullptr);
    if (gl.surface == EGL_NO_SURFACE) return false;
    const EGLint ctxAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    gl.context = eglCreateContext(gl.display, config, EGL_NO_CONTEXT, ctxAttrs);
    if (gl.context == EGL_NO_CONTEXT) return false;
    if (!eglMakeCurrent(gl.display, gl.surface, gl.surface, gl.context)) return false;
    eglSwapInterval(gl.display, 1);
    return true;
}

void renderThreadMain() {
    GlState gl;
    if (!createEgl(gl)) {
        LOGE("EGL init failed");
        g.status = "EGL init failed";
        destroyEgl(gl);
        return;
    }
    if (!initGl(gl)) {
        LOGE("GL init failed");
        g.status = "GL init failed";
        destroyEgl(gl);
        return;
    }
    Camera cam;
    int lastMs = 0;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    lastMs = int(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
    int frames = 0;
    while (g.running.load()) {
        int w = g.width, h = g.height;
        if (w <= 0 || h <= 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        if (gl.uploadedVersion != g.geoVersion) {
            uploadGeometry(gl);
            setCameraFromStart(cam);
        }
        int ver = g.geoVersion;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        int nowMs = int(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
        float dt = float(nowMs - lastMs) / 1000.0f;
        lastMs = nowMs;
        if (dt > 0.1f) dt = 0.1f;

        InputState in;
        {
            std::lock_guard<std::mutex> lock(g.inputMutex);
            in = g.input;
            g.input.lookX = 0;
            g.input.lookY = 0;
        }
        updateCamera(cam, in, dt);

        glViewport(0, 0, w, h);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glUseProgram(gl.program);
        float mvp[16];
        buildMvp(cam, float(w) / float(h), mvp);
        glUniformMatrix4fv(gl.uMVP, 1, GL_FALSE, mvp);
        glUniform1i(gl.uTex, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(gl.vao);
        {
            // Snapshot the batch list; the geometry buffer itself is static
            // between uploads.
            std::lock_guard<std::mutex> lock(g.geoMutex);
            if (ver == g.geoVersion) {
                for (const auto& b : g.geo.batches) {
                    if (b.tex < 0 || b.tex >= int(gl.glTextures.size())) {
                        glUniform2f(gl.uUVScale, 1.0f / 128.0f, 1.0f / 128.0f);
                        glBindTexture(GL_TEXTURE_2D, 0);
                    } else {
                        const TextureData& t = g.textures[size_t(b.tex)];
                        float tw = t.ok && t.w > 0 ? float(t.w) : 128.0f;
                        float th = t.ok && t.h > 0 ? float(t.h) : 128.0f;
                        glUniform2f(gl.uUVScale, 1.0f / tw, 1.0f / th);
                        glBindTexture(GL_TEXTURE_2D, gl.glTextures[size_t(b.tex)]);
                    }
                    glDrawArrays(GL_TRIANGLES, GLint(b.first), GLsizei(b.count));
                }
            }
        }
        glBindVertexArray(0);
        eglSwapBuffers(gl.display, gl.surface);
        frames++;
        if ((frames & 63) == 0) {
            char buf[160];
            snprintf(buf, sizeof(buf), "pos=(%.0f, %.0f, %.0f) yaw=%.0f pitch=%.0f", cam.pos[0],
                     cam.pos[1], cam.pos[2], cam.yaw * 57.2958f, cam.pitch * 57.2958f);
            g.status = buf;
        }
    }
    destroyEgl(gl);
}

std::string jstr(JNIEnv* env, jstring s) {
    if (!s) return std::string();
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string out = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return out;
}

}  // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_dev_enforcer_shell_ExplorerNative_nativeOpenLevel(JNIEnv* env, jclass, jstring mapPath,
                                                       jstring texDir) {
    std::string map = jstr(env, mapPath);
    std::string dir = jstr(env, texDir);
    ue1::Geometry geo;
    std::string err;
    if (!ue1::loadMap(map, geo, err)) {
        std::lock_guard<std::mutex> lock(g.geoMutex);
        g.loadReport = "loadMap failed: " + err;
        return env->NewStringUTF(g.loadReport.c_str());
    }
    std::vector<TextureData> texs(geo.textures.size());
    std::map<std::string, std::string> paths;
    int okCount = 0;
    std::string missing;
    for (size_t i = 0; i < geo.textures.size(); i++) {
        const auto& ref = geo.textures[i];
        std::string key = lowerStr(ref.pkg);
        auto it = paths.find(key);
        std::string path;
        if (it != paths.end()) {
            path = it->second;
        } else {
            path = findFileIgnoreCase(dir, ref.pkg + ".utx");
            paths[key] = path;
        }
        TextureData& t = texs[i];
        if (path.empty()) {
            if (missing.size() < 120) missing += ref.pkg + " ";
            continue;
        }
        if (ue1::decodeTexture(path, ref.name, t.rgba, t.w, t.h, err)) {
            t.ok = true;
            okCount++;
        }
    }

    std::lock_guard<std::mutex> lock(g.geoMutex);
    g.geo = std::move(geo);
    g.textures = std::move(texs);
    g.geoVersion++;
    char buf[512];
    snprintf(buf, sizeof(buf),
             "map=%s nodes=%d surfs=%d points=%d verts=%d polys=%d tris=%d batches=%d "
             "textures=%d/%d start=%d%s%s",
             map.substr(map.find_last_of('/') + 1).c_str(), g.geo.nodeCount, g.geo.surfCount,
             g.geo.pointCount, g.geo.vertCount, g.geo.polyCount, g.geo.triCount,
             int(g.geo.batches.size()), okCount, int(g.geo.textures.size()),
             int(g.geo.hasStart), missing.empty() ? "" : " missingPkg=", missing.c_str());
    g.loadReport = buf;
    LOGI("%s", buf);
    return env->NewStringUTF(g.loadReport.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_dev_enforcer_shell_ExplorerNative_nativeSetSurface(JNIEnv* env, jclass, jobject surface,
                                                        jint width, jint height) {
    if (!surface) return;
    if (g.running.load()) {
        g.running.store(false);
        if (g.renderThread.joinable()) g.renderThread.join();
    }
    if (g.window) {
        ANativeWindow_release(g.window);
        g.window = nullptr;
    }
    g.window = ANativeWindow_fromSurface(env, surface);
    g.width = width;
    g.height = height;
    if (!g.window) return;
    g.running.store(true);
    g.renderThread = std::thread(renderThreadMain);
}

extern "C" JNIEXPORT void JNICALL
Java_dev_enforcer_shell_ExplorerNative_nativeClearSurface(JNIEnv*, jclass) {
    g.surfaceReady.store(false);
    if (g.running.load()) {
        g.running.store(false);
        if (g.renderThread.joinable()) g.renderThread.join();
    }
    if (g.window) {
        ANativeWindow_release(g.window);
        g.window = nullptr;
    }
}

extern "C" JNIEXPORT void JNICALL
Java_dev_enforcer_shell_ExplorerNative_nativeOnMove(JNIEnv*, jclass, jfloat x, jfloat y) {
    std::lock_guard<std::mutex> lock(g.inputMutex);
    g.input.moveX = x;
    g.input.moveY = y;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_enforcer_shell_ExplorerNative_nativeOnLook(JNIEnv*, jclass, jfloat dx, jfloat dy) {
    std::lock_guard<std::mutex> lock(g.inputMutex);
    g.input.lookX += dx;
    g.input.lookY += dy;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_enforcer_shell_ExplorerNative_nativeOnButton(JNIEnv* env, jclass, jstring id,
                                                      jboolean pressed) {
    std::string s = jstr(env, id);
    std::lock_guard<std::mutex> lock(g.inputMutex);
    bool p = pressed != 0;
    if (s == "fire") g.input.fire = p;
    else if (s == "jump") g.input.jump = p;
    else if (s == "altfire") g.input.alt = p;
}

extern "C" JNIEXPORT jstring JNICALL
Java_dev_enforcer_shell_ExplorerNative_nativeStatus(JNIEnv* env, jclass) {
    std::string status;
    {
        std::lock_guard<std::mutex> lock(g.geoMutex);
        status = g.status;
    }
    return env->NewStringUTF(status.c_str());
}

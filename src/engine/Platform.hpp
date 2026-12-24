#pragma once

#if defined(__EMSCRIPTEN__)
    #include <emscripten.h>
    #include <emscripten/html5.h>
    #include <GLES3/gl3.h>
#elif defined(__ANDROID__)
    #include <GLES3/gl3.h>
    #include <android/log.h>
#elif defined(__APPLE__)
    #include <TargetConditionals.h>
    #if TARGET_OS_IPHONE
        #include <OpenGLES/ES3/gl.h>
    #else
        #define GL_SILENCE_DEPRECATION
        #include <OpenGL/gl3.h>
    #endif
#else
    #include <GLES3/gl3.h>
#endif

#include <cstdio>

namespace mr {

#if defined(__ANDROID__)
    #define MR_LOG(fmt, ...) __android_log_print(ANDROID_LOG_INFO, "MakoRealm", fmt, ##__VA_ARGS__)
    #define MR_ERR(fmt, ...) __android_log_print(ANDROID_LOG_ERROR, "MakoRealm", fmt, ##__VA_ARGS__)
#else
    #define MR_LOG(fmt, ...) std::printf("[MakoRealm] " fmt "\n", ##__VA_ARGS__)
    #define MR_ERR(fmt, ...) std::fprintf(stderr, "[MakoRealm ERROR] " fmt "\n", ##__VA_ARGS__)
#endif

} // namespace mr

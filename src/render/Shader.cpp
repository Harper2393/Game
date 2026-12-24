#include "render/Shader.hpp"
#include <vector>

namespace mr {

Shader::~Shader() {
    destroy();
}

void Shader::destroy() {
    if (program_) {
        glDeleteProgram(program_);
        program_ = 0;
    }
    locCache_.clear();
}

static GLuint compileStage(GLenum type, const char* src, const char* debugName) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<size_t>(std::max(len, 1)));
        glGetShaderInfoLog(s, len, nullptr, log.data());
        MR_ERR("Shader compile failed (%s, %s):\n%s",
               debugName, type == GL_VERTEX_SHADER ? "VS" : "FS", log.data());
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool Shader::compile(const char* vertSrc, const char* fragSrc, const char* debugName) {
    destroy();
    GLuint vs = compileStage(GL_VERTEX_SHADER, vertSrc, debugName);
    if (!vs) return false;
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fragSrc, debugName);
    if (!fs) {
        glDeleteShader(vs);
        return false;
    }

    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(program_, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<size_t>(std::max(len, 1)));
        glGetProgramInfoLog(program_, len, nullptr, log.data());
        MR_ERR("Shader link failed (%s):\n%s", debugName, log.data());
        glDeleteProgram(program_);
        program_ = 0;
        return false;
    }
    return true;
}

void Shader::use() const {
    glUseProgram(program_);
}

GLint Shader::getLoc(const char* name) const {
    auto it = locCache_.find(name);
    if (it != locCache_.end()) return it->second;
    GLint loc = glGetUniformLocation(program_, name);
    locCache_[name] = loc;
    return loc;
}

void Shader::setInt(const char* name, int v) const {
    GLint loc = getLoc(name);
    if (loc >= 0) glUniform1i(loc, v);
}

void Shader::setFloat(const char* name, float v) const {
    GLint loc = getLoc(name);
    if (loc >= 0) glUniform1f(loc, v);
}

void Shader::setVec2(const char* name, const Vec2& v) const {
    GLint loc = getLoc(name);
    if (loc >= 0) glUniform2f(loc, v.x, v.y);
}

void Shader::setVec3(const char* name, const Vec3& v) const {
    GLint loc = getLoc(name);
    if (loc >= 0) glUniform3f(loc, v.x, v.y, v.z);
}

void Shader::setVec4(const char* name, const Vec4& v) const {
    GLint loc = getLoc(name);
    if (loc >= 0) glUniform4f(loc, v.x, v.y, v.z, v.w);
}

void Shader::setMat4(const char* name, const Mat4& m) const {
    GLint loc = getLoc(name);
    if (loc >= 0) glUniformMatrix4fv(loc, 1, GL_FALSE, m.m);
}

} // namespace mr

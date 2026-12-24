#pragma once

#include "engine/Platform.hpp"
#include "math/Math.hpp"
#include <string>
#include <unordered_map>

namespace mr {

class Shader {
public:
    Shader() = default;
    ~Shader();

    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;

    bool compile(const char* vertSrc, const char* fragSrc, const char* debugName = "shader");
    void destroy();
    void use() const;

    GLint getLoc(const char* name) const;
    void setInt(const char* name, int v) const;
    void setFloat(const char* name, float v) const;
    void setVec2(const char* name, const Vec2& v) const;
    void setVec3(const char* name, const Vec3& v) const;
    void setVec4(const char* name, const Vec4& v) const;
    void setMat4(const char* name, const Mat4& m) const;

    GLuint id() const { return program_; }

private:
    GLuint program_ = 0;
    mutable std::unordered_map<std::string, GLint> locCache_;
};

} // namespace mr

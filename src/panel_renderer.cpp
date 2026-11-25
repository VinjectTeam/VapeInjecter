
// GLSL source comes verbatim from the PE's .rdata, not from a reference image.
#include "panel_renderer.hpp"
#include "ui_assets.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstdio>
namespace vape {
namespace {
using CreateShaderT = GLuint(APIENTRY *)(GLenum);
using ShaderSourceT = void(APIENTRY *)(GLuint, GLsizei, const char *const *,
                                       const GLint *);
using ShaderOpT = void(APIENTRY *)(GLuint);
using GetStatusT = void(APIENTRY *)(GLuint, GLenum, GLint *);
using GetLogT = void(APIENTRY *)(GLuint, GLsizei, GLsizei *, char *);
using CreateProgramT = GLuint(APIENTRY *)();
using AttachT = void(APIENTRY *)(GLuint, GLuint);
using U1T = void(APIENTRY *)(GLint, GLfloat);
using U3T = void(APIENTRY *)(GLint, GLfloat, GLfloat, GLfloat);
using U4T = void(APIENTRY *)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
using BlendT = void(APIENTRY *)(GLenum, GLenum, GLenum, GLenum);
CreateShaderT createShader;
ShaderSourceT shaderSource;
ShaderOpT compileShader, linkProgram, useProgram, deleteShader, deleteProgram;
GetStatusT getShader, getProgram;
GetLogT shaderLog, programLog;
CreateProgramT createProgram;
AttachT attach;
U1T u1;
U3T u3;
U4T u4;
BlendT blendSeparate;
GLuint roundedProgram = 0, strokeProgram = 0, shadowProgram = 0;
template <class T> bool Load(T &p, const char *name) {
  p = reinterpret_cast<T>(glfwGetProcAddress(name));
  return p != nullptr;
}
GLuint Shader(GLenum type, const char *source) {
  GLuint s = createShader(type);
  shaderSource(s, 1, &source, nullptr);
  compileShader(s);
  GLint ok = 0;
  getShader(s, 0x8B81, &ok);
  if (!ok) {
    char log[4096] = {};
    shaderLog(s, sizeof(log), nullptr, log);
    std::fprintf(stderr, "Shader: %s\n", log);
    deleteShader(s);
    return 0;
  }
  return s;
}
GLuint Program(const char *fs) {
  GLuint v = Shader(0x8B31, ui_assets::vertex_shader), f = Shader(0x8B30, fs);
  if (!v || !f)
    return 0;
  GLuint p = createProgram();
  attach(p, v);
  attach(p, f);
  linkProgram(p);
  deleteShader(v);
  deleteShader(f);
  GLint ok = 0;
  getProgram(p, 0x8B82, &ok);
  if (!ok) {
    char log[4096] = {};
    programLog(p, sizeof(log), nullptr, log);
    std::fprintf(stderr, "Program: %s\n", log);
    deleteProgram(p);
    return 0;
  }
  return p;
}
void Color(std::uint32_t c) {
  glColor4ub(c & 255, (c >> 8) & 255, (c >> 16) & 255, (c >> 24) & 255);
}
void Quad(float x, float y, float r, float b) {
  glBegin(GL_QUADS);
  glVertex2f(x, y);
  glVertex2f(r, y);
  glVertex2f(r, b);
  glVertex2f(x, b);
  glEnd();
}
void Shadow(double x, double y, double w, double h, float spread,
            std::uint32_t color) {
  useProgram(shadowProgram);
  u4(0, float(x), float(y), float(w), float(h));
  u1(1, spread);
  u4(2, (color & 255) / 255.f, ((color >> 8) & 255) / 255.f,
     ((color >> 16) & 255) / 255.f, ((color >> 24) & 255) / 255.f);
  Quad(float(x) - spread, float(y) - spread, float(x + w + spread),
       float(y + h + spread));
  glColor4d(1, 1, 1, 1);
  useProgram(0);
}
void Stroke(double x, double y, double w, double h, std::uint32_t color,
            float radius, float width, float feather) {
  x -= feather - .5;
  y -= feather;
  h += feather * 1.5;
  w += feather;
  useProgram(strokeProgram);
  u4(1, float(x) + radius + width, float(y) + radius + width,
     float(x + w) - (radius + width), float(y + h) - (radius + width));
  u3(0, radius, feather, width);
  Color(color);
  Quad(float(x) + .5f, float(y) + .5f, float(x + w - .5), float(y + h - .5));
  glColor4d(1, 1, 1, 1);
  useProgram(0);
}
} // namespace
bool InitRenderer() {
  bool ok = Load(createShader, "glCreateShader") &&
            Load(shaderSource, "glShaderSource") &&
            Load(compileShader, "glCompileShader") &&
            Load(getShader, "glGetShaderiv") &&
            Load(shaderLog, "glGetShaderInfoLog") &&
            Load(createProgram, "glCreateProgram") &&
            Load(attach, "glAttachShader") &&
            Load(linkProgram, "glLinkProgram") &&
            Load(getProgram, "glGetProgramiv") &&
            Load(programLog, "glGetProgramInfoLog") &&
            Load(useProgram, "glUseProgram") &&
            Load(deleteShader, "glDeleteShader") &&
            Load(deleteProgram, "glDeleteProgram") && Load(u1, "glUniform1f") &&
            Load(u3, "glUniform3f") && Load(u4, "glUniform4f") &&
            Load(blendSeparate, "glBlendFuncSeparate");
  if (!ok)
    return false;
  roundedProgram = Program(ui_assets::rounded_shader);
  strokeProgram = Program(ui_assets::stroke_shader);
  shadowProgram = Program(ui_assets::shadow_shader);
  return roundedProgram && strokeProgram && shadowProgram;
}
void Rounded(double x, double y, double w, double h, std::uint32_t color,
             bool shadow, float radius, float feather, float spread,
             std::uint32_t shadowColor) {
  if (w == 0 || h == 0)
    return;
  if (shadow)
    Shadow(x, y + .5, w, h - .5, spread, shadowColor);
  float half = radius == 0 ? 0 : .5f;
  float expanded = radius + half * 2;
  float inner = std::max(0.f, expanded - feather);
  if (expanded != 0) {
    x -= feather - .5;
    y -= feather;
    h += feather * 1.5;
    w += feather;
  }
  useProgram(roundedProgram);
  u1(0, inner);
  u4(1, float(x) + expanded, float(y) + expanded, float(x + w) - expanded,
     float(y + h) - expanded);
  u1(2, feather);
  Color(color);
  Quad(float(x) + half, float(y) + half, float(x + w - half),
       float(y + h - half));
  glColor4d(1, 1, 1, 1);
  useProgram(0);
}
void DrawBackground(int width, int height, bool fallback) {
  glDisable(GL_TEXTURE_2D);
  glDisable(GL_SCISSOR_TEST);
  glAlphaFunc(GL_GREATER, 0);
  glEnable(GL_ALPHA_TEST);
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glOrtho(0, width, height, 0, -1, 1);
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();
  glEnable(GL_BLEND);
  SetAlphaBlend();
  // Keep the soft panel shadow, without a rectangular shadow over the entire
  // HWND. Pixels beyond the panel/shadow remain fully transparent.
  Rounded(13, 13, width - 25, height - 25, 0xFF1A191A, true,
          fallback ? 0.f : 8.f, 1, 8, 0x50000000);
  if (!fallback)
    Stroke(11, 11, width - 21, height - 21, 0xFF222222, 8, 2, 1);
}
void SetAlphaBlend() {
  // RGB is premultiplied by blending; alpha must use ONE, never SRC_ALPHA.
  // The legacy backend's shared factors otherwise punch holes in opaque text.
  blendSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                GL_ONE_MINUS_SRC_ALPHA);
}
void ShutdownRenderer() {
  if (roundedProgram)
    deleteProgram(roundedProgram);
  if (strokeProgram)
    deleteProgram(strokeProgram);
  if (shadowProgram)
    deleteProgram(shadowProgram);
}
} // namespace vape

#!/usr/bin/env bash
# Erzeugt minimale Stub-Header fuer GL/glew.h und SDL2/SDL.h in einem Zielordner.
# Nur fuer Syntax-/Logiktests in Umgebungen ohne SDL2/GLEW. Nicht fuer echte Builds.
# Aufruf: scripts/gen_stubs.sh <zielordner>
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:?Zielordner fehlt}"
mkdir -p "$OUT/GL" "$OUT/SDL2"
SRC=("$ROOT"/src/*.cpp "$ROOT"/src/*.h)

{
cat <<'H'
// generated GL stub (declarations only, all calls are no-ops)
#pragma once
#include <cstddef>
typedef unsigned int GLuint; typedef int GLint; typedef int GLsizei;
typedef unsigned int GLenum; typedef float GLfloat; typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
H
i=1
grep -ohE '\bGL_[A-Z0-9_]+\b' "${SRC[@]}" | sort -u | grep -vE '^GL_(FALSE|TRUE)$' | while read -r n; do
  echo "#define $n $i"; i=$((i+1))
done
echo "#define GLEW_OK 0"
echo "#define GL_FALSE 0"
echo "#define GL_TRUE 1"
cat <<'H'
inline bool glewExperimental = false;
inline int glewInit() { return 0; }
H
grep -ohE '\bgl[A-Z][A-Za-z0-9]*\b' "${SRC[@]}" | sort -u | while read -r n; do
  case "$n" in
    glCreateShader|glCreateProgram) echo "template <class... A> inline GLuint $n(A...) { return 1; }";;
    glGetUniformLocation) echo "template <class... A> inline GLint $n(A...) { return 0; }";;
    glCheckFramebufferStatus|glGetError) echo "template <class... A> inline GLenum $n(A...) { return 0; }";;
    *) echo "template <class... A> inline void $n(A...) {}";;
  esac
done
} > "$OUT/GL/glew.h"

{
cat <<'H'
// generated SDL2 stub
#pragma once
#include <cstdint>
typedef uint8_t Uint8; typedef uint32_t Uint32; typedef uint64_t Uint64;
struct SDL_Window; typedef void* SDL_GLContext;
struct SDL_Keysym { int sym; };
struct SDL_KeyEv { SDL_Keysym keysym; };
struct SDL_WinEv { int event, data1, data2; };
struct SDL_Event { Uint32 type; SDL_KeyEv key; SDL_WinEv window; };
enum { SDL_INIT_VIDEO = 1, SDL_QUIT = 0x100, SDL_KEYDOWN = 0x300, SDL_WINDOWEVENT = 0x200,
       SDL_WINDOWEVENT_RESIZED = 5, SDLK_ESCAPE = 27 };
enum { SDL_WINDOW_OPENGL = 2, SDL_WINDOW_RESIZABLE = 32, SDL_WINDOW_FULLSCREEN_DESKTOP = 4097 };
enum { SDL_WINDOWPOS_CENTERED = 0x2FFF0000 };
enum SDL_GLattr { SDL_GL_CONTEXT_MAJOR_VERSION, SDL_GL_CONTEXT_MINOR_VERSION,
                  SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_DEPTH_SIZE, SDL_GL_DOUBLEBUFFER };
enum { SDL_GL_CONTEXT_PROFILE_CORE = 1 };
H
echo "enum SDL_Scancode {"
grep -ohE '\bSDL_SCANCODE_[A-Z0-9_]+\b' "${SRC[@]}" | sort -u | sed 's/$/,/'
echo "SDL_NUM_SCANCODES = 512 };"
cat <<'H'
inline int SDL_Init(Uint32) { return 0; }
inline void SDL_Quit() {}
inline const char* SDL_GetError() { return ""; }
inline int SDL_GL_SetAttribute(SDL_GLattr, int) { return 0; }
inline SDL_Window* SDL_CreateWindow(const char*, int, int, int, int, Uint32) { return nullptr; }
inline void SDL_DestroyWindow(SDL_Window*) {}
inline SDL_GLContext SDL_GL_CreateContext(SDL_Window*) { return nullptr; }
inline void SDL_GL_DeleteContext(SDL_GLContext) {}
inline int SDL_GL_SetSwapInterval(int) { return 0; }
inline void SDL_GL_SwapWindow(SDL_Window*) {}
inline int SDL_PollEvent(SDL_Event*) { return 0; }
inline const Uint8* SDL_GetKeyboardState(int*) { static Uint8 k[512]; return k; }
inline Uint64 SDL_GetPerformanceCounter() { return 0; }
inline Uint64 SDL_GetPerformanceFrequency() { return 1; }
H
} > "$OUT/SDL2/SDL.h"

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
typedef uint8_t Uint8; typedef uint16_t Uint16; typedef uint32_t Uint32; typedef uint64_t Uint64;
struct SDL_Window; typedef void* SDL_GLContext;
struct SDL_Keysym { int sym; };
struct SDL_KeyEv { Uint8 repeat; SDL_Keysym keysym; };
struct SDL_WinEv { int event, data1, data2; };
struct SDL_Event { Uint32 type; SDL_KeyEv key; SDL_WinEv window; };
enum { SDL_INIT_VIDEO = 1, SDL_QUIT = 0x100, SDL_KEYDOWN = 0x300, SDL_WINDOWEVENT = 0x200,
       SDL_WINDOWEVENT_RESIZED = 5, SDLK_ESCAPE = 27, SDLK_TAB = 9, SDLK_RETURN = 13,
       SDLK_p = 'p', SDLK_k = 'k', SDLK_UP = 0x40000052, SDLK_DOWN = 0x40000051,
       SDLK_KP_ENTER = 0x40000058 };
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
// game controller + mouse
typedef int16_t Sint16;
enum SDL_bool { SDL_FALSE = 0, SDL_TRUE = 1 };
struct _SDL_GameController; typedef struct _SDL_GameController SDL_GameController;
enum SDL_GameControllerAxis { SDL_CONTROLLER_AXIS_INVALID = -1, SDL_CONTROLLER_AXIS_LEFTX,
    SDL_CONTROLLER_AXIS_LEFTY, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY,
    SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT };
enum SDL_GameControllerButton { SDL_CONTROLLER_BUTTON_INVALID = -1, SDL_CONTROLLER_BUTTON_A,
    SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
    SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_GUIDE, SDL_CONTROLLER_BUTTON_START,
    SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK,
    SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
    SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT };
#define SDL_INIT_GAMECONTROLLER 0x00002000u
#define SDL_CONTROLLERDEVICEADDED 0x653u
#define SDL_CONTROLLERDEVICEREMOVED 0x654u
#define SDL_BUTTON(X) (1u << ((X) - 1))
#define SDL_BUTTON_LEFT 1
#define SDL_BUTTON_RIGHT 3
#define SDL_BUTTON_RMASK SDL_BUTTON(SDL_BUTTON_RIGHT)
inline int SDL_NumJoysticks() { return 0; }
inline SDL_bool SDL_IsGameController(int) { return SDL_FALSE; }
inline SDL_GameController* SDL_GameControllerOpen(int) { return nullptr; }
inline void SDL_GameControllerClose(SDL_GameController*) {}
inline SDL_bool SDL_GameControllerGetAttached(SDL_GameController*) { return SDL_FALSE; }
inline Sint16 SDL_GameControllerGetAxis(SDL_GameController*, SDL_GameControllerAxis) { return 0; }
inline Uint8 SDL_GameControllerGetButton(SDL_GameController*, SDL_GameControllerButton) { return 0; }
inline Uint32 SDL_GetMouseState(int*, int*) { return 0; }
inline Uint32 SDL_GetRelativeMouseState(int*, int*) { return 0; }
inline int SDL_SetRelativeMouseMode(SDL_bool) { return 0; }
// audio
#define SDL_INIT_AUDIO 0x00000010u
typedef Uint16 SDL_AudioFormat;
typedef Uint32 SDL_AudioDeviceID;
typedef void (*SDL_AudioCallback)(void* userdata, Uint8* stream, int len);
struct SDL_AudioSpec { int freq; SDL_AudioFormat format; Uint8 channels; Uint8 silence;
                       Uint16 samples; Uint16 padding; Uint32 size;
                       SDL_AudioCallback callback; void* userdata; };
#define AUDIO_F32 0x8120
#define AUDIO_F32SYS AUDIO_F32
#define SDL_AUDIO_ALLOW_FREQUENCY_CHANGE 0x00000001
inline int SDL_InitSubSystem(Uint32) { return 0; }
inline SDL_AudioDeviceID SDL_OpenAudioDevice(const char*, int, const SDL_AudioSpec*, SDL_AudioSpec*, int) { return 0; }
inline void SDL_PauseAudioDevice(SDL_AudioDeviceID, int) {}
inline void SDL_CloseAudioDevice(SDL_AudioDeviceID) {}
inline void SDL_LockAudioDevice(SDL_AudioDeviceID) {}
inline void SDL_UnlockAudioDevice(SDL_AudioDeviceID) {}
H
} > "$OUT/SDL2/SDL.h"

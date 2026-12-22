/* The PS5 has no SDL. This is the small part of SDL2's interface that ps3recomp
 * uses (cellPad, cellAudio, the Vulkan backend's window), done with the PS5's
 * own pad, audio and display calls in ps5/sdl_ps5.c. Same names and meanings as
 * SDL2, so the runtime's files build unchanged. */
#ifndef LBP_PS5_SDL_H
#define LBP_PS5_SDL_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t Uint8; typedef int8_t Sint8; typedef uint16_t Uint16; typedef int16_t Sint16;
typedef uint32_t Uint32; typedef int32_t Sint32; typedef uint64_t Uint64; typedef int64_t Sint64;
typedef enum { SDL_FALSE = 0, SDL_TRUE = 1 } SDL_bool;

#define SDL_INIT_AUDIO          0x00000010u
#define SDL_INIT_VIDEO          0x00000020u
#define SDL_INIT_JOYSTICK       0x00000200u
#define SDL_INIT_GAMECONTROLLER 0x00002000u
int SDL_Init(Uint32 flags);
int SDL_InitSubSystem(Uint32 flags);
void SDL_QuitSubSystem(Uint32 flags);
Uint32 SDL_WasInit(Uint32 flags);
const char* SDL_GetError(void);
void SDL_Delay(Uint32 ms);
Uint32 SDL_GetTicks(void);
SDL_bool SDL_SetHint(const char* name, const char* value);
#define SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS "SDL_GAMECONTROLLER_USE_BUTTON_LABELS"
#define SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS "SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS"
#define SDL_DISABLE 0
#define SDL_ENABLE 1
int SDL_ShowCursor(int toggle);

/* ---- audio ---- */
typedef Uint16 SDL_AudioFormat;
#define AUDIO_S16SYS 0x8010
#define AUDIO_F32SYS 0x8120
#define AUDIO_F32 0x8120
typedef void (*SDL_AudioCallback)(void* userdata, Uint8* stream, int len);
typedef struct SDL_AudioSpec {
    int freq; SDL_AudioFormat format; Uint8 channels; Uint8 silence; Uint16 samples; Uint16 padding; Uint32 size;
    SDL_AudioCallback callback; void* userdata;
} SDL_AudioSpec;
typedef Uint32 SDL_AudioDeviceID;
SDL_AudioDeviceID SDL_OpenAudioDevice(const char* device, int iscapture, const SDL_AudioSpec* desired,
                                      SDL_AudioSpec* obtained, int allowed_changes);
void SDL_PauseAudioDevice(SDL_AudioDeviceID dev, int pause_on);
void SDL_CloseAudioDevice(SDL_AudioDeviceID dev);
int SDL_QueueAudio(SDL_AudioDeviceID dev, const void* data, Uint32 len);
Uint32 SDL_GetQueuedAudioSize(SDL_AudioDeviceID dev);
void SDL_ClearQueuedAudio(SDL_AudioDeviceID dev);

/* ---- keyboard: the PS5 has none here ---- */
typedef enum {
    SDL_SCANCODE_UNKNOWN = 0, SDL_SCANCODE_A = 4, SDL_SCANCODE_B, SDL_SCANCODE_C, SDL_SCANCODE_D, SDL_SCANCODE_E,
    SDL_SCANCODE_F, SDL_SCANCODE_G, SDL_SCANCODE_H, SDL_SCANCODE_I, SDL_SCANCODE_J, SDL_SCANCODE_K, SDL_SCANCODE_L,
    SDL_SCANCODE_M, SDL_SCANCODE_N, SDL_SCANCODE_O, SDL_SCANCODE_P, SDL_SCANCODE_Q, SDL_SCANCODE_R, SDL_SCANCODE_S,
    SDL_SCANCODE_T, SDL_SCANCODE_U, SDL_SCANCODE_V, SDL_SCANCODE_W, SDL_SCANCODE_X, SDL_SCANCODE_Y, SDL_SCANCODE_Z,
    SDL_SCANCODE_1 = 30, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_5, SDL_SCANCODE_6,
    SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0,
    SDL_SCANCODE_RETURN = 40, SDL_SCANCODE_ESCAPE = 41, SDL_SCANCODE_BACKSPACE = 42, SDL_SCANCODE_TAB = 43,
    SDL_SCANCODE_SPACE = 44, SDL_SCANCODE_F1 = 58, SDL_SCANCODE_F11 = 68,
    SDL_SCANCODE_RIGHT = 79, SDL_SCANCODE_LEFT = 80, SDL_SCANCODE_DOWN = 81, SDL_SCANCODE_UP = 82,
    SDL_NUM_SCANCODES = 512
} SDL_Scancode;
typedef Sint32 SDL_Keycode;
#define SDLK_ESCAPE 27
#define SDLK_RETURN 13
#define SDLK_F11 0x40000044
#define KMOD_ALT 0x0300
typedef struct SDL_Keysym { SDL_Scancode scancode; SDL_Keycode sym; Uint16 mod; Uint32 unused; } SDL_Keysym;
const Uint8* SDL_GetKeyboardState(int* numkeys);

/* ---- windows: one, the TV ---- */
typedef struct SDL_Window SDL_Window;
#define SDL_WINDOWPOS_CENTERED 0x2FFF0000u
#define SDL_WINDOW_FULLSCREEN 0x00000001u
#define SDL_WINDOW_SHOWN 0x00000004u
#define SDL_WINDOW_RESIZABLE 0x00000020u
#define SDL_WINDOW_MINIMIZED 0x00000040u
#define SDL_WINDOW_FULLSCREEN_DESKTOP (SDL_WINDOW_FULLSCREEN | 0x00001000u)
#define SDL_WINDOW_VULKAN 0x10000000u
SDL_Window* SDL_CreateWindow(const char* title, int x, int y, int w, int h, Uint32 flags);
void SDL_DestroyWindow(SDL_Window* window);
Uint32 SDL_GetWindowFlags(SDL_Window* window);
void SDL_SetWindowMinimumSize(SDL_Window* window, int w, int h);
int SDL_SetWindowFullscreen(SDL_Window* window, Uint32 flags);
const char* SDL_GetCurrentVideoDriver(void);
SDL_Window* SDL_GetKeyboardFocus(void);

/* ---- events: the PS5 sends none here ---- */
#define SDL_QUIT 0x100
#define SDL_WINDOWEVENT 0x200
#define SDL_KEYDOWN 0x300
#define SDL_JOYAXISMOTION 0x600
#define SDL_JOYDEVICEADDED 0x605
#define SDL_JOYDEVICEREMOVED 0x606
#define SDL_CONTROLLERDEVICEADDED 0x653
#define SDL_CONTROLLERDEVICEREMOVED 0x654
#define SDL_WINDOWEVENT_RESTORED 9
#define SDL_WINDOWEVENT_MAXIMIZED 8
#define SDL_WINDOWEVENT_SIZE_CHANGED 6
typedef struct SDL_KeyboardEvent { Uint32 type, timestamp, windowID; Uint8 state, repeat, padding2, padding3; SDL_Keysym keysym; } SDL_KeyboardEvent;
typedef struct SDL_WindowEvent { Uint32 type, timestamp, windowID; Uint8 event, padding1, padding2, padding3; Sint32 data1, data2; } SDL_WindowEvent;
typedef union SDL_Event { Uint32 type; SDL_KeyboardEvent key; SDL_WindowEvent window; Uint8 padding[56]; } SDL_Event;
typedef enum { SDL_ADDEVENT, SDL_PEEKEVENT, SDL_GETEVENT } SDL_eventaction;
int SDL_PollEvent(SDL_Event* event);
int SDL_PeepEvents(SDL_Event* events, int numevents, SDL_eventaction action, Uint32 minType, Uint32 maxType);
void SDL_PumpEvents(void);

/* ---- controllers: the DualSense through scePad ---- */
typedef Sint32 SDL_JoystickID;
typedef struct SDL_JoystickGUID { Uint8 data[16]; } SDL_JoystickGUID;
typedef struct SDL_GameController SDL_GameController;
typedef enum {
    SDL_CONTROLLER_BUTTON_INVALID = -1, SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X,
    SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_GUIDE, SDL_CONTROLLER_BUTTON_START,
    SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK, SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
    SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_MISC1,
    SDL_CONTROLLER_BUTTON_PADDLE1, SDL_CONTROLLER_BUTTON_PADDLE2, SDL_CONTROLLER_BUTTON_PADDLE3,
    SDL_CONTROLLER_BUTTON_PADDLE4, SDL_CONTROLLER_BUTTON_TOUCHPAD, SDL_CONTROLLER_BUTTON_MAX
} SDL_GameControllerButton;
typedef enum {
    SDL_CONTROLLER_AXIS_INVALID = -1, SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, SDL_CONTROLLER_AXIS_RIGHTX,
    SDL_CONTROLLER_AXIS_RIGHTY, SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, SDL_CONTROLLER_AXIS_MAX
} SDL_GameControllerAxis;
int SDL_NumJoysticks(void);
SDL_bool SDL_IsGameController(int joystick_index);
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int device_index);
SDL_JoystickGUID SDL_JoystickGetDeviceGUID(int device_index);
SDL_GameController* SDL_GameControllerOpen(int joystick_index);
void SDL_GameControllerClose(SDL_GameController* gc);
SDL_bool SDL_GameControllerGetAttached(SDL_GameController* gc);
const char* SDL_GameControllerName(SDL_GameController* gc);
void SDL_GameControllerUpdate(void);
Uint8 SDL_GameControllerGetButton(SDL_GameController* gc, SDL_GameControllerButton button);
Sint16 SDL_GameControllerGetAxis(SDL_GameController* gc, SDL_GameControllerAxis axis);
int SDL_GameControllerRumble(SDL_GameController* gc, Uint16 low, Uint16 high, Uint32 duration_ms);
SDL_bool SDL_GameControllerHasRumble(SDL_GameController* gc);

/* ---- PS5 extras, for the port's own menu ---- */
/* the pad's raw buttons this frame (scePad bits) and whether the touch pad is pressed */
Uint32 lbp_ps5_pad_buttons(void);
/* while the menu is open the game sees a still pad */
void lbp_ps5_pad_hold(int hold);

#ifdef __cplusplus
}
#endif
#endif

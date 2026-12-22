/* The part of SDL2 ps3recomp uses, on the PS5 (see sdl/SDL2/SDL.h):
 *   controllers   the DualSense through scePad, as an SDL game controller
 *   audio         a queue drained by a thread into sceAudioOut (float stereo, 48 kHz)
 *   window        the TV: a VK_KHR_display surface on the driver linked into the app
 * Everything a PC has and the PS5 does not (keyboard, events, resizing) answers "none". */
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <SDL2/SDL_vulkan.h>

void lbp_ps5_log(const char* line);
int sceKernelUsleep(unsigned int microseconds);

static char s_error[160] = "";
const char* SDL_GetError(void) { return s_error; }
static Uint32 s_init;
int SDL_Init(Uint32 flags) { return SDL_InitSubSystem(flags); }
int SDL_InitSubSystem(Uint32 flags) { s_init |= flags; return 0; }
void SDL_QuitSubSystem(Uint32 flags) { s_init &= ~flags; }
Uint32 SDL_WasInit(Uint32 flags) { return s_init & flags; }
void SDL_Delay(Uint32 ms) { sceKernelUsleep(ms * 1000u); }
Uint32 SDL_GetTicks(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (Uint32)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}
SDL_bool SDL_SetHint(const char* name, const char* value) { (void)name; (void)value; return SDL_TRUE; }
int SDL_ShowCursor(int toggle) { (void)toggle; return 0; }

/* ---- keyboard and events: none ---- */
static const Uint8 s_keys[SDL_NUM_SCANCODES];
const Uint8* SDL_GetKeyboardState(int* numkeys) { if (numkeys) *numkeys = SDL_NUM_SCANCODES; return s_keys; }
SDL_Window* SDL_GetKeyboardFocus(void) { return NULL; }
int SDL_PollEvent(SDL_Event* event) { (void)event; return 0; }
int SDL_PeepEvents(SDL_Event* events, int numevents, SDL_eventaction action, Uint32 minType, Uint32 maxType)
{ (void)events; (void)numevents; (void)action; (void)minType; (void)maxType; return 0; }
void SDL_PumpEvents(void) {}

/* ---- the DualSense ---- */
int sceUserServiceInitialize(const void* parameters);
int sceUserServiceGetInitialUser(int32_t* user);
int scePadInit(void);
int scePadOpen(int32_t user, int32_t type, int32_t index, const void* parameters);
int scePadGetHandle(int32_t user, int32_t type, int32_t index);
int scePadRead(int32_t handle, void* samples, int32_t capacity);
int scePadSetVibration(int32_t handle, const void* param);

struct pad_sample {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2;
    uint8_t padding[2];
    float orientation[4];
    float acceleration[3];
    float angular_velocity[3];
    uint8_t touch[24];
    int32_t connected;
    uint8_t trailing[40];
};
_Static_assert(sizeof(struct pad_sample) == 120, "pad sample size");

enum {
    PAD_L3 = 0x2, PAD_R3 = 0x4, PAD_OPTIONS = 0x8, PAD_UP = 0x10, PAD_RIGHT = 0x20, PAD_DOWN = 0x40, PAD_LEFT = 0x80,
    PAD_L2 = 0x100, PAD_R2 = 0x200, PAD_L1 = 0x400, PAD_R1 = 0x800, PAD_TRIANGLE = 0x1000, PAD_CIRCLE = 0x2000,
    PAD_CROSS = 0x4000, PAD_SQUARE = 0x8000, PAD_TOUCH = 0x100000
};

static int32_t s_pad = -1;
static int s_pad_tried;
static struct pad_sample s_now;
static int s_connected;
static atomic_int s_hold;          /* the port's menu has the pad: the game sees it still */
static atomic_uint s_raw;          /* the menu reads this */
struct SDL_GameController { int unused; };
static struct SDL_GameController s_controller;

static void pad_open(void)
{
    if (s_pad >= 0 || s_pad_tried++ % 120) return;    /* try again about every two seconds */
    int32_t user;
    (void)sceUserServiceInitialize(NULL);
    if (sceUserServiceGetInitialUser(&user) < 0 || scePadInit() < 0) return;
    int32_t handle = scePadOpen(user, 0, 0, NULL);
    if (handle < 0) handle = scePadGetHandle(user, 0, 0);
    if (handle >= 0) { s_pad = handle; lbp_ps5_log("controller open"); }
}

void SDL_GameControllerUpdate(void)
{
    pad_open();
    if (s_pad < 0) { s_connected = 0; return; }
    struct pad_sample samples[8];
    int count = scePadRead(s_pad, samples, 8);
    if (count <= 0) return;                         /* nothing new: the last state stands */
    const struct pad_sample* s = &samples[count > 8 ? 7 : count - 1];
    s_connected = s->connected && !(s->buttons & 0x80000000u);
    if (s_connected) s_now = *s; else memset(&s_now, 0, sizeof s_now);
    atomic_store(&s_raw, s_connected ? s->buttons : 0);
}

Uint32 lbp_ps5_pad_buttons(void) { return atomic_load(&s_raw); }
void lbp_ps5_pad_hold(int hold) { atomic_store(&s_hold, hold); }
/* the sticks for the menu, -128..127 */
void lbp_ps5_pad_sticks(int* lx, int* ly)
{
    *lx = s_connected ? (int)s_now.lx - 128 : 0;
    *ly = s_connected ? (int)s_now.ly - 128 : 0;
}

int SDL_NumJoysticks(void) { SDL_GameControllerUpdate(); return s_pad >= 0 ? 1 : 0; }
SDL_bool SDL_IsGameController(int index) { return index == 0 ? SDL_TRUE : SDL_FALSE; }
SDL_JoystickID SDL_JoystickGetDeviceInstanceID(int index) { return index == 0 ? 1 : -1; }
SDL_JoystickGUID SDL_JoystickGetDeviceGUID(int index)
{
    SDL_JoystickGUID g;
    memset(&g, 0, sizeof g);
    memcpy(g.data, "DualSense", 9);
    (void)index;
    return g;
}
SDL_GameController* SDL_GameControllerOpen(int index) { return index == 0 && s_pad >= 0 ? &s_controller : NULL; }
void SDL_GameControllerClose(SDL_GameController* gc) { (void)gc; }
SDL_bool SDL_GameControllerGetAttached(SDL_GameController* gc) { (void)gc; return s_pad >= 0 ? SDL_TRUE : SDL_FALSE; }
const char* SDL_GameControllerName(SDL_GameController* gc) { (void)gc; return "DualSense"; }
SDL_bool SDL_GameControllerHasRumble(SDL_GameController* gc) { (void)gc; return SDL_TRUE; }

Uint8 SDL_GameControllerGetButton(SDL_GameController* gc, SDL_GameControllerButton button)
{
    (void)gc;
    if (!s_connected || atomic_load(&s_hold)) return 0;
    const uint32_t b = s_now.buttons;
    switch (button) {
    case SDL_CONTROLLER_BUTTON_A: return (b & PAD_CROSS) != 0;
    case SDL_CONTROLLER_BUTTON_B: return (b & PAD_CIRCLE) != 0;
    case SDL_CONTROLLER_BUTTON_X: return (b & PAD_SQUARE) != 0;
    case SDL_CONTROLLER_BUTTON_Y: return (b & PAD_TRIANGLE) != 0;
    /* the DualSense has no Select: the touch pad is the PS3's Select (touch pad + Options opens the port's menu) */
    case SDL_CONTROLLER_BUTTON_BACK: return (b & PAD_TOUCH) != 0;
    case SDL_CONTROLLER_BUTTON_START: return (b & PAD_OPTIONS) != 0;
    case SDL_CONTROLLER_BUTTON_LEFTSTICK: return (b & PAD_L3) != 0;
    case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return (b & PAD_R3) != 0;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return (b & PAD_L1) != 0;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return (b & PAD_R1) != 0;
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return (b & PAD_UP) != 0;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return (b & PAD_DOWN) != 0;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return (b & PAD_LEFT) != 0;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return (b & PAD_RIGHT) != 0;
    case SDL_CONTROLLER_BUTTON_TOUCHPAD: return (b & PAD_TOUCH) != 0;
    default: return 0;
    }
}

Sint16 SDL_GameControllerGetAxis(SDL_GameController* gc, SDL_GameControllerAxis axis)
{
    (void)gc;
    if (!s_connected || atomic_load(&s_hold)) return 0;
    /* sticks 0..255 with 128 the middle, to SDL's -32768..32767; triggers 0..255 to 0..32767 */
#define STICK(v) (Sint16)((int)(v) * 257 - 32896 < -32768 ? -32768 : (int)(v) * 257 - 32896 > 32767 ? 32767 : (int)(v) * 257 - 32896)
    switch (axis) {
    case SDL_CONTROLLER_AXIS_LEFTX: return STICK(s_now.lx);
    case SDL_CONTROLLER_AXIS_LEFTY: return STICK(s_now.ly);
    case SDL_CONTROLLER_AXIS_RIGHTX: return STICK(s_now.rx);
    case SDL_CONTROLLER_AXIS_RIGHTY: return STICK(s_now.ry);
    case SDL_CONTROLLER_AXIS_TRIGGERLEFT: return (Sint16)(s_now.l2 * 32767 / 255);
    case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: return (Sint16)(s_now.r2 * 32767 / 255);
    default: return 0;
    }
#undef STICK
}

int SDL_GameControllerRumble(SDL_GameController* gc, Uint16 low, Uint16 high, Uint32 duration_ms)
{
    (void)gc; (void)duration_ms;
    if (s_pad < 0) return -1;
    /* scePad: the large motor first, then the small one, 0..255 */
    uint8_t motors[2] = { (uint8_t)(low >> 8), (uint8_t)(high >> 8) };
    return scePadSetVibration(s_pad, motors) < 0 ? -1 : 0;
}

/* ---- audio: float stereo at 48 kHz ---- */
int sceAudioOutInit(void);
int sceAudioOutOpen(int user, int type, int index, unsigned length, unsigned sample_rate, unsigned format);
int sceAudioOutOutput(int port, const void* samples);
int sceAudioOutClose(int port);

enum { GRAIN = 256, QUEUE = 16384, FLOAT_STEREO = 4 };
static float s_queue[QUEUE][2];
static unsigned s_head, s_count;
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t s_thread;
static atomic_int s_running, s_paused;
static int s_port = -1;
static float s_volume = 1.0f;

void lbp_ps5_set_volume(float volume) { s_volume = volume; }

static void* audio_worker(void* unused)
{
    (void)unused;
    _Alignas(64) float grain[GRAIN][2];
    unsigned failures = 0;
    while (atomic_load(&s_running)) {
        memset(grain, 0, sizeof grain);
        if (!atomic_load(&s_paused)) {
            pthread_mutex_lock(&s_lock);
            unsigned take = s_count < GRAIN ? s_count : GRAIN;
            for (unsigned i = 0; i < take; i++) {
                grain[i][0] = s_queue[s_head][0] * s_volume;
                grain[i][1] = s_queue[s_head][1] * s_volume;
                s_head = (s_head + 1) % QUEUE;
            }
            s_count -= take;
            pthread_mutex_unlock(&s_lock);
        }
        if (sceAudioOutOutput(s_port, grain) >= 0) { failures = 0; continue; }
        /* the PS5 takes the port away when its audio devices change (Remote Play, a headset): open it again */
        if (failures++ == 0) lbp_ps5_log("sound: the PS5 refused it, opening it again");
        sceKernelUsleep(5000);
        if (failures % 20 == 0) {
            sceAudioOutClose(s_port);
            s_port = sceAudioOutOpen(0xff, 0, 0, GRAIN, 48000, FLOAT_STEREO);
        }
    }
    return NULL;
}

SDL_AudioDeviceID SDL_OpenAudioDevice(const char* device, int iscapture, const SDL_AudioSpec* desired,
                                      SDL_AudioSpec* obtained, int allowed_changes)
{
    (void)device; (void)allowed_changes;
    if (iscapture || s_port >= 0) { strcpy(s_error, "one output only"); return 0; }
    int status = sceAudioOutInit();
    if (status < 0 && (uint32_t)status != 0x8026000eu) { snprintf(s_error, sizeof s_error, "sceAudioOutInit %#x", (unsigned)status); return 0; }
    s_port = sceAudioOutOpen(0xff, 0, 0, GRAIN, 48000, FLOAT_STEREO);
    if (s_port < 0) { snprintf(s_error, sizeof s_error, "sceAudioOutOpen %#x", (unsigned)s_port); s_port = -1; return 0; }
    if (obtained) { *obtained = *desired; obtained->freq = 48000; obtained->format = AUDIO_F32SYS; obtained->channels = 2; }
    s_head = s_count = 0;
    atomic_store(&s_paused, 1);
    atomic_store(&s_running, 1);
    if (pthread_create(&s_thread, NULL, audio_worker, NULL) != 0) {
        atomic_store(&s_running, 0); sceAudioOutClose(s_port); s_port = -1; return 0;
    }
    lbp_ps5_log("sound open");
    return 1;
}

void SDL_PauseAudioDevice(SDL_AudioDeviceID dev, int pause_on) { (void)dev; atomic_store(&s_paused, pause_on != 0); }
void SDL_CloseAudioDevice(SDL_AudioDeviceID dev)
{
    (void)dev;
    if (s_port < 0) return;
    atomic_store(&s_running, 0);
    pthread_join(s_thread, NULL);
    sceAudioOutClose(s_port);
    s_port = -1;
}

int SDL_QueueAudio(SDL_AudioDeviceID dev, const void* data, Uint32 len)
{
    (void)dev;
    const float (*in)[2] = data;
    unsigned n = len / (2 * sizeof(float));
    if (n > QUEUE) { in += n - QUEUE; n = QUEUE; }
    pthread_mutex_lock(&s_lock);
    if (s_count + n > QUEUE) {                       /* too much waiting: the oldest goes */
        unsigned drop = s_count + n - QUEUE;
        s_head = (s_head + drop) % QUEUE; s_count -= drop;
    }
    unsigned tail = (s_head + s_count) % QUEUE;
    for (unsigned i = 0; i < n; i++) { s_queue[tail][0] = in[i][0]; s_queue[tail][1] = in[i][1]; tail = (tail + 1) % QUEUE; }
    s_count += n;
    pthread_mutex_unlock(&s_lock);
    return 0;
}

Uint32 SDL_GetQueuedAudioSize(SDL_AudioDeviceID dev)
{
    (void)dev;
    pthread_mutex_lock(&s_lock);
    Uint32 n = s_count;
    pthread_mutex_unlock(&s_lock);
    return n * 2 * (Uint32)sizeof(float);
}

void SDL_ClearQueuedAudio(SDL_AudioDeviceID dev)
{
    (void)dev;
    pthread_mutex_lock(&s_lock);
    s_count = 0;
    pthread_mutex_unlock(&s_lock);
}

/* ---- the TV ---- */
struct SDL_Window { int w, h; };
static struct SDL_Window s_window;
static int s_window_open;
static VkExtent2D s_extent = { 1920, 1080 };

SDL_Window* SDL_CreateWindow(const char* title, int x, int y, int w, int h, Uint32 flags)
{
    (void)title; (void)x; (void)y; (void)flags;
    if (s_window_open) { strcpy(s_error, "one screen only"); return NULL; }
    s_window_open = 1;
    s_window.w = w; s_window.h = h;
    return &s_window;
}
void SDL_DestroyWindow(SDL_Window* window) { (void)window; s_window_open = 0; }
Uint32 SDL_GetWindowFlags(SDL_Window* window) { (void)window; return SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_VULKAN; }
void SDL_SetWindowMinimumSize(SDL_Window* window, int w, int h) { (void)window; (void)w; (void)h; }
int SDL_SetWindowFullscreen(SDL_Window* window, Uint32 flags) { (void)window; (void)flags; return 0; }
const char* SDL_GetCurrentVideoDriver(void) { return "ps5-display"; }

SDL_bool SDL_Vulkan_GetInstanceExtensions(SDL_Window* window, unsigned int* count, const char** names)
{
    (void)window;
    if (!names) { *count = 2; return SDL_TRUE; }
    if (*count < 2) return SDL_FALSE;
    names[0] = VK_KHR_SURFACE_EXTENSION_NAME;
    names[1] = VK_KHR_DISPLAY_EXTENSION_NAME;
    *count = 2;
    return SDL_TRUE;
}

void* lbp_ps5_vulkan_resolver(void);

/* the first display, plane and mode that can show a picture the size of the display, at the rate nearest 60 Hz */
SDL_bool SDL_Vulkan_CreateSurface(SDL_Window* window, VkInstance instance, VkSurfaceKHR* surface)
{
    (void)window;
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)lbp_ps5_vulkan_resolver();
#define GET(name) PFN_##name p##name = (PFN_##name)gipa(instance, #name); if (!p##name) { strcpy(s_error, "no " #name); return SDL_FALSE; }
    GET(vkEnumeratePhysicalDevices)
    GET(vkGetPhysicalDeviceDisplayPropertiesKHR)
    GET(vkGetPhysicalDeviceDisplayPlanePropertiesKHR)
    GET(vkGetDisplayModePropertiesKHR)
    GET(vkGetDisplayPlaneSupportedDisplaysKHR)
    GET(vkGetDisplayPlaneCapabilitiesKHR)
    GET(vkCreateDisplayPlaneSurfaceKHR)
#undef GET
    VkPhysicalDevice devices[4];
    uint32_t nd = 4;
    if (pvkEnumeratePhysicalDevices(instance, &nd, devices) < 0) { strcpy(s_error, "no GPU"); return SDL_FALSE; }
    for (uint32_t d = 0; d < nd; d++) {
        VkPhysicalDevice gpu = devices[d];
        VkDisplayPropertiesKHR displays[4];
        VkDisplayPlanePropertiesKHR planes[8];
        uint32_t ndisp = 4, nplanes = 8;
        if (pvkGetPhysicalDeviceDisplayPropertiesKHR(gpu, &ndisp, displays) < 0) continue;
        if (pvkGetPhysicalDeviceDisplayPlanePropertiesKHR(gpu, &nplanes, planes) < 0) continue;
        for (uint32_t i = 0; i < ndisp; i++) {
            if (!(displays[i].supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)) continue;
            VkDisplayModePropertiesKHR modes[32];
            uint32_t nmodes = 32;
            if (pvkGetDisplayModePropertiesKHR(gpu, displays[i].display, &nmodes, modes) < 0) continue;
            /* best first: the display's own size, then the rate nearest 60 Hz */
            for (uint32_t a = 0; a < nmodes; a++)
                for (uint32_t b = a + 1; b < nmodes; b++) {
                    VkExtent2D full = displays[i].physicalResolution;
                    int wa = modes[a].parameters.visibleRegion.width != full.width || modes[a].parameters.visibleRegion.height != full.height;
                    int wb = modes[b].parameters.visibleRegion.width != full.width || modes[b].parameters.visibleRegion.height != full.height;
                    unsigned ra = (unsigned)abs((int)modes[a].parameters.refreshRate - 60000);
                    unsigned rb = (unsigned)abs((int)modes[b].parameters.refreshRate - 60000);
                    if (wb < wa || (wb == wa && rb < ra)) { VkDisplayModePropertiesKHR t = modes[a]; modes[a] = modes[b]; modes[b] = t; }
                }
            for (uint32_t p = 0; p < nplanes; p++) {
                if (planes[p].currentDisplay != VK_NULL_HANDLE && planes[p].currentDisplay != displays[i].display) continue;
                VkDisplayKHR on[8];
                uint32_t non = 8, ok = 0;
                if (pvkGetDisplayPlaneSupportedDisplaysKHR(gpu, p, &non, on) < 0) continue;
                for (uint32_t k = 0; k < non; k++) ok |= on[k] == displays[i].display;
                if (!ok) continue;
                for (uint32_t m = 0; m < nmodes; m++) {
                    VkExtent2D e = modes[m].parameters.visibleRegion;
                    VkDisplayPlaneCapabilitiesKHR caps;
                    if (pvkGetDisplayPlaneCapabilitiesKHR(gpu, modes[m].displayMode, p, &caps) < 0) continue;
                    if (!(caps.supportedAlpha & VK_DISPLAY_PLANE_ALPHA_OPAQUE_BIT_KHR) ||
                        e.width < caps.minDstExtent.width || e.height < caps.minDstExtent.height ||
                        e.width > caps.maxDstExtent.width || e.height > caps.maxDstExtent.height) continue;
                    VkDisplaySurfaceCreateInfoKHR info = {
                        .sType = VK_STRUCTURE_TYPE_DISPLAY_SURFACE_CREATE_INFO_KHR,
                        .displayMode = modes[m].displayMode, .planeIndex = p,
                        .planeStackIndex = planes[p].currentStackIndex,
                        .transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR, .globalAlpha = 1.0f,
                        .alphaMode = VK_DISPLAY_PLANE_ALPHA_OPAQUE_BIT_KHR, .imageExtent = e };
                    if (pvkCreateDisplayPlaneSurfaceKHR(instance, &info, NULL, surface) != VK_SUCCESS) continue;
                    s_extent = e;
                    char line[96];
                    snprintf(line, sizeof line, "display %ux%u at %u mHz, plane %u", e.width, e.height,
                             modes[m].parameters.refreshRate, p);
                    lbp_ps5_log(line);
                    return SDL_TRUE;
                }
            }
        }
    }
    strcpy(s_error, "no display a plane can show");
    return SDL_FALSE;
}

void SDL_Vulkan_GetDrawableSize(SDL_Window* window, int* w, int* h)
{
    (void)window;
    *w = (int)s_extent.width;
    *h = (int)s_extent.height;
}

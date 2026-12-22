/* See SDL.h: the TV as a Vulkan display surface (VK_KHR_display). */
#ifndef LBP_PS5_SDL_VULKAN_H
#define LBP_PS5_SDL_VULKAN_H
#include "SDL.h"
#ifdef __cplusplus
extern "C" {
#endif
SDL_bool SDL_Vulkan_GetInstanceExtensions(SDL_Window* window, unsigned int* count, const char** names);
SDL_bool SDL_Vulkan_CreateSurface(SDL_Window* window, VkInstance instance, VkSurfaceKHR* surface);
void SDL_Vulkan_GetDrawableSize(SDL_Window* window, int* w, int* h);
#ifdef __cplusplus
}
#endif
#endif

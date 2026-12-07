/* lr_vk.h: the bridge's own Vulkan device for a core that draws with Vulkan (Azahar, the 3DS core, on iOS through
 * MoltenVK): libretro's Vulkan frontend side (libretro_vulkan.h), each frame's picture copied back into memory. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Whether a Vulkan loader is here (libvulkan, MoltenVK). */
bool lr_vk_available(void);
/* The core's negotiation interface (RETRO_ENVIRONMENT_SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE). */
void lr_vk_set_negotiation(const void* negotiation);
/* The instance and the device (the core's create_device when it has one); false: no Vulkan here. */
bool lr_vk_create(void);
/* The interface the core asks for (RETRO_ENVIRONMENT_GET_HW_RENDER_INTERFACE), NULL before lr_vk_create. */
const void* lr_vk_interface(void);
/* The picture the core last handed (set_image) into rgba: R, G, B, A rows, top first. False: none yet. */
bool lr_vk_read(uint8_t* rgba, unsigned width, unsigned height);
/* The device's name, for the log. */
const char* lr_vk_device_name(void);
void lr_vk_destroy(void);

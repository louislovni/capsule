/* lr_vk.h: libretro's Vulkan frontend side, as little as a core drawing off screen needs. The core renders on its own
 * and hands each frame's image (set_image); the bridge copies it into a host-visible buffer, waits, and gives the
 * pixels back as the other cores' pictures. Vulkan is opened by name (libvulkan, MoltenVK): nothing to link. */
#include "lr_vk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
/* (the PC's 3DS draws with OpenGL: no Vulkan path there) */
bool lr_vk_available(void) { return false; }
void lr_vk_set_negotiation(const void* negotiation) { (void) negotiation; }
bool lr_vk_create(void) { return false; }
const void* lr_vk_interface(void) { return NULL; }
bool lr_vk_read(uint8_t* rgba, unsigned width, unsigned height) { (void) rgba, (void) width, (void) height; return false; }
const char* lr_vk_device_name(void) { return ""; }
void lr_vk_destroy(void) {}
#else

#include <dlfcn.h>
#include <pthread.h>

#define VK_NO_PROTOTYPES 1
#include <vulkan/vulkan.h>

#include "libretro.h"
#include "libretro_vulkan.h"

static void* lib;
static PFN_vkGetInstanceProcAddr getInstanceProc;
static const struct retro_hw_render_context_negotiation_interface_vulkan* negotiation;

static VkInstance instance;
static VkPhysicalDevice gpu;
static VkDevice device;
static VkQueue queue;
static uint32_t queueFamily;
static bool ownDevice; /* made here (the core had no create_device): destroyed here */
static char deviceName[256];
static pthread_mutex_t queueLock = PTHREAD_MUTEX_INITIALIZER;

static struct retro_hw_render_interface_vulkan iface;

/* The last image handed */
static struct {
	bool set;
	VkImage image;
	VkFormat format;
	VkImageLayout layout;
	uint32_t family;
	VkSemaphore waits[8];
	uint32_t waitCount;
} handed;
static VkSemaphore signalNext; /* set_signal_semaphore: signalled by the next copy */
static VkCommandBuffer coreCmds[8];
static uint32_t coreCmdCount;

/* The copy: its pool, command buffer, fence and buffer (host visible) */
static VkCommandPool pool;
static VkCommandBuffer cmd;
static VkFence fence;
static VkBuffer buffer;
static VkDeviceMemory memory;
static void* mapped;
static VkDeviceSize bufferSize;

#define FN(name) static PFN_##name name##_
FN(vkCreateInstance);
FN(vkEnumerateInstanceExtensionProperties);
FN(vkDestroyInstance);
FN(vkEnumeratePhysicalDevices);
FN(vkGetPhysicalDeviceProperties);
FN(vkGetPhysicalDeviceQueueFamilyProperties);
FN(vkGetPhysicalDeviceMemoryProperties);
FN(vkEnumerateDeviceExtensionProperties);
FN(vkGetDeviceProcAddr);
FN(vkCreateDevice);
FN(vkDestroyDevice);
FN(vkGetDeviceQueue);
FN(vkCreateCommandPool);
FN(vkDestroyCommandPool);
FN(vkAllocateCommandBuffers);
FN(vkBeginCommandBuffer);
FN(vkEndCommandBuffer);
FN(vkResetCommandBuffer);
FN(vkCmdPipelineBarrier);
FN(vkCmdCopyImageToBuffer);
FN(vkQueueSubmit);
FN(vkCreateFence);
FN(vkDestroyFence);
FN(vkWaitForFences);
FN(vkResetFences);
FN(vkCreateBuffer);
FN(vkDestroyBuffer);
FN(vkGetBufferMemoryRequirements);
FN(vkAllocateMemory);
FN(vkFreeMemory);
FN(vkBindBufferMemory);
FN(vkMapMemory);
FN(vkUnmapMemory);
FN(vkInvalidateMappedMemoryRanges);
FN(vkDeviceWaitIdle);
#undef FN

bool lr_vk_available(void) {
	if (lib) return true;
	static const char* names[] = {
#if defined(__APPLE__)
		"@executable_path/Frameworks/MoltenVK.framework/MoltenVK", "MoltenVK.framework/MoltenVK", "libMoltenVK.dylib",
		"libvulkan.1.dylib",
#elif defined(__ANDROID__)
		"libvulkan.so",
#else
		"libvulkan.so.1", "libvulkan.so",
#endif
	};
	for (size_t i = 0; i < sizeof names / sizeof names[0] && !lib; i++) lib = dlopen(names[i], RTLD_NOW | RTLD_LOCAL);
	if (!lib) return false;
	getInstanceProc = (PFN_vkGetInstanceProcAddr) dlsym(lib, "vkGetInstanceProcAddr");
	if (!getInstanceProc) {
		dlclose(lib);
		lib = NULL;
		return false;
	}
	return true;
}

void lr_vk_set_negotiation(const void* n) {
	negotiation = n;
}

/* ---- the interface the core calls ---- */

static void set_image(void* handle, const struct retro_vulkan_image* image, uint32_t numSemaphores,
                      const VkSemaphore* semaphores, uint32_t srcQueueFamily) {
	(void) handle;
	if (!image) {
		handed.set = false;
		return;
	}
	handed.set = true;
	handed.image = image->create_info.image;
	handed.format = image->create_info.format;
	handed.layout = image->image_layout;
	handed.family = srcQueueFamily;
	handed.waitCount = numSemaphores < 8 ? numSemaphores : 8;
	for (uint32_t i = 0; i < handed.waitCount; i++) handed.waits[i] = semaphores[i];
}

static uint32_t get_sync_index(void* handle) { (void) handle; return 0; }
static uint32_t get_sync_index_mask(void* handle) { (void) handle; return 1; }
/* Each frame's copy is waited for before the next: the one sync slot is always free. */
static void wait_sync_index(void* handle) { (void) handle; }
static void set_command_buffers(void* handle, uint32_t num, const VkCommandBuffer* cmds) {
	(void) handle;
	coreCmdCount = num < 8 ? num : 8;
	for (uint32_t i = 0; i < coreCmdCount; i++) coreCmds[i] = cmds[i];
}
static void lock_queue(void* handle) { (void) handle; pthread_mutex_lock(&queueLock); }
static void unlock_queue(void* handle) { (void) handle; pthread_mutex_unlock(&queueLock); }
static void set_signal_semaphore(void* handle, VkSemaphore semaphore) { (void) handle; signalNext = semaphore; }

static PFN_vkVoidFunction device_proc(VkDevice d, const char* name) { return vkGetDeviceProcAddr_(d, name); }

/* ---- making the instance and the device ---- */

static bool has_ext(const VkExtensionProperties* exts, uint32_t n, const char* name) {
	for (uint32_t i = 0; i < n; i++)
		if (!strcmp(exts[i].extensionName, name)) return true;
	return false;
}

static bool load_instance_fns(void) {
#define L(name) name##_ = (PFN_##name) getInstanceProc(instance, #name)
	L(vkDestroyInstance);
	L(vkEnumeratePhysicalDevices);
	L(vkGetPhysicalDeviceProperties);
	L(vkGetPhysicalDeviceQueueFamilyProperties);
	L(vkGetPhysicalDeviceMemoryProperties);
	L(vkEnumerateDeviceExtensionProperties);
	L(vkGetDeviceProcAddr);
	L(vkCreateDevice);
#undef L
	return vkEnumeratePhysicalDevices_ && vkGetPhysicalDeviceProperties_ && vkGetPhysicalDeviceQueueFamilyProperties_ &&
	       vkGetDeviceProcAddr_ && vkCreateDevice_ && vkGetPhysicalDeviceMemoryProperties_;
}

static bool load_device_fns(void) {
#define L(name) name##_ = (PFN_##name) vkGetDeviceProcAddr_(device, #name)
	L(vkDestroyDevice);
	L(vkGetDeviceQueue);
	L(vkCreateCommandPool);
	L(vkDestroyCommandPool);
	L(vkAllocateCommandBuffers);
	L(vkBeginCommandBuffer);
	L(vkEndCommandBuffer);
	L(vkResetCommandBuffer);
	L(vkCmdPipelineBarrier);
	L(vkCmdCopyImageToBuffer);
	L(vkQueueSubmit);
	L(vkCreateFence);
	L(vkDestroyFence);
	L(vkWaitForFences);
	L(vkResetFences);
	L(vkCreateBuffer);
	L(vkDestroyBuffer);
	L(vkGetBufferMemoryRequirements);
	L(vkAllocateMemory);
	L(vkFreeMemory);
	L(vkBindBufferMemory);
	L(vkMapMemory);
	L(vkUnmapMemory);
	L(vkInvalidateMappedMemoryRanges);
	L(vkDeviceWaitIdle);
#undef L
	return vkGetDeviceQueue_ && vkCreateCommandPool_ && vkAllocateCommandBuffers_ && vkBeginCommandBuffer_ &&
	       vkEndCommandBuffer_ && vkCmdPipelineBarrier_ && vkCmdCopyImageToBuffer_ && vkQueueSubmit_ && vkCreateFence_ &&
	       vkWaitForFences_ && vkResetFences_ && vkCreateBuffer_ && vkGetBufferMemoryRequirements_ && vkAllocateMemory_ &&
	       vkBindBufferMemory_ && vkMapMemory_;
}

static bool make_instance(void) {
	vkCreateInstance_ = (PFN_vkCreateInstance) getInstanceProc(NULL, "vkCreateInstance");
	vkEnumerateInstanceExtensionProperties_ =
	    (PFN_vkEnumerateInstanceExtensionProperties) getInstanceProc(NULL, "vkEnumerateInstanceExtensionProperties");
	if (!vkCreateInstance_) return false;
	VkExtensionProperties exts[256];
	uint32_t n = 0;
	if (vkEnumerateInstanceExtensionProperties_) {
		vkEnumerateInstanceExtensionProperties_(NULL, &n, NULL);
		if (n > 256) n = 256;
		vkEnumerateInstanceExtensionProperties_(NULL, &n, exts);
	}
	const char* want[4];
	uint32_t count = 0;
	VkInstanceCreateFlags flags = 0;
	if (has_ext(exts, n, "VK_KHR_get_physical_device_properties2")) want[count++] = "VK_KHR_get_physical_device_properties2";
	/* MoltenVK: a "portability" implementation, listed only when asked for */
	if (has_ext(exts, n, "VK_KHR_portability_enumeration")) {
		want[count++] = "VK_KHR_portability_enumeration";
		flags |= 0x00000001; /* VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR */
	}
	VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "Capsule", 1, "Capsule", 1, VK_API_VERSION_1_1};
	const VkApplicationInfo* coreApp = negotiation && negotiation->get_application_info ? negotiation->get_application_info() : NULL;
	VkApplicationInfo info = coreApp ? *coreApp : app;
	if (info.apiVersion < VK_API_VERSION_1_1) info.apiVersion = VK_API_VERSION_1_1;
	VkInstanceCreateInfo ci = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, flags, &info, 0, NULL, count, want};
	if (vkCreateInstance_(&ci, NULL, &instance) != VK_SUCCESS) {
		instance = VK_NULL_HANDLE;
		return false;
	}
	return load_instance_fns();
}

static bool pick_gpu(void) {
	VkPhysicalDevice gpus[16];
	uint32_t n = 16;
	if (vkEnumeratePhysicalDevices_(instance, &n, gpus) < 0 || n == 0) return false;
	int best = -1, bestScore = -1;
	for (uint32_t i = 0; i < n; i++) {
		VkPhysicalDeviceProperties p;
		vkGetPhysicalDeviceProperties_(gpus[i], &p);
		const int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3
		                  : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
		                  : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : 1;
		if (score > bestScore) best = (int) i, bestScore = score;
	}
	gpu = gpus[best];
	VkPhysicalDeviceProperties p;
	vkGetPhysicalDeviceProperties_(gpu, &p);
	snprintf(deviceName, sizeof deviceName, "%s", p.deviceName);
	return true;
}

static bool own_device(void) {
	VkQueueFamilyProperties fams[16];
	uint32_t n = 16;
	vkGetPhysicalDeviceQueueFamilyProperties_(gpu, &n, fams);
	queueFamily = UINT32_MAX;
	for (uint32_t i = 0; i < n; i++)
		if (fams[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { queueFamily = i; break; }
	if (queueFamily == UINT32_MAX) return false;
	const float priority = 1.0f;
	VkDeviceQueueCreateInfo q = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, queueFamily, 1, &priority};
	VkExtensionProperties exts[512];
	uint32_t en = 512;
	vkEnumerateDeviceExtensionProperties_(gpu, NULL, &en, exts);
	const char* want[2];
	uint32_t count = 0;
	if (has_ext(exts, en, "VK_KHR_portability_subset")) want[count++] = "VK_KHR_portability_subset";
	VkDeviceCreateInfo ci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &q, 0, NULL, count, want, NULL};
	if (vkCreateDevice_(gpu, &ci, NULL, &device) != VK_SUCCESS) return false;
	ownDevice = true;
	if (!load_device_fns()) return false;
	vkGetDeviceQueue_(device, queueFamily, 0, &queue);
	return true;
}

bool lr_vk_create(void) {
	if (device) return true;
	if (!lr_vk_available() || !make_instance() || !pick_gpu()) return false;
	if (negotiation && negotiation->interface_type == RETRO_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE_VULKAN &&
	    negotiation->create_device) {
		struct retro_vulkan_context ctx;
		memset(&ctx, 0, sizeof ctx);
		if (!negotiation->create_device(&ctx, instance, gpu, VK_NULL_HANDLE, getInstanceProc, NULL, 0, NULL, 0, NULL))
			return false;
		gpu = ctx.gpu ? ctx.gpu : gpu;
		device = ctx.device;
		queue = ctx.queue;
		queueFamily = ctx.queue_family_index;
		if (!load_device_fns()) return false;
	} else if (!own_device()) {
		return false;
	}
	VkCommandPoolCreateInfo pc = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL,
	                              VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, queueFamily};
	if (vkCreateCommandPool_(device, &pc, NULL, &pool) != VK_SUCCESS) return false;
	VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
	if (vkAllocateCommandBuffers_(device, &ai, &cmd) != VK_SUCCESS) return false;
	VkFenceCreateInfo fc = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, 0};
	if (vkCreateFence_(device, &fc, NULL, &fence) != VK_SUCCESS) return false;

	memset(&iface, 0, sizeof iface);
	iface.interface_type = RETRO_HW_RENDER_INTERFACE_VULKAN;
	iface.interface_version = RETRO_HW_RENDER_INTERFACE_VULKAN_VERSION;
	iface.handle = &iface;
	iface.instance = instance;
	iface.gpu = gpu;
	iface.device = device;
	iface.get_device_proc_addr = device_proc;
	iface.get_instance_proc_addr = getInstanceProc;
	iface.queue = queue;
	iface.queue_index = queueFamily;
	iface.set_image = set_image;
	iface.get_sync_index = get_sync_index;
	iface.get_sync_index_mask = get_sync_index_mask;
	iface.set_command_buffers = set_command_buffers;
	iface.wait_sync_index = wait_sync_index;
	iface.lock_queue = lock_queue;
	iface.unlock_queue = unlock_queue;
	iface.set_signal_semaphore = set_signal_semaphore;
	return true;
}

const void* lr_vk_interface(void) { return device ? &iface : NULL; }
const char* lr_vk_device_name(void) { return deviceName; }

/* ---- the copy back ---- */

static bool ensure_buffer(VkDeviceSize size) {
	if (buffer && bufferSize >= size) return true;
	if (buffer) {
		if (mapped) vkUnmapMemory_(device, memory);
		vkDestroyBuffer_(device, buffer, NULL);
		vkFreeMemory_(device, memory, NULL);
		buffer = VK_NULL_HANDLE, memory = VK_NULL_HANDLE, mapped = NULL;
	}
	VkBufferCreateInfo bc = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
	                         VK_SHARING_MODE_EXCLUSIVE, 0, NULL};
	if (vkCreateBuffer_(device, &bc, NULL, &buffer) != VK_SUCCESS) return false;
	VkMemoryRequirements req;
	vkGetBufferMemoryRequirements_(device, buffer, &req);
	VkPhysicalDeviceMemoryProperties mp;
	vkGetPhysicalDeviceMemoryProperties_(gpu, &mp);
	uint32_t type = UINT32_MAX;
	/* host visible, cached if it can be (the CPU reads it all each frame) */
	for (int pass = 0; pass < 2 && type == UINT32_MAX; pass++) {
		const VkMemoryPropertyFlags need = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | (pass == 0 ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : 0);
		for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
			if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & need) == need) { type = i; break; }
	}
	if (type == UINT32_MAX) return false;
	VkMemoryAllocateInfo ma = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, type};
	if (vkAllocateMemory_(device, &ma, NULL, &memory) != VK_SUCCESS) return false;
	if (vkBindBufferMemory_(device, buffer, memory, 0) != VK_SUCCESS) return false;
	if (vkMapMemory_(device, memory, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS) return false;
	bufferSize = size;
	return true;
}

static void barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags srcAccess, VkAccessFlags dstAccess,
                    VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage) {
	VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, srcAccess, dstAccess, from, to,
	                          VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image,
	                          {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
	vkCmdPipelineBarrier_(cmd, srcStage, dstStage, 0, 0, NULL, 0, NULL, 1, &b);
}

bool lr_vk_read(uint8_t* rgba, unsigned width, unsigned height) {
	if (!device || !handed.set || !rgba || !width || !height) return false;
	const VkDeviceSize size = (VkDeviceSize) width * height * 4;
	if (!ensure_buffer(size)) return false;
	vkResetCommandBuffer_(cmd, 0);
	VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL};
	vkBeginCommandBuffer_(cmd, &bi);
	const VkImageLayout layout = handed.layout ? handed.layout : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	barrier(handed.image, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
	        VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
	VkBufferImageCopy region = {0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {width, height, 1}};
	vkCmdCopyImageToBuffer_(cmd, handed.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
	barrier(handed.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layout, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT,
	        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
	VkBufferMemoryBarrier hb = {VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT,
	                            VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, buffer, 0, size};
	vkCmdPipelineBarrier_(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL, 1, &hb, 0, NULL);
	vkEndCommandBuffer_(cmd);

	VkCommandBuffer cmds[9];
	uint32_t n = 0;
	for (uint32_t i = 0; i < coreCmdCount; i++) cmds[n++] = coreCmds[i];
	coreCmdCount = 0;
	cmds[n++] = cmd;
	VkPipelineStageFlags stages[8];
	for (uint32_t i = 0; i < handed.waitCount; i++) stages[i] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
	VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, handed.waitCount, handed.waits, stages, n, cmds,
	                   signalNext ? 1u : 0u, signalNext ? &signalNext : NULL};
	pthread_mutex_lock(&queueLock);
	const VkResult r = vkQueueSubmit_(queue, 1, &si, fence);
	pthread_mutex_unlock(&queueLock);
	handed.waitCount = 0; /* (waited once) */
	signalNext = VK_NULL_HANDLE;
	if (r != VK_SUCCESS) return false;
	vkWaitForFences_(device, 1, &fence, VK_TRUE, UINT64_MAX);
	vkResetFences_(device, 1, &fence);
	if (vkInvalidateMappedMemoryRanges_) {
		VkMappedMemoryRange range = {VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, NULL, memory, 0, VK_WHOLE_SIZE};
		vkInvalidateMappedMemoryRanges_(device, 1, &range);
	}
	/* B, G, R, A in memory for the BGRA formats: swapped to R, G, B, A; A set */
	const bool bgra = handed.format == VK_FORMAT_B8G8R8A8_UNORM || handed.format == VK_FORMAT_B8G8R8A8_SRGB;
	const uint8_t* src = mapped;
	const size_t px = (size_t) width * height;
	if (bgra) {
		for (size_t i = 0; i < px; i++) {
			rgba[i * 4] = src[i * 4 + 2];
			rgba[i * 4 + 1] = src[i * 4 + 1];
			rgba[i * 4 + 2] = src[i * 4];
			rgba[i * 4 + 3] = 0xFF;
		}
	} else {
		memcpy(rgba, src, px * 4);
		for (size_t i = 0; i < px; i++) rgba[i * 4 + 3] = 0xFF;
	}
	return true;
}

void lr_vk_destroy(void) {
	if (!device) return;
	if (vkDeviceWaitIdle_) vkDeviceWaitIdle_(device);
	if (buffer) {
		if (mapped && vkUnmapMemory_) vkUnmapMemory_(device, memory);
		vkDestroyBuffer_(device, buffer, NULL);
		vkFreeMemory_(device, memory, NULL);
	}
	if (fence) vkDestroyFence_(device, fence, NULL);
	if (pool) vkDestroyCommandPool_(device, pool, NULL);
	if (ownDevice && vkDestroyDevice_) vkDestroyDevice_(device, NULL);
	/* (a device the core made: its destroy_device, or left for the process's end) */
	else if (negotiation && negotiation->destroy_device) negotiation->destroy_device();
	if (instance && vkDestroyInstance_ && (ownDevice || (negotiation && negotiation->destroy_device))) vkDestroyInstance_(instance, NULL);
	buffer = VK_NULL_HANDLE, memory = VK_NULL_HANDLE, mapped = NULL, bufferSize = 0;
	fence = VK_NULL_HANDLE, pool = VK_NULL_HANDLE, cmd = VK_NULL_HANDLE;
	device = VK_NULL_HANDLE, instance = VK_NULL_HANDLE, gpu = VK_NULL_HANDLE, queue = VK_NULL_HANDLE;
	ownDevice = false;
	memset(&handed, 0, sizeof handed);
	memset(&iface, 0, sizeof iface);
	negotiation = NULL;
}

#endif

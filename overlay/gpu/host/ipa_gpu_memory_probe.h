// SPDX-License-Identifier: GPL-3.0-or-later
// Included by the pinned loader shim. Use the very same physical device that
// the rendering runtime opens, rather than a second instance for measurement.
#include "ipa_gpu_memory_ledger.h"

static pthread_mutex_t memory_lifetime = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t memory_events = PTHREAD_MUTEX_INITIALIZER;
static IpaGpuMemoryLedger memory_ledger;
static uint64_t memory_lost, memory_failures;
static VkPhysicalDevice memory_physical;
static VkInstance memory_instance, memory_creating_instance;
static PFN_vkGetPhysicalDeviceMemoryProperties2 memory_props2;
static PFN_vkDestroyInstance memory_real_destroy;
static PFN_vkCreateDevice memory_real_create;
static uint32_t memory_heap_count;
static int memory_report_active, memory_budget_active, memory_ready;

// Call only before registering a new callback or after its device is gone.
static void memory_reset_ledger(void) {
  pthread_mutex_lock(&memory_events);
  memset(&memory_ledger, 0, sizeof(memory_ledger));
  __atomic_store_n(&memory_lost, 0, __ATOMIC_RELAXED);
  __atomic_store_n(&memory_failures, 0, __ATOMIC_RELAXED);
  pthread_mutex_unlock(&memory_events);
}

static int memory_enabled_here(void) {
  const char* pid = getenv("IPA_GPU_MEMORY_HOST");
  return pid && strtol(pid, NULL, 10) == (long)getpid();
}

static VKAPI_ATTR void VKAPI_CALL memory_callback(
    const VkDeviceMemoryReportCallbackDataEXT* event, void* opaque) {
  (void)opaque;
  if (event->type == VK_DEVICE_MEMORY_REPORT_EVENT_TYPE_ALLOCATION_FAILED_EXT) {
    __atomic_add_fetch(&memory_failures, 1, __ATOMIC_RELAXED);
    return;
  }
  const int add = event->type == VK_DEVICE_MEMORY_REPORT_EVENT_TYPE_ALLOCATE_EXT ||
                  event->type == VK_DEVICE_MEMORY_REPORT_EVENT_TYPE_IMPORT_EXT;
  const int remove = event->type == VK_DEVICE_MEMORY_REPORT_EVENT_TYPE_FREE_EXT ||
                     event->type == VK_DEVICE_MEMORY_REPORT_EVENT_TYPE_UNIMPORT_EXT;
  if (!add && !remove) return;
  if (pthread_mutex_trylock(&memory_events) != 0) {
    __atomic_add_fetch(&memory_lost, 1, __ATOMIC_RELAXED);
    return;
  }
  if (!ipa_gpu_memory_change(&memory_ledger, add, event->memoryObjectId, event->size, event->heapIndex))
    __atomic_add_fetch(&memory_lost, 1, __ATOMIC_RELAXED);
  pthread_mutex_unlock(&memory_events);
}

static void memory_extensions(VkInstance instance, VkPhysicalDevice physical, int* report, int* budget) {
  PFN_vkEnumerateDeviceExtensionProperties enumerate =
      (PFN_vkEnumerateDeviceExtensionProperties)target(instance, "vkEnumerateDeviceExtensionProperties");
  uint32_t count = 0;
  if (!enumerate || enumerate(physical, NULL, &count, NULL) != VK_SUCCESS || !count || count > 4096)
    return;
  VkExtensionProperties* properties = malloc(count * sizeof(*properties));
  if (!properties) return;
  VkResult result = enumerate(physical, NULL, &count, properties);
  if (result == VK_SUCCESS) {
    for (uint32_t i = 0; i < count; ++i) {
      const char* name = properties[i].extensionName;
      if (is_hidden_extension(name)) continue;
      if (!strcmp(name, VK_EXT_DEVICE_MEMORY_REPORT_EXTENSION_NAME)) *report = 1;
      if (!strcmp(name, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)) *budget = 1;
    }
  }
  free(properties);
}

static VKAPI_ATTR VkResult VKAPI_CALL memory_create_device(
    VkPhysicalDevice physical, const VkDeviceCreateInfo* info,
    const VkAllocationCallbacks* alloc, VkDevice* device) {
  // Preserve the existing device verification path, including the PanVK check.
  PFN_vkCreateDevice create = require_panvk ? verify_panvk_create_device : memory_real_create;
  pthread_mutex_lock(&memory_lifetime);
  if (memory_ready) {
    // Only the first render device is enrolled. Do not present a partial ledger
    // as complete if a second logical device is successfully created.
    VkResult result = create(physical, info, alloc, device);
    if (result == VK_SUCCESS && memory_report_active)
      __atomic_add_fetch(&memory_lost, 1, __ATOMIC_RELAXED);
    pthread_mutex_unlock(&memory_lifetime);
    return result;
  }

  VkInstance instance = memory_creating_instance;
  int report = 0, budget = 0;
  memory_extensions(instance, physical, &report, &budget);
  memory_props2 = (PFN_vkGetPhysicalDeviceMemoryProperties2)
      target(instance, "vkGetPhysicalDeviceMemoryProperties2");
  if (!memory_props2)
    memory_props2 = (PFN_vkGetPhysicalDeviceMemoryProperties2)
        target(instance, "vkGetPhysicalDeviceMemoryProperties2KHR");

  VkPhysicalDeviceMemoryProperties2 properties = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2,
  };
  if (memory_props2) memory_props2(physical, &properties);
  memory_heap_count = properties.memoryProperties.memoryHeapCount;
  if (memory_heap_count > IPA_GPU_MEMORY_HEAPS) memory_heap_count = IPA_GPU_MEMORY_HEAPS;

  // Do not replace a caller's pNext objects or install a duplicate feature or
  // callback. In that case use the independent budget path when supported.
  for (const VkBaseInStructure* next = info->pNext; next; next = next->pNext) {
    if (next->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEVICE_MEMORY_REPORT_FEATURES_EXT ||
        next->sType == VK_STRUCTURE_TYPE_DEVICE_DEVICE_MEMORY_REPORT_CREATE_INFO_EXT)
      report = 0;
  }
  VkPhysicalDeviceDeviceMemoryReportFeaturesEXT feature = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEVICE_MEMORY_REPORT_FEATURES_EXT,
  };
  VkPhysicalDeviceFeatures2 features = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &feature,
  };
  if (report) {
    PFN_vkGetPhysicalDeviceFeatures2 get_features =
        (PFN_vkGetPhysicalDeviceFeatures2)target(instance, "vkGetPhysicalDeviceFeatures2");
    if (get_features) get_features(physical, &features);
    report = feature.deviceMemoryReport && memory_heap_count > 0;
  }

  VkDeviceCreateInfo measured = *info;
  VkDeviceDeviceMemoryReportCreateInfoEXT observer = {
      .sType = VK_STRUCTURE_TYPE_DEVICE_DEVICE_MEMORY_REPORT_CREATE_INFO_EXT,
      .pNext = info->pNext, .pfnUserCallback = memory_callback,
  };
  const char** names = NULL;
  if (report && info->enabledExtensionCount < 1024)
    names = malloc(((size_t)info->enabledExtensionCount + 1) * sizeof(*names));
  if (names) {
    int already_enabled = 0;
    for (uint32_t i = 0; i < info->enabledExtensionCount; ++i) {
      names[i] = info->ppEnabledExtensionNames[i];
      if (!strcmp(names[i], VK_EXT_DEVICE_MEMORY_REPORT_EXTENSION_NAME)) already_enabled = 1;
    }
    if (!already_enabled) names[measured.enabledExtensionCount++] = VK_EXT_DEVICE_MEMORY_REPORT_EXTENSION_NAME;
    measured.ppEnabledExtensionNames = names;
    feature.pNext = &observer;
    measured.pNext = &feature;
  }
  int enabled = names != NULL;
  VkResult result = create(physical, enabled ? &measured : info, alloc, device);
  free(names);
  if (enabled && result != VK_SUCCESS) {
    memory_reset_ledger();
    // Diagnostics must not prevent a driver/device that otherwise works from starting.
    enabled = 0;
    result = create(physical, info, alloc, device);
  }
  if (result == VK_SUCCESS) {
    memory_physical = physical;
    memory_instance = instance;
    memory_report_active = enabled;
    memory_budget_active = budget && memory_props2 && memory_heap_count;
    memory_ready = 1;
  }
  pthread_mutex_unlock(&memory_lifetime);
  return result;
}

static VKAPI_ATTR void VKAPI_CALL memory_destroy_instance(
    VkInstance instance, const VkAllocationCallbacks* alloc) {
  pthread_mutex_lock(&memory_lifetime);
  const int tracked = instance == memory_instance;
  if (tracked) {
    memory_ready = 0;
    memory_physical = VK_NULL_HANDLE;
    memory_instance = VK_NULL_HANDLE;
    memory_report_active = 0;
    memory_budget_active = 0;
  }
  memory_real_destroy(instance, alloc);
  // Instance destruction has completed, so callbacks from that instance are over.
  if (tracked) memory_reset_ledger();
  pthread_mutex_unlock(&memory_lifetime);
}

__attribute__((visibility("default"))) int ipa_vk_memory_sample(IpaGpuMemorySample* out) {
  if (!out || pthread_mutex_trylock(&memory_lifetime) != 0) return 0;
  memset(out, 0, sizeof(*out));
  if (memory_ready) {
    out->heaps = memory_heap_count;
    out->failures = __atomic_load_n(&memory_failures, __ATOMIC_RELAXED);
    out->lost = __atomic_load_n(&memory_lost, __ATOMIC_RELAXED);
    if (memory_report_active && !out->lost) {
      if (pthread_mutex_trylock(&memory_events) != 0) {
        pthread_mutex_unlock(&memory_lifetime);
        return 0;
      }
      // A missed callback invalidates a live ledger until the instance is reset.
      out->lost = __atomic_load_n(&memory_lost, __ATOMIC_RELAXED);
      if (!out->lost) {
        out->mode = IPA_GPU_MEMORY_REPORT;
        memcpy(out->used, memory_ledger.used, sizeof(out->used));
      }
      pthread_mutex_unlock(&memory_events);
    }
    if (memory_budget_active) {
      VkPhysicalDeviceMemoryBudgetPropertiesEXT budget = {
          .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT,
      };
      VkPhysicalDeviceMemoryProperties2 properties = {
          .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &budget,
      };
      memory_props2(memory_physical, &properties);
      int valid = properties.memoryProperties.memoryHeapCount == memory_heap_count;
      for (uint32_t i = 0; i < memory_heap_count; ++i)
        if (!budget.heapBudget[i]) valid = 0;
      if (valid) {
        memcpy(out->budget, budget.heapBudget, sizeof(out->budget));
        if (!out->mode) {
          out->mode = IPA_GPU_MEMORY_BUDGET;
          memcpy(out->used, budget.heapUsage, sizeof(out->used));
        }
      }
    }
  }
  pthread_mutex_unlock(&memory_lifetime);
  return 1;
}

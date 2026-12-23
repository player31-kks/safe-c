module;
#include <vulkan/vulkan_core.h>
export module scpp.vulkan;

export namespace scpp::vulkan {
constexpr unsigned header_version = VK_HEADER_VERSION;
__unsafe unsigned loader_version() {
  uint32_t version = 0;
  return vkEnumerateInstanceVersion(&version) == VK_SUCCESS ? version : 0;
}
} // namespace scpp::vulkan

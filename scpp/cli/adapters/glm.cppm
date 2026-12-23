module;
#include <glm/geometric.hpp>
#include <glm/vec3.hpp>
export module scpp.glm;

export namespace scpp::glm {
__unsafe float length(float x, float y, float z) {
  return ::glm::length(::glm::vec3{x, y, z});
}
} // namespace scpp::glm

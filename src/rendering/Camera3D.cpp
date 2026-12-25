#include "rendering/Camera3D.hpp"

#include <algorithm>
#include <cmath>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace gravity {
namespace {

constexpr double kMinZoom = 1.0e-24;  // the observable universe fits
constexpr double kMaxZoom = 10.0;     // 1 px is 10 cm
constexpr double kOrbitPerPixel = 0.4 * PI / 180.0;

}

const glm::dmat3& Camera3D::axes() const {
    const glm::dvec3 angles(rotation, elevation, roll);
    if (angles == cachedAngles_) return cachedAxes_;
    const double c = std::cos(rotation), s = std::sin(rotation), ce = std::cos(elevation), se = std::sin(elevation);
    const glm::dvec3 right(c, s, 0.0), up(-s * se, c * se, ce), toward(s * ce, -c * ce, se);
    const double cr = std::cos(roll), sr = std::sin(roll);
    cachedAxes_ = {cr * right + sr * up, cr * up - sr * right, toward};
    cachedAngles_ = angles;
    return cachedAxes_;
}

glm::dvec3 Camera3D::WorldToView(const glm::dvec3& world) const { return (world - position) * zoom * axes(); }

Camera3D::Point Camera3D::Project(const glm::dvec3& world) const {
    const glm::dvec3 v = WorldToView(world);
    if (!perspective) return {glm::vec2(v), 1.0f, v.z, true};
    const double eye = EyeDistancePx(), ahead = eye - v.z;
    if (!(ahead > 1.0e-7 * eye)) return {glm::vec2(1.0e9f), 0.0f, v.z, false};
    const double scale = eye / ahead;
    return {glm::vec2(glm::dvec2(v) * scale), static_cast<float>(scale), v.z, true};
}

glm::vec2 Camera3D::WorldToScreen(const glm::dvec3& world) const { return ToScreen(Project(world)); }

glm::dvec3 Camera3D::ScreenToWorld(const glm::vec2& screen) const {
    const glm::dmat3& a = axes();
    return position + ((screen.x - 0.5 * viewportWidth) * a[0] + (0.5 * viewportHeight - screen.y) * a[1]) / zoom;
}

glm::dvec3 Camera3D::ScreenToWorld(const glm::vec2& screen, const glm::dvec3& through) const {
    const Point p = Project(through);
    if (!p.inFront) return ScreenToWorld(screen);
    const glm::dvec2 rel(screen.x - 0.5 * viewportWidth, 0.5 * viewportHeight - screen.y);
    const glm::dmat3& a = axes();
    return position + (rel.x / p.scale * a[0] + rel.y / p.scale * a[1] + p.z * a[2]) / zoom;
}

glm::dvec3 Camera3D::Eye() const { return position + Toward() * (viewportHeight * (perspective ? focalLengthMm : 50.0) / 24.0 / zoom); }

glm::dvec3 Camera3D::ScreenToPlane(const glm::vec2& screen, double height) const {
    const glm::dvec3 onView = ScreenToWorld(screen);
    const glm::dvec3 ray = perspective ? onView - Eye() : -Toward();
    const double t = (height - onView.z) / ray.z;
    const glm::dvec3 hit = onView + t * ray;
    const bool ahead = !perspective || t > -1.0;  // the eye is at -1
    const double reach = 20.0 * (viewportWidth + viewportHeight) / zoom;
    if (!ahead || !std::isfinite(t) || !(glm::length(hit - position) < reach)) return onView;
    return {hit.x, hit.y, height};
}

bool Camera3D::IsSphereVisible(const glm::dvec3& centre, double radiusM, double minPx) const {
    const glm::dvec3 v = WorldToView(centre);
    double scale = 1.0;
    if (perspective) {
        const double eye = EyeDistancePx(), ahead = eye - v.z, size = radiusM * zoom;
        if (ahead <= size) return ahead > -size;  // the viewer is inside, or it is behind
        scale = eye / std::sqrt(ahead * ahead - size * size);  // a sphere up close shows more than its own radius
    }
    const double radius = std::max(radiusM * zoom * scale, minPx) + 1.0;  // the soft edge
    return std::abs(v.x) * scale < 0.5 * viewportWidth + radius && std::abs(v.y) * scale < 0.5 * viewportHeight + radius;
}

glm::mat4 Camera3D::GetProjection() const {
    const float halfWidth = 0.5f * static_cast<float>(std::max(viewportWidth, 1));
    const float halfHeight = 0.5f * static_cast<float>(std::max(viewportHeight, 1));
    return glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, -1.0f, 1.0f);
}

float Camera3D::Depth(double z) const {
    const double eye = EyeDistancePx();
    const double depth = eye > 0.0 ? (std::log2(std::max((eye - z) / eye, 1.0e-7)) + 24.0) / 42.0 - 1.0
                                   : std::copysign(std::log2(1.0 + std::abs(z)) / 84.0, -z);
    return static_cast<float>(std::clamp(depth, -0.9999, 0.9999));
}

void Camera3D::PanByScreenDelta(glm::vec2 deltaPx) {
    position += (static_cast<double>(-deltaPx.x) * Right() + static_cast<double>(deltaPx.y) * Up()) / zoom;
}

void Camera3D::OrbitByScreenDelta(glm::vec2 deltaPx) {
    rotation = std::remainder(rotation - deltaPx.x * kOrbitPerPixel, 2.0 * PI);
    elevation = std::clamp(elevation + deltaPx.y * kOrbitPerPixel, -0.5 * PI, 0.5 * PI);
}

void Camera3D::LookAround(double turn, double tilt) {
    const glm::dvec3 eye = Eye();
    rotation = std::remainder(rotation + turn, 2.0 * PI);
    elevation = std::clamp(elevation + tilt, -0.5 * PI, 0.5 * PI);
    position += eye - Eye();
}

void Camera3D::ZoomAtScreenPos(double zoomFactor, glm::vec2 screenPos) {
    if (!std::isfinite(zoomFactor) || zoomFactor <= 0.0) return;
    const double newZoom = std::clamp(zoom * zoomFactor, kMinZoom, kMaxZoom);
    position += (ScreenToWorld(screenPos) - position) * (1.0 - zoom / newZoom);
    zoom = newZoom;
}

void Camera3D::Frame(const glm::dvec3& centre, double radiusM) {
    if (!(radiusM > 0.0) || !std::isfinite(radiusM)) return;
    position = centre;
    double px = 0.42 * std::max(std::min(viewportWidth, viewportHeight), 1);
    // In perspective the near side of the sphere looks larger than its middle.
    if (perspective) px /= std::sqrt(1.0 + px * px / (EyeDistancePx() * EyeDistancePx()));
    zoom = std::clamp(px / radiusM, kMinZoom, kMaxZoom);
}

}

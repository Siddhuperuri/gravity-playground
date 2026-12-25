#pragma once

#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>

#include "physics/Constants.hpp"

namespace gravity {

// Turns around a pivot in the middle of the view. World space is metres with z up from the plane of the orbits.
// Screen space is pixels from the top-left corner with y down.
// "View pixels" are pixels from the pivot: x to the right, y up, z towards the viewer. Things at the pivot's distance
// have the same size with and without perspective.
class Camera3D {
public:
    glm::dvec3 position{0.0, 0.0, 0.0};  // m, the pivot
    double zoom = 1.0e-9;                // pixels per metre at the pivot
    double rotation = 0.0;               // rad; counterclockwise around z, 0 looks from the south (-y)
    double elevation = 0.5 * PI;         // rad above the xy plane; the default looks straight down
    double roll = 0.0;                   // rad
    bool perspective = false;
    double focalLengthMm = 50.0;         // as on a camera with a picture 24 mm high; for perspective
    int viewportWidth = 1280;
    int viewportHeight = 720;

    struct Point {
        glm::vec2 relPx;  // on the screen, from its centre, y up
        float scale;      // drawn size compared with the same thing at the pivot
        double z;         // view pixels towards the viewer
        bool inFront;     // false if it is behind the viewer; the rest is meaningless then
    };
    // Subtract in double before narrowing, so detail survives at astronomical distances.
    Point Project(const glm::dvec3& world) const;
    glm::dvec3 WorldToView(const glm::dvec3& world) const;   // view pixels
    glm::vec2 WorldToScreen(const glm::dvec3& world) const;  // far outside the view if it is behind the viewer
    glm::vec2 ToScreen(const Point& p) const { return {p.relPx.x + 0.5f * viewportWidth, 0.5f * viewportHeight - p.relPx.y}; }

    // The point under the pointer at the depth of the pivot, or of another point.
    glm::dvec3 ScreenToWorld(const glm::vec2& screen) const;
    glm::dvec3 ScreenToWorld(const glm::vec2& screen, const glm::dvec3& through) const;
    // Where the pointer meets the plane z = height. Falls back to the pivot's depth if that is behind or very far away.
    glm::dvec3 ScreenToPlane(const glm::vec2& screen, double height) const;

    // False if a sphere, drawn at least minPx pixels in radius, lies wholly outside the view.
    bool IsSphereVisible(const glm::dvec3& centre, double radiusM, double minPx) const;

    glm::dvec3 Right() const { return axes()[0]; }
    glm::dvec3 Up() const { return axes()[1]; }
    glm::dvec3 Toward() const { return axes()[2]; }  // from the pivot to the viewer
    const glm::dmat3& axes() const;                  // these three as columns
    double EyeDistancePx() const { return perspective ? viewportHeight * focalLengthMm / 24.0 : 0.0; }  // 0 without perspective
    glm::dvec3 Eye() const;  // m; without perspective, where the eye of a 50 mm camera would be

    glm::mat4 GetProjection() const;    // pixels from the centre of the screen to NDC
    float Depth(double viewZ) const;    // NDC, as in project.glsl

    void PanByScreenDelta(glm::vec2 deltaPx);  // the world follows the cursor
    void OrbitByScreenDelta(glm::vec2 deltaPx);
    void LookAround(double turn, double tilt);  // rad, around the eye instead of the pivot
    void ZoomAtScreenPos(double zoomFactor, glm::vec2 screenPos);  // keeps the point under screenPos fixed
    void Frame(const glm::dvec3& centre, double radiusM);          // fits a sphere into the view
    void FollowBody(const glm::dvec3& target) { position = target; }

private:
    // Rendering asks for these thousands of times per frame. Every thread has cameras of its own.
    mutable glm::dvec3 cachedAngles_{1.0e300};
    mutable glm::dmat3 cachedAxes_{1.0};
};

}

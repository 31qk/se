#include "gfx/camera.h"
#include <algorithm>
#include <cmath>

namespace se {

void Camera::rebaseTo(Node* newRef){
    if(!newRef || newRef == ref) return;
    if(ref){
        // World position is (ref + posRelRef). Express it relative to newRef:
        //   posRelNew = (ref - newRef) + posRelRef
        posRelRef = SceneGraph::relativePosition(newRef, ref) + posRelRef;
    }
    ref = newRef;
}

void Camera::update(const InputState& in, double dt, double nearestSurfaceDist){
    // --- Mouse look (yaw/pitch in camera-local axes; optional roll) ---------
    if(in.mouseDX != 0.0 || in.mouseDY != 0.0){
        double yaw   = -in.mouseDX * mouseSens;
        double pitch = -in.mouseDY * mouseSens;
        quat qYaw   = quat::fromAxisAngle(up(),    yaw);
        quat qPitch = quat::fromAxisAngle(right(), pitch);
        orientation = (qYaw * qPitch * orientation).normalized();
    }
    // Roll with Q/E.
    double roll = 0.0;
    if(in.keyDown('Q')) roll -= 1.0;
    if(in.keyDown('E')) roll += 1.0;
    if(roll != 0.0){
        quat qRoll = quat::fromAxisAngle(forward(), roll * 1.5 * dt);
        orientation = (qRoll * orientation).normalized();
    }

    // --- Throttle: wheel scales speed multiplicatively; clamp to scale band --
    if(in.wheel != 0.0) speed *= std::pow(1.25, in.wheel);
    // Auto-scale: never crawl when far, never rocket through a surface when near.
    double maxSpeed = std::max(1.0, nearestSurfaceDist) * 2.0;   // cross gap in ~0.5s
    double minSpeed = 0.1;
    speed = clampd(speed, minSpeed, maxSpeed);

    // --- Translation (6DOF) -------------------------------------------------
    dvec3 move{0,0,0};
    if(in.keyDown('W')) move += forward();
    if(in.keyDown('S')) move -= forward();
    if(in.keyDown('D')) move += right();
    if(in.keyDown('A')) move -= right();
    if(in.keyDown('R') || in.keyDown(VK_SPACE))   move += up();
    if(in.keyDown('F') || in.keyDown(VK_CONTROL)) move -= up();

    // Boost multiplies the throttle but must respect the same anti-tunnel cap,
    // or Shift near a surface can step through the collision shell in one frame.
    double boost = in.keyDown(VK_SHIFT) ? 8.0 : 1.0;
    if(lengthSq(move) > 0.0){
        move = normalize(move) * (std::min(speed * boost, maxSpeed) * dt);
        posRelRef += move;
    }
}

} // namespace se

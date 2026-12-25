#pragma once

#include <string>

#include "astronomy/CelestialTypes.hpp"
#include "physics/PhysicsWorld.hpp"

namespace gravity {

// One-click experiments on whatever scene is open.
enum class WhatIf { Vanish, BlackHole, TwiceAsHeavy, HalfAsHeavy, SecondStar, PassingStar, Stop, Backwards, Count };

// "the Sun vanished", with the names of this scene. Empty if it makes no sense here.
std::string WhatIfText(WhatIf what, const PhysicsWorld& world, const VisualsMap& visuals);
const char* WhatIfHint(WhatIf what);  // what to watch for
// viewRadiusM is how far one can see from the middle: a passing star starts a little outside.
void RunWhatIf(WhatIf what, PhysicsWorld& world, VisualsMap& visuals, double viewRadiusM);

}

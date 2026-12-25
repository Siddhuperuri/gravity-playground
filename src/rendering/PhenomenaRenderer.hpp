#pragma once

#include <vector>

#include "astronomy/PhenomenaManager.hpp"
#include "rendering/Camera3D.hpp"
#include "rendering/Shader.hpp"

namespace gravity {

// Adds the light of supernovae, bursts and waves to the bound HDR target, so bright parts bloom.
class PhenomenaRenderer {
public:
    PhenomenaRenderer();
    void Draw(const std::vector<PhenomenonInstance>& phenomena, const Camera3D& camera);

private:
    Shader shader_;
    GlHandle<GlObject::VertexArray> emptyVao_;
};

}

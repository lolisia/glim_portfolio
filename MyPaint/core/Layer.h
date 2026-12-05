#pragma once

#include "PixelBuffer.h"
#include "Types.h"

#include <cstdint>
#include <memory>
#include <string>

namespace mypaint::core {

struct Layer {
    uint64_t id = 0;
    std::wstring name;
    bool visible = true;
    bool locked = false;
    float opacity = 1.0f; // [0.0f, 1.0f]
    BlendMode blendMode = BlendMode::Normal;
    PixelBuffer buffer;

    std::unique_ptr<Layer> Clone() const;
};

} // namespace mypaint::core

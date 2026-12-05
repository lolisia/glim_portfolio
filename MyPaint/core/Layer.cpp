#include "Layer.h"

namespace mypaint::core {

std::unique_ptr<Layer> Layer::Clone() const {
    auto copy = std::make_unique<Layer>();
    copy->id = id;
    copy->name = name;
    copy->visible = visible;
    copy->locked = locked;
    copy->opacity = opacity;
    copy->blendMode = blendMode;
    copy->buffer = buffer;
    return copy;
}

} // namespace mypaint::core

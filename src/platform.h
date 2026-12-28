#pragma once
#include "model.h"
#include "pluginterfaces/gui/iplugview.h"
#include <functional>
#include <memory>

namespace akf {
// Liefert eine IPlugView (Referenzzaehler 1) oder nullptr
Steinberg::IPlugView* createPlugView (std::shared_ptr<Model> model, std::function<void ()> onChanged);
}

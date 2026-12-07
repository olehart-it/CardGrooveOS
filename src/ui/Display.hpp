#pragma once

#include <M5Cardputer.h>
#include "Scene.hpp"

namespace groove::ui {

class Display {
public:
    bool begin();
    void show(const Scene& scene);
    unsigned changedBands() const { return changed_; }

private:
    M5Canvas strip_{&M5Cardputer.Display};
    std::array<uint64_t, bounds.size() - 1> hashes_{};
    bool first_ = true;
    unsigned changed_ = 0;
};

} // namespace groove::ui

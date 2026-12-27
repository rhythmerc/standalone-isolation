#pragma once

#include "render/gpu_turn.h"
#include "render/level_renderer.h"

#include <cstdio>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace iso {

// The level that is sure to come next, made beside the frames that are drawn until then.
class LevelAhead {
public:
    using Made = std::unique_ptr<LevelRenderer>;
    LevelAhead() = default;
    ~LevelAhead() { finish(); }
    void begin(std::string name, std::function<Made()> make) {
        name_ = std::move(name);
        thread_ = std::thread([this, make = std::move(make)] {
            turns_.follow();
            try { made_ = make(); }
            catch (const std::exception& error) { std::printf("%s ahead: %s\n", name_.c_str(), error.what()); } // (then it is made as it is needed)
            turns_.end();
        });
    }
    void frame() { if (thread_.joinable()) turns_.let(std::chrono::milliseconds(8)); }
    void finish() { if (thread_.joinable()) turns_.let_all(), thread_.join(); }
    void drop() { finish(), made_.reset(); }
    // It, if it is this one; what was made for nothing goes.
    Made take(const std::string& name) {
        finish();
        Made made = std::move(made_);
        if (name != name_) made.reset();
        return made;
    }

private:
    std::string name_;
    std::thread thread_;
    GpuTurns turns_;
    Made made_;
};

} // namespace iso

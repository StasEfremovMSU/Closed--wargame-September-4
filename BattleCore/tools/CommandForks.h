#pragma once

#include "battle/Types.h"
#include <filesystem>

namespace battle::io {

struct CommandForkOptions {
    Tick at_tick{}, horizon{}, scan_width{40};
    size_t max_pairs{8};
    std::string scenario_label, level;
};

Result<size_t> CollectCommandForks(const std::filesystem::path &trace,
                                   const std::filesystem::path &output,
                                   const CommandForkOptions &);
} // namespace battle::io

#pragma once

#include <expected>
#include <string>
#include <format>

namespace Engivix::UI {

/**
 * @brief Modern C++23 Result type aliasing std::expected.
 * 
 * Usage:
 *   Result<int> loadValue() {
 *       if (fail) return std::unexpected("Error message");
 *       return 42;
 *   }
 *
 *   auto res = loadValue();
 *   if (res) { use(*res); }
 *   else { handle(res.error()); }
 */
template<typename T>
using Result = std::expected<T, std::string>;

// Helper for void results (success/fail only)
using EmptyResult = Result<void>;

} // namespace Engivix::UI

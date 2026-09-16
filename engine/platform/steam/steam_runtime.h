#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace metroplex::platform::steam {
inline constexpr std::uint32_t app_id = 5143900;
enum class AchievementState { Unavailable, Locked, Unlocked };

// Optional integration. Initialization/probes are read-only; production
// gameplay must explicitly enable writes before submitting earned bits.
class Runtime {
public:
    Runtime();
    ~Runtime();
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;
    bool start(bool enabled);
    void pump();
    void enable_achievement_writes();
    void submit_achievements(std::uint64_t earned);
    [[nodiscard]] bool connected() const noexcept;
    [[nodiscard]] const std::string& status() const noexcept;
    [[nodiscard]] std::uint32_t achievement_count() const;
    [[nodiscard]] AchievementState achievement_state(std::string_view api_name) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}

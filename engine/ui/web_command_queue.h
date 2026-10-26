#pragma once

#include "engine/ui/web_message_contract.h"
#include <cstddef>
#include <deque>
#include <optional>
#include <utility>

namespace metroplex::ui {

// Owned by the application/UI thread. Both WebView and retained UI ingress use
// validated commands; FIFO order and the existing 512-command bound are shared.
class WebCommandQueue final {
public:
    static constexpr std::size_t capacity = 512U;
    [[nodiscard]] bool push(ValidatedWebCommand command) {
        if (commands_.size() >= capacity) return false;
        commands_.push_back(std::move(command));
        return true;
    }
    [[nodiscard]] std::optional<ValidatedWebCommand> pop() {
        if (commands_.empty()) return {};
        auto command = std::move(commands_.front());
        commands_.pop_front();
        return command;
    }
    [[nodiscard]] std::size_t size() const noexcept { return commands_.size(); }
    void clear() noexcept { commands_.clear(); }
private:
    std::deque<ValidatedWebCommand> commands_;
};

} // namespace metroplex::ui

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace metroplex::ui {

// UTF-8 editing model shared by city-name fields, route names and future
// management forms. The view is kept in code-point boundaries, so backspace
// and cursor movement never split a Japanese or emoji sequence.
class TextInputBuffer final {
public:
    explicit TextInputBuffer(std::string value = {});

    [[nodiscard]] const std::string& value() const noexcept { return value_; }
    [[nodiscard]] std::size_t caret() const noexcept { return caret_; }
    [[nodiscard]] std::size_t anchor() const noexcept { return anchor_; }
    [[nodiscard]] bool has_selection() const noexcept { return caret_ != anchor_; }
    void set_value(std::string value);
    void set_selection(std::size_t anchor, std::size_t caret) noexcept;
    void insert(std::string_view text);
    void backspace();
    void erase_forward();
    void move_left(bool extend = false) noexcept;
    void move_right(bool extend = false) noexcept;
    void move_home(bool extend = false) noexcept;
    void move_end(bool extend = false) noexcept;
    void delete_selection();

private:
    [[nodiscard]] std::size_t previous_boundary(std::size_t offset) const noexcept;
    [[nodiscard]] std::size_t next_boundary(std::size_t offset) const noexcept;
    void normalize_selection() noexcept;

    std::string value_;
    std::size_t anchor_ = 0U;
    std::size_t caret_ = 0U;
};

} // namespace metroplex::ui

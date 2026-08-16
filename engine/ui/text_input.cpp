#include "engine/ui/text_input.h"

#include "engine/ui/font.h"

#include <algorithm>
#include <utility>

namespace metroplex::ui {

TextInputBuffer::TextInputBuffer(std::string value) { set_value(std::move(value)); }

void TextInputBuffer::set_value(std::string value) {
    value_ = std::move(value);
    anchor_ = caret_ = value_.size();
}

void TextInputBuffer::set_selection(std::size_t anchor, std::size_t caret) noexcept {
    anchor_ = std::min(anchor, value_.size());
    caret_ = std::min(caret, value_.size());
    normalize_selection();
}

void TextInputBuffer::normalize_selection() noexcept {
    while (anchor_ > 0U && anchor_ < value_.size() &&
        (static_cast<unsigned char>(value_[anchor_]) & 0xC0U) == 0x80U) --anchor_;
    while (caret_ > 0U && caret_ < value_.size() && (static_cast<unsigned char>(value_[caret_]) & 0xC0U) == 0x80U) --caret_;
}

std::size_t TextInputBuffer::previous_boundary(std::size_t offset) const noexcept {
    if (offset == 0U) return 0U;
    --offset;
    while (offset > 0U && (static_cast<unsigned char>(value_[offset]) & 0xC0U) == 0x80U) --offset;
    return offset;
}

std::size_t TextInputBuffer::next_boundary(std::size_t offset) const noexcept {
    if (offset >= value_.size()) return value_.size();
    ++offset;
    while (offset < value_.size() && (static_cast<unsigned char>(value_[offset]) & 0xC0U) == 0x80U) ++offset;
    return offset;
}

void TextInputBuffer::delete_selection() {
    if (!has_selection()) return;
    const auto first = std::min(anchor_, caret_);
    const auto last = std::max(anchor_, caret_);
    value_.erase(first, last - first);
    anchor_ = caret_ = first;
}

void TextInputBuffer::insert(std::string_view text) {
    delete_selection();
    value_.insert(caret_, text);
    caret_ += text.size();
    normalize_selection();
}

void TextInputBuffer::backspace() {
    if (has_selection()) { delete_selection(); return; }
    const auto previous = previous_boundary(caret_);
    value_.erase(previous, caret_ - previous);
    anchor_ = caret_ = previous;
}

void TextInputBuffer::erase_forward() {
    if (has_selection()) { delete_selection(); return; }
    const auto next = next_boundary(caret_);
    value_.erase(caret_, next - caret_);
}

void TextInputBuffer::move_left(bool extend) noexcept {
    caret_ = previous_boundary(caret_);
    if (!extend) anchor_ = caret_;
}

void TextInputBuffer::move_right(bool extend) noexcept {
    caret_ = next_boundary(caret_);
    if (!extend) anchor_ = caret_;
}

void TextInputBuffer::move_home(bool extend) noexcept {
    caret_ = 0U;
    if (!extend) anchor_ = caret_;
}

void TextInputBuffer::move_end(bool extend) noexcept {
    caret_ = value_.size();
    if (!extend) anchor_ = caret_;
}

} // namespace metroplex::ui

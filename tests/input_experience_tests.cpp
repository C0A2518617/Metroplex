#include "engine/ui/web_message_contract.h"

#include <iostream>
#include <string_view>

namespace {

#define CHECK(expression) do { if (!(expression)) { \
    std::cerr << "input experience check failed: " << #expression << '\n'; return 1; \
} } while (false)

bool valid(std::string_view json) {
    return metroplex::ui::validate_web_message(json).accepted;
}

} // namespace

int main() {
    CHECK(valid(R"({"type":"uiInputCapture","modal":true,"text":false,"pointer":true})"));
    CHECK(valid(R"({"type":"uiInputCapture","modal":false,"text":true,"pointer":false})"));
    CHECK(!valid(R"({"type":"uiInputCapture","modal":true,"text":false})"));
    CHECK(!valid(R"({"type":"uiInputCapture","modal":1,"text":false,"pointer":false})"));
    CHECK(!valid(R"({"type":"uiInputCapture","modal":false,"text":false,"pointer":false,"sidePanel":true})"));
    return 0;
}

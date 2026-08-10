#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>

namespace metroplex::rhi {

enum class Format : std::uint8_t { Unknown, Rgba8Unorm, Bgra8Unorm };

struct Extent2D {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct BufferDesc {
    std::uint64_t size_bytes = 0;
    bool cpu_visible = false;
};

class Buffer {
public:
    virtual ~Buffer() = default;
    [[nodiscard]] virtual std::uint64_t size_bytes() const noexcept = 0;
};

class Texture {
public:
    virtual ~Texture() = default;
    [[nodiscard]] virtual Extent2D extent() const noexcept = 0;
};

class CommandList {
public:
    virtual ~CommandList() = default;
    virtual void begin() = 0;
    virtual void end() = 0;
};

class Pipeline {
public:
    virtual ~Pipeline() = default;
};

class Swapchain {
public:
    virtual ~Swapchain() = default;
    [[nodiscard]] virtual Extent2D extent() const noexcept = 0;
    virtual void present() = 0;
};

class RenderDevice {
public:
    virtual ~RenderDevice() = default;
    [[nodiscard]] virtual std::unique_ptr<Buffer> create_buffer(const BufferDesc& description, std::span<const std::byte> initial_data = {}) = 0;
    virtual void wait_idle() = 0;
    [[nodiscard]] virtual std::string_view backend_name() const noexcept = 0;
};

} // namespace metroplex::rhi

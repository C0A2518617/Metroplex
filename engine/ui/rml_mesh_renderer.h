#pragma once
#include <RmlUi/Core.h>
#include "engine/ui/player_ui_render.h"
#include <filesystem>
#include <unordered_map>

namespace metroplex::ui {
class RmlMeshRenderer final : public Rml::RenderInterface {
    struct Geometry { std::vector<Rml::Vertex> vertices; std::vector<int> indices; };
    struct Texture { int x, y, width, height; };
    std::unordered_map<Rml::CompiledGeometryHandle, Geometry> geometry_;
    std::unordered_map<Rml::TextureHandle, Texture> textures_;
    std::shared_ptr<UiRgbaAtlas> atlas_ = std::make_shared<UiRgbaAtlas>();
    std::filesystem::path directory_;
    std::uintptr_t next_geometry_ = 1, next_texture_ = 1;
    int shelf_x_ = 1, shelf_y_ = 1, shelf_height_ = 0;
    float width_ = 1, height_ = 1;
    bool scissor_enabled_ = false;
    Rml::Rectanglei scissor_;
    Rml::Matrix4f transform_ = Rml::Matrix4f::Identity();
    PlayerUiMesh mesh_;
public:
    explicit RmlMeshRenderer(std::filesystem::path directory);
    void begin(std::uint32_t width, std::uint32_t height);
    [[nodiscard]] const PlayerUiMesh& mesh() const { return mesh_; }
    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex>, Rml::Span<const int>) override;
    void RenderGeometry(Rml::CompiledGeometryHandle, Rml::Vector2f, Rml::TextureHandle) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle handle) override { geometry_.erase(handle); }
    void EnableScissorRegion(bool enable) override { scissor_enabled_ = enable; }
    void SetScissorRegion(Rml::Rectanglei region) override { scissor_ = region; }
    void SetTransform(const Rml::Matrix4f* transform) override { transform_ = transform ? *transform : Rml::Matrix4f::Identity(); }
    Rml::TextureHandle LoadTexture(Rml::Vector2i&, const Rml::String&) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte>, Rml::Vector2i) override;
    void ReleaseTexture(Rml::TextureHandle handle) override { textures_.erase(handle); }
};
} // namespace metroplex::ui

#pragma once
#include "RmlUi_Renderer_DX12.h"

// RmlUi's example texture loader accepts TGA only. Use Windows' image decoder
// for the same PNG/JPEG assets as the existing HUD, including premultiplied alpha.
class ProbeRenderer final : public RenderInterface_DX12 {
public:
    using RenderInterface_DX12::RenderInterface_DX12;
    Rml::TextureHandle LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) override;
};

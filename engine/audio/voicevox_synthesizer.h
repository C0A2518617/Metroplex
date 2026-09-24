#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace metroplex::audio {

// Optional runtime synthesis for station/route names. The fixed announcements
// ship as generated WAV assets, so a synthesis failure never blocks gameplay.
class VoicevoxSynthesizer {
public:
    explicit VoicevoxSynthesizer(std::filesystem::path asset_root);
    ~VoicevoxSynthesizer();
    VoicevoxSynthesizer(const VoicevoxSynthesizer&) = delete;
    VoicevoxSynthesizer& operator=(const VoicevoxSynthesizer&) = delete;
    VoicevoxSynthesizer(VoicevoxSynthesizer&&) noexcept;
    VoicevoxSynthesizer& operator=(VoicevoxSynthesizer&&) noexcept;

    // text is UTF-8; wav receives a complete PCM WAV file.
    bool synthesize(std::string_view text, std::vector<std::uint8_t>& wav,
        std::string* error = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace metroplex::audio

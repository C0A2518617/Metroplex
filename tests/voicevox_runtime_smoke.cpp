#include "engine/audio/voicevox_synthesizer.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {
bool has_riff_wave_header(const std::vector<std::uint8_t>& bytes) {
    return bytes.size() > 44 &&
        std::equal(bytes.begin(), bytes.begin() + 4, "RIFF") &&
        std::equal(bytes.begin() + 8, bytes.begin() + 12, "WAVE");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Expected asset root argument\n";
        return 2;
    }

    std::vector<std::uint8_t> wav;
    std::string error;
    metroplex::audio::VoicevoxSynthesizer missing(std::filesystem::path(argv[1]) / "missing");
    if (missing.synthesize("テスト", wav, &error) || error.empty() || !wav.empty()) {
        std::cerr << "Missing runtime did not fail cleanly\n";
        return 1;
    }
    const auto first_error = error;
    if (missing.synthesize("テスト", wav, &error) || error != first_error) {
        std::cerr << "Missing runtime retry changed failure state\n";
        return 1;
    }

    metroplex::audio::VoicevoxSynthesizer himari(argv[1]);
    error.clear();
    if (!himari.synthesize("ご乗車ありがとうございます。", wav, &error) ||
        !has_riff_wave_header(wav)) {
        std::cerr << "VOICEVOX C API synthesis failed: " << error << '\n';
        return 1;
    }
    std::cout << "VOICEVOX:冥鳴ひまり generated " << wav.size() << " WAV bytes\n";
    return 0;
}

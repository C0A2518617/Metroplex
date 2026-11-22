#include "engine/platform/windows/xaudio2_backend.h"

#include "engine/audio/train_motor_audio.h"

#include <Windows.h>
#include <x3daudio.h>
#include <xaudio2.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <format>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <numbers>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace metroplex::audio {
namespace {

constexpr std::uint32_t motor_sample_rate = 48'000U;
constexpr std::size_t maximum_motor_emitters = 8U;
constexpr std::size_t train_acoustic_layer_count = 7U;

void set_error(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
}

std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes, std::size_t offset) noexcept {
    std::uint32_t value = 0U;
    if (offset + sizeof(value) <= bytes.size())
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

struct WaveData {
    alignas(WAVEFORMATEX) std::array<std::uint8_t, 128U> format{};
    std::size_t format_size = 0U;
    std::vector<std::uint8_t> samples;

    [[nodiscard]] const WAVEFORMATEX* wave_format() const noexcept {
        return reinterpret_cast<const WAVEFORMATEX*>(format.data());
    }
};

constexpr std::array<int, 16U> adpcm_adaptation_table{
    230, 230, 230, 230, 307, 409, 512, 614,
    768, 614, 512, 409, 307, 230, 230, 230};

std::int16_t read_i16(const std::uint8_t* bytes) noexcept {
    std::int16_t value = 0;
    std::memcpy(&value, bytes, sizeof(value));
    return value;
}

bool decode_ms_adpcm(WaveData& wave, std::uint32_t fact_sample_frames,
    const std::filesystem::path& path, std::string* error) {
    const auto* format = wave.wave_format();
    constexpr std::size_t required_format_bytes = 50U;
    if (wave.format_size < required_format_bytes || format->cbSize < 32U ||
        (format->nChannels != 1U && format->nChannels != 2U) ||
        format->wBitsPerSample != 4U) {
        set_error(error, "unsupported Microsoft ADPCM format: " + path.string());
        return false;
    }
    const auto* adpcm = reinterpret_cast<const ADPCMWAVEFORMAT*>(format);
    const std::size_t max_coefs = (wave.format_size - 22U) / sizeof(ADPCMCOEFSET);
    if (adpcm->wNumCoef < 7U || adpcm->wNumCoef > max_coefs || adpcm->wSamplesPerBlock < 2U) {
        set_error(error, "invalid Microsoft ADPCM header: " + path.string());
        return false;
    }

    const std::size_t channels = format->nChannels;
    const std::size_t block_align = format->nBlockAlign;
    const std::size_t header_bytes = channels * 7U;
    if (block_align < header_bytes) {
        set_error(error, "invalid Microsoft ADPCM block size: " + path.string());
        return false;
    }

    std::vector<std::int16_t> decoded;
    const std::size_t block_count = (wave.samples.size() + block_align - 1U) / block_align;
    decoded.reserve(block_count * static_cast<std::size_t>(adpcm->wSamplesPerBlock) * channels);
    for (std::size_t block_offset = 0U; block_offset < wave.samples.size();
         block_offset += block_align) {
        const std::size_t block_bytes = std::min(block_align, wave.samples.size() - block_offset);
        if (block_bytes < header_bytes) break;
        const auto* block = wave.samples.data() + block_offset;
        std::array<std::uint8_t, 2U> predictor{};
        std::array<int, 2U> delta{};
        std::array<int, 2U> sample1{};
        std::array<int, 2U> sample2{};
        for (std::size_t channel = 0U; channel < channels; ++channel) {
            predictor[channel] = block[channel];
            if (predictor[channel] >= adpcm->wNumCoef) {
                set_error(error, "invalid Microsoft ADPCM predictor: " + path.string());
                return false;
            }
            delta[channel] = std::max<int>(
                read_i16(block + channels + channel * 2U), 16);
            sample1[channel] = read_i16(block + channels * 3U + channel * 2U);
            sample2[channel] = read_i16(block + channels * 5U + channel * 2U);
            decoded.push_back(static_cast<std::int16_t>(sample2[channel]));
        }
        for (std::size_t channel = 0U; channel < channels; ++channel)
            decoded.push_back(static_cast<std::int16_t>(sample1[channel]));

        std::size_t frames_in_block = 2U;
        const auto decode_nibble = [&](std::uint8_t nibble, std::size_t channel) {
            const auto coefficient = adpcm->aCoef[predictor[channel]];
            const int signed_nibble = nibble >= 8U ? static_cast<int>(nibble) - 16 : nibble;
            const int prediction = (sample1[channel] * coefficient.iCoef1 +
                sample2[channel] * coefficient.iCoef2) / 256;
            const int sample = std::clamp(prediction + signed_nibble * delta[channel],
                static_cast<int>(std::numeric_limits<std::int16_t>::min()),
                static_cast<int>(std::numeric_limits<std::int16_t>::max()));
            sample2[channel] = sample1[channel];
            sample1[channel] = sample;
            delta[channel] = std::max(
                adpcm_adaptation_table[nibble] * delta[channel] / 256, 16);
            decoded.push_back(static_cast<std::int16_t>(sample));
        };

        for (std::size_t byte_index = header_bytes;
             byte_index < block_bytes && frames_in_block < adpcm->wSamplesPerBlock;
             ++byte_index) {
            const std::uint8_t value = block[byte_index];
            decode_nibble(static_cast<std::uint8_t>(value >> 4U), 0U);
            if (channels == 2U) {
                decode_nibble(static_cast<std::uint8_t>(value & 0x0FU), 1U);
                ++frames_in_block;
            } else {
                ++frames_in_block;
                if (frames_in_block < adpcm->wSamplesPerBlock) {
                    decode_nibble(static_cast<std::uint8_t>(value & 0x0FU), 0U);
                    ++frames_in_block;
                }
            }
        }
    }

    if (fact_sample_frames > 0U) {
        const std::size_t expected_samples = static_cast<std::size_t>(fact_sample_frames) * channels;
        // Some encoders preserve the pre-compression frame count in `fact` even
        // when block rounding produces a few fewer decodable frames. The block
        // stream remains valid; use fact only to remove encoded tail padding.
        if (decoded.size() >= expected_samples) decoded.resize(expected_samples);
    }
    wave.samples.resize(decoded.size() * sizeof(std::int16_t));
    std::memcpy(wave.samples.data(), decoded.data(), wave.samples.size());

    const auto sample_rate = format->nSamplesPerSec;
    std::memset(wave.format.data(), 0, wave.format.size());
    auto* pcm = reinterpret_cast<WAVEFORMATEX*>(wave.format.data());
    pcm->wFormatTag = WAVE_FORMAT_PCM;
    pcm->nChannels = static_cast<WORD>(channels);
    pcm->nSamplesPerSec = sample_rate;
    pcm->wBitsPerSample = 16U;
    pcm->nBlockAlign = static_cast<WORD>(channels * sizeof(std::int16_t));
    pcm->nAvgBytesPerSec = pcm->nSamplesPerSec * pcm->nBlockAlign;
    pcm->cbSize = 0U;
    wave.format_size = sizeof(WAVEFORMATEX);
    return true;
}

std::shared_ptr<WaveData> load_wave_file(const std::filesystem::path& path,
    std::string* error) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) {
        set_error(error, "cannot open wave file: " + path.string());
        return {};
    }
    const auto end = stream.tellg();
    if (end <= 0 || end > static_cast<std::streamoff>(std::numeric_limits<std::uint32_t>::max())) {
        set_error(error, "wave file has invalid size: " + path.string());
        return {};
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(end));
    stream.seekg(0, std::ios::beg);
    stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(end));
    if (!stream || bytes.size() < 12U || std::memcmp(bytes.data(), "RIFF", 4U) != 0 ||
        std::memcmp(bytes.data() + 8U, "WAVE", 4U) != 0) {
        set_error(error, "invalid RIFF/WAVE file: " + path.string());
        return {};
    }

    auto result = std::make_shared<WaveData>();
    std::size_t offset = 12U;
    std::uint32_t fact_sample_frames = 0U;
    bool found_format = false;
    bool found_data = false;
    while (offset + 8U <= bytes.size()) {
        const auto chunk_size = static_cast<std::size_t>(read_u32(bytes, offset + 4U));
        const auto chunk_data = offset + 8U;
        if (chunk_data > bytes.size() || chunk_size > bytes.size() - chunk_data) break;
        if (std::memcmp(bytes.data() + offset, "fmt ", 4U) == 0) {
            if (chunk_size < 16U || chunk_size > result->format.size()) {
                set_error(error, "unsupported wave format chunk: " + path.string());
                return {};
            }
            std::memcpy(result->format.data(), bytes.data() + chunk_data, chunk_size);
            result->format_size = chunk_size;
            found_format = true;
        } else if (std::memcmp(bytes.data() + offset, "data", 4U) == 0) {
            result->samples.assign(bytes.begin() + static_cast<std::ptrdiff_t>(chunk_data),
                bytes.begin() + static_cast<std::ptrdiff_t>(chunk_data + chunk_size));
            found_data = !result->samples.empty();
        } else if (std::memcmp(bytes.data() + offset, "fact", 4U) == 0 && chunk_size >= 4U) {
            fact_sample_frames = read_u32(bytes, chunk_data);
        }
        offset = chunk_data + chunk_size + (chunk_size & 1U);
    }
    if (!found_format || !found_data) {
        set_error(error, "wave file is missing fmt or data: " + path.string());
        return {};
    }
    auto* format = reinterpret_cast<WAVEFORMATEX*>(result->format.data());
    if (result->format_size == 16U) format->cbSize = 0U;
    if (format->nChannels == 0U || format->nSamplesPerSec == 0U ||
        format->nBlockAlign == 0U) {
        set_error(error, "wave format is invalid: " + path.string());
        return {};
    }
    if (format->wFormatTag == WAVE_FORMAT_ADPCM &&
        !decode_ms_adpcm(*result, fact_sample_frames, path, error)) return {};
    return result;
}

std::vector<std::int16_t> make_motor_wave(bool regenerative) {
    std::vector<std::int16_t> result(motor_sample_rate);
    constexpr float reference_hz = 55.0F;
    for (std::size_t index = 0U; index < result.size(); ++index) {
        const float phase = 2.0F * std::numbers::pi_v<float> * reference_hz *
            static_cast<float>(index) / static_cast<float>(motor_sample_rate);
        const float sample = regenerative ?
            0.48F * std::sin(phase) + 0.24F * std::sin(phase * 3.0F + 0.4F) +
                0.13F * std::sin(phase * 7.0F) :
            0.55F * std::sin(phase) + 0.22F * std::sin(phase * 2.0F) +
                0.11F * std::sin(phase * 6.0F + 0.2F);
        result[index] = static_cast<std::int16_t>(std::clamp(sample, -0.95F, 0.95F) * 32767.0F);
    }
    return result;
}

std::vector<std::int16_t> make_fallback_rail_joint_wave() {
    constexpr std::size_t sample_count =
        static_cast<std::size_t>(motor_sample_rate * 0.420F);
    std::vector<std::int16_t> result(sample_count);
    for (std::size_t index = 0U; index < result.size(); ++index) {
        const float seconds = static_cast<float>(index) /
            static_cast<float>(motor_sample_rate);
        const float envelope = std::exp(-seconds * 17.0F);
        const float sample = envelope *
            (0.54F * std::sin(2.0F * std::numbers::pi_v<float> * 83.0F * seconds) +
                0.28F * std::sin(2.0F * std::numbers::pi_v<float> * 166.0F * seconds) +
                0.12F * std::sin(2.0F * std::numbers::pi_v<float> * 332.0F * seconds));
        result[index] = static_cast<std::int16_t>(
            std::clamp(sample, -0.90F, 0.90F) * 32767.0F);
    }
    return result;
}

std::vector<std::int16_t> make_rolling_wave() {
    std::vector<std::int16_t> result(motor_sample_rate);
    std::uint32_t random = 0x4D455452U;
    float low = 0.0F;
    float lower = 0.0F;
    for (std::size_t index = 0U; index < result.size(); ++index) {
        random = random * 1664525U + 1013904223U;
        const float white = static_cast<float>(random & 0x00FFFFFFU) /
            static_cast<float>(0x007FFFFFU) - 1.0F;
        low += 0.055F * (white - low);
        lower += 0.012F * (low - lower);
        const float seconds = static_cast<float>(index) /
            static_cast<float>(motor_sample_rate);
        const float joint_phase = std::fmod(seconds * 4.0F, 1.0F);
        const float joint_envelope = std::exp(-joint_phase * 24.0F);
        // Start each wheel-joint impulse at a zero crossing. The old cosine
        // reset jumped from almost zero to full scale four times per second,
        // which was heard as digital popping rather than rail impact.
        const float joint_time = joint_phase * 0.25F;
        const float joint_impact = joint_envelope *
            (0.72F * std::sin(2.0F * std::numbers::pi_v<float> * 86.0F * joint_time) +
                0.28F * std::sin(2.0F * std::numbers::pi_v<float> * 172.0F * joint_time));
        // A loop-safe modal wheel/rail spectrum now carries the layer.  The
        // old band-passed random signal dominated this voice and read as radio
        // static rather than steel rolling on rail.
        const float wheel_rotation =
            0.42F * std::sin(2.0F * std::numbers::pi_v<float> * 38.0F * seconds) +
            0.25F * std::sin(2.0F * std::numbers::pi_v<float> * 76.0F * seconds + 0.18F) +
            0.16F * std::sin(2.0F * std::numbers::pi_v<float> * 152.0F * seconds + 0.43F) +
            0.09F * std::sin(2.0F * std::numbers::pi_v<float> * 304.0F * seconds);
        const float rail_ring =
            0.62F * std::sin(2.0F * std::numbers::pi_v<float> * 211.0F * seconds + 0.31F) +
            0.28F * std::sin(2.0F * std::numbers::pi_v<float> * 422.0F * seconds + 0.12F) +
            0.10F * std::sin(2.0F * std::numbers::pi_v<float> * 633.0F * seconds);
        const float load_modulation = 0.82F + 0.18F *
            std::sin(2.0F * std::numbers::pi_v<float> * 3.0F * seconds);
        const float seam = std::clamp(std::min(seconds, 1.0F - seconds) / 0.02F,
            0.0F, 1.0F);
        const float sample = std::clamp(
            wheel_rotation * load_modulation * 0.28F + rail_ring * 0.13F +
                (low - lower) * 0.075F * seam + joint_impact * 0.035F,
            -0.9F, 0.9F);
        result[index] = static_cast<std::int16_t>(sample * 32767.0F);
    }
    return result;
}

std::vector<std::int16_t> make_aerodynamic_wave() {
    std::vector<std::int16_t> result(motor_sample_rate);
    std::uint32_t random = 0x57494E44U;
    float broad = 0.0F;
    float slow = 0.0F;
    for (std::size_t index = 0U; index < result.size(); ++index) {
        random = random * 1664525U + 1013904223U;
        const float white = static_cast<float>(random & 0x00FFFFFFU) /
            static_cast<float>(0x007FFFFFU) - 1.0F;
        broad += 0.022F * (white - broad);
        slow += 0.0025F * (broad - slow);
        const float seconds = static_cast<float>(index) /
            static_cast<float>(motor_sample_rate);
        const float gust = 0.78F + 0.22F *
            std::sin(2.0F * std::numbers::pi_v<float> * seconds);
        const float body_pressure =
            0.65F * std::sin(2.0F * std::numbers::pi_v<float> * 17.0F * seconds) +
            0.35F * std::sin(2.0F * std::numbers::pi_v<float> * 34.0F * seconds + 0.2F);
        const float seam = std::clamp(std::min(seconds, 1.0F - seconds) / 0.02F,
            0.0F, 1.0F);
        const float sample = std::clamp(
            ((broad - slow) * 0.24F + body_pressure * 0.055F) * gust * seam,
            -0.9F, 0.9F);
        result[index] = static_cast<std::int16_t>(sample * 32767.0F);
    }
    return result;
}

} // namespace

struct XAudio2Backend::Impl {
    struct Voice {
        IXAudio2SourceVoice* source = nullptr;
        AudioAssetId asset = AudioAssetId::None;
        std::shared_ptr<WaveData> wave;
        AudioWorldPosition position{};
        AudioWorldPosition velocity{};
        float base_frequency_ratio = 1.0F;
        float gain = 1.0F;
        bool loop = false;
        bool spatial = false;
        bool doppler = true;
        float spatial_curve_distance = 420.0F;

        ~Voice() { if (source != nullptr) source->DestroyVoice(); }
    };

    struct MotorVoice {
        std::uint64_t key = 0U;
        std::array<IXAudio2SourceVoice*, train_acoustic_layer_count> sources{};
        float previous_speed = 0.0F;
        float acceleration = 0.0F;
        float joint_distance_metres = 0.0F;
        std::array<float, train_acoustic_layer_count> gains{};
        std::array<float, train_acoustic_layer_count> ratios{{
            1.0F, 1.0F, 1.0F, 1.0F, 1.0F, 1.0F, 1.0F}};
        std::uint32_t inactive_updates = 0U;
        bool has_previous_speed = false;

        ~MotorVoice() {
            for (auto*& source : sources) {
                if (source != nullptr) source->DestroyVoice();
                source = nullptr;
            }
        }
    };

    struct EngineCallback final : IXAudio2EngineCallback {
        std::atomic<bool> critical_error{false};
        void STDMETHODCALLTYPE OnProcessingPassStart() noexcept override {}
        void STDMETHODCALLTYPE OnProcessingPassEnd() noexcept override {}
        void STDMETHODCALLTYPE OnCriticalError(HRESULT) noexcept override {
            critical_error.store(true, std::memory_order_relaxed);
        }
    } engine_callback;

    explicit Impl(AudioRuntime& value) : runtime(value) {
        HRESULT status = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(status)) owns_com_initialization = true;
        else if (status != RPC_E_CHANGED_MODE) {
            error = std::format("CoInitializeEx failed (0x{:08X})",
                static_cast<std::uint32_t>(status));
            return;
        }
        status = XAudio2Create(&engine, 0U, XAUDIO2_DEFAULT_PROCESSOR);
        if (FAILED(status)) {
            error = std::format("XAudio2Create failed (0x{:08X})",
                static_cast<std::uint32_t>(status));
            return;
        }
        (void)engine->RegisterForCallbacks(&engine_callback);
        status = engine->CreateMasteringVoice(&master);
        if (FAILED(status)) {
            error = std::format("CreateMasteringVoice failed (0x{:08X})",
                static_cast<std::uint32_t>(status));
            engine->UnregisterForCallbacks(&engine_callback);
            engine->Release();
            engine = nullptr;
            return;
        }
        XAUDIO2_VOICE_DETAILS details{};
        master->GetVoiceDetails(&details);
        output_channels = std::max(details.InputChannels, 1U);
        DWORD channel_mask = 0U;
        status = master->GetChannelMask(&channel_mask);
        if (FAILED(status) || channel_mask == 0U) channel_mask = SPEAKER_STEREO;
        X3DAudioInitialize(channel_mask, X3DAUDIO_SPEED_OF_SOUND, x3d);

        motor_format.wFormatTag = WAVE_FORMAT_PCM;
        motor_format.nChannels = 1U;
        motor_format.nSamplesPerSec = motor_sample_rate;
        motor_format.wBitsPerSample = 16U;
        motor_format.nBlockAlign = 2U;
        motor_format.nAvgBytesPerSec = motor_sample_rate * motor_format.nBlockAlign;
        motor_format.cbSize = 0U;
        motor_buffers[0] = make_motor_wave(false);
        motor_buffers[1] = make_motor_wave(true);
        motor_buffers[2] = make_rolling_wave();
        motor_buffers[3] = make_aerodynamic_wave();
        motor_buffers[4] = make_fallback_rail_joint_wave();
        motor_buffers[5].assign(motor_sample_rate, std::int16_t{0});
        motor_buffers[6].assign(motor_sample_rate, std::int16_t{0});
        const auto load_recorded_layer = [&](AudioAssetId asset,
                                             std::size_t layer) {
            const auto* clip = runtime.find(static_cast<AudioClipId>(asset));
            if (clip == nullptr || clip->source_path.empty() ||
                layer >= motor_buffers.size()) return;
            std::string ignored;
            const auto wave = load_wave_file(clip->source_path, &ignored);
            if (wave != nullptr) {
                const auto* format = wave->wave_format();
                if (format->wFormatTag == WAVE_FORMAT_PCM &&
                    format->nChannels == 1U &&
                    format->nSamplesPerSec == motor_sample_rate &&
                    format->wBitsPerSample == 16U &&
                    wave->samples.size() % sizeof(std::int16_t) == 0U) {
                    motor_buffers[layer].resize(
                        wave->samples.size() / sizeof(std::int16_t));
                    std::memcpy(motor_buffers[layer].data(), wave->samples.data(),
                        wave->samples.size());
                }
            }
        };
        load_recorded_layer(AudioAssetId::TrainRailJoint, 4U);
        load_recorded_layer(AudioAssetId::TrainRunningBed, 5U);
        load_recorded_layer(AudioAssetId::TrainBridgeBed, 6U);
        start_preload();
    }

    ~Impl() {
        stop_preload.store(true);
        if (preload_thread.joinable()) preload_thread.join();
        crossing_voices.clear();
        approach_chime_voice = nullptr;
        motors.clear();
        voices.clear();
        if (master != nullptr) master->DestroyVoice();
        if (engine != nullptr) {
            engine->UnregisterForCallbacks(&engine_callback);
            engine->StopEngine();
            engine->Release();
        }
        if (owns_com_initialization) CoUninitialize();
    }

    [[nodiscard]] bool ready() const noexcept {
        return engine != nullptr && master != nullptr &&
            !engine_callback.critical_error.load(std::memory_order_relaxed);
    }

    std::shared_ptr<WaveData> wave_for(const std::filesystem::path& path,
        std::string* output_error) {
        const auto key = path.wstring();
        {
            const std::lock_guard lock(wave_mutex);
            const auto found = wave_cache.find(key);
            if (found != wave_cache.end()) return found->second;
        }
        auto wave = load_wave_file(path, output_error);
        if (wave) {
            const std::lock_guard lock(wave_mutex);
            // A preload may have finished the same file meanwhile; share that copy.
            wave = wave_cache.emplace(key, wave).first->second;
        }
        return wave;
    }

    // Decoding long ADPCM ambience/music on first use stalled the render thread for ~40 ms.
    // Snapshot registered clip paths on the main thread to avoid racing AudioRuntime::clips_,
    // then warm every clip off-thread; wave_for still loads synchronously on a miss.
    void start_preload() {
        std::vector<std::filesystem::path> preload_paths;
        preload_paths.reserve(runtime.clips().size());
        for (const auto& clip : runtime.clips()) {
            if (!clip.source_path.empty()) preload_paths.push_back(clip.source_path);
        }
        preload_thread = std::thread([this, paths = std::move(preload_paths)] {
            for (const auto& path : paths) {
                if (stop_preload.load()) return;
                std::string ignored;
                (void)wave_for(path, &ignored);
            }
        });
    }

    void collect_finished() {
        voices.erase(std::remove_if(voices.begin(), voices.end(), [](const auto& voice) {
            if (voice->loop || voice->source == nullptr) return false;
            XAUDIO2_VOICE_STATE state{};
            voice->source->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            return state.BuffersQueued == 0U;
        }), voices.end());
    }

    void apply_spatial(IXAudio2SourceVoice* source, const AudioWorldPosition& position,
        const AudioWorldPosition& velocity, float base_frequency_ratio,
        float curve_distance, bool use_doppler = true) noexcept {
        if (!ready() || source == nullptr || output_channels == 0U) return;
        X3DAUDIO_EMITTER emitter{};
        emitter.ChannelCount = 1U;
        emitter.CurveDistanceScaler = curve_distance;
        // X3DAudio's default volume curve stays at full gain all the way to
        // CurveDistanceScaler. Treat that distance as the audible range here:
        // nearby sources remain clear and distant city sounds fall away.
        std::array<X3DAUDIO_DISTANCE_CURVE_POINT, 5U> volume_points{{
            {0.0F, 1.0F}, {0.03F, 1.0F}, {0.12F, 0.65F},
            {0.35F, 0.25F}, {1.0F, 0.0F}}};
        X3DAUDIO_DISTANCE_CURVE volume_curve{
            volume_points.data(), static_cast<UINT32>(volume_points.size())};
        emitter.pVolumeCurve = &volume_curve;
        emitter.DopplerScaler = use_doppler ? 1.0F : 0.0F;
        emitter.Position = {position.x, position.y, position.z};
        emitter.Velocity = {velocity.x, velocity.y, velocity.z};
        emitter.OrientFront = {0.0F, 0.0F, 1.0F};
        emitter.OrientTop = {0.0F, 1.0F, 0.0F};
        std::vector<float> matrix(output_channels, 0.0F);
        X3DAUDIO_DSP_SETTINGS dsp{};
        dsp.SrcChannelCount = 1U;
        dsp.DstChannelCount = output_channels;
        dsp.pMatrixCoefficients = matrix.data();
        const auto calculation_flags = X3DAUDIO_CALCULATE_MATRIX |
            X3DAUDIO_CALCULATE_LPF_DIRECT |
            (use_doppler ? X3DAUDIO_CALCULATE_DOPPLER : 0U);
        X3DAudioCalculate(x3d, &listener, &emitter, calculation_flags,
            &dsp);
        const float dx = position.x - listener.Position.x;
        const float dy = position.y - listener.Position.y;
        const float dz = position.z - listener.Position.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (output_channels == 2U) {
            // Preserve a small crossfeed for every point source and make the
            // cab's near-field traction source mostly centred. Hard panning at
            // a near-zero radius made alternating ears disappear frame to frame.
            const float centre = std::sqrt(std::max(0.0F,
                (matrix[0] * matrix[0] + matrix[1] * matrix[1]) * 0.5F));
            const float near_field = 1.0F - std::clamp(distance / 14.0F, 0.0F, 1.0F);
            const float centre_blend = 0.14F + near_field * 0.72F;
            matrix[0] = std::lerp(matrix[0], centre, centre_blend);
            matrix[1] = std::lerp(matrix[1], centre, centre_blend);
        }
        (void)source->SetOutputMatrix(master, 1U, output_channels, matrix.data());
        (void)source->SetFrequencyRatio(std::clamp(
            base_frequency_ratio * (!use_doppler || distance < 14.0F ?
                1.0F : dsp.DopplerFactor),
            XAUDIO2_MIN_FREQ_RATIO, 8.0F));
        XAUDIO2_FILTER_PARAMETERS filter{};
        filter.Type = LowPassFilter;
        filter.Frequency = std::clamp(2.0F * std::sin(
            std::numbers::pi_v<float> / 6.0F * dsp.LPFDirectCoefficient), 0.0F, 1.0F);
        filter.OneOverQ = 1.0F;
        (void)source->SetFilterParameters(&filter);
    }

    Voice* create_asset_voice(AudioAssetId asset, float gain, bool force_loop,
        const AudioEvent* event, std::string* output_error) {
        if (!ready()) {
            set_error(output_error, error.empty() ? "XAudio2 is unavailable" : error);
            return nullptr;
        }
        const auto* clip = runtime.find(static_cast<AudioClipId>(asset));
        if (clip == nullptr) {
            set_error(output_error, "audio asset is not registered");
            return nullptr;
        }
        if (clip->source_path.empty()) return nullptr;
        auto wave = wave_for(clip->source_path, output_error);
        if (!wave) return nullptr;

        const bool spatial = (event != nullptr && event->spatial) || clip->spatial;
        auto voice = std::make_unique<Voice>();
        voice->asset = asset;
        voice->wave = std::move(wave);
        voice->loop = force_loop || clip->loop;
        voice->spatial = spatial && voice->wave->wave_format()->nChannels == 1U;
        voice->gain = std::clamp(gain * clip->volume, 0.0F, 1.0F);
        voice->base_frequency_ratio = std::clamp(clip->pitch *
            (event == nullptr ? 1.0F : event->pitch), 0.125F, 8.0F);
        if (event != nullptr && event->world_position) voice->position = *event->world_position;
        const UINT32 flags = voice->spatial ? XAUDIO2_VOICE_USEFILTER : 0U;
        // Ambient and music loops do not need pitch shifting; spatial effects
        // retain enough headroom for Doppler without widening every source voice.
        const float maximum_frequency_ratio = std::max(
            voice->base_frequency_ratio, voice->spatial ? 4.0F : 1.0F);
        HRESULT status = engine->CreateSourceVoice(&voice->source,
            voice->wave->wave_format(), flags, maximum_frequency_ratio);
        if (FAILED(status)) {
            set_error(output_error, std::format("CreateSourceVoice failed (0x{:08X})",
                static_cast<std::uint32_t>(status)));
            return nullptr;
        }
        XAUDIO2_BUFFER buffer{};
        buffer.AudioBytes = static_cast<UINT32>(voice->wave->samples.size());
        buffer.pAudioData = voice->wave->samples.data();
        buffer.Flags = voice->loop ? 0U : XAUDIO2_END_OF_STREAM;
        buffer.LoopCount = voice->loop ? XAUDIO2_LOOP_INFINITE : 0U;
        status = voice->source->SubmitSourceBuffer(&buffer);
        if (FAILED(status)) {
            set_error(output_error, std::format("SubmitSourceBuffer failed (0x{:08X})",
                static_cast<std::uint32_t>(status)));
            return nullptr;
        }
        (void)voice->source->SetVolume(voice->gain);
        if (voice->spatial)
            apply_spatial(voice->source, voice->position, voice->velocity,
                voice->base_frequency_ratio, voice->spatial_curve_distance);
        else
            (void)voice->source->SetFrequencyRatio(voice->base_frequency_ratio);
        status = voice->source->Start();
        if (FAILED(status)) {
            set_error(output_error, std::format("Start source voice failed (0x{:08X})",
                static_cast<std::uint32_t>(status)));
            return nullptr;
        }
        auto* result = voice.get();
        voices.push_back(std::move(voice));
        return result;
    }

    Voice* loop_voice(AudioAssetId asset) noexcept {
        const auto found = std::find_if(voices.begin(), voices.end(), [asset](const auto& voice) {
            return voice->loop && voice->asset == asset;
        });
        return found == voices.end() ? nullptr : found->get();
    }

    void set_loop_gain(AudioAssetId asset, float gain) noexcept {
        auto* voice = loop_voice(asset);
        if (voice == nullptr && gain > 0.001F) {
            std::string ignored;
            voice = create_asset_voice(asset, 0.0F, true, nullptr, &ignored);
        }
        if (voice != nullptr) {
            const auto* clip = runtime.find(static_cast<AudioClipId>(asset));
            const float clip_volume = clip == nullptr ? 1.0F : clip->volume;
            voice->gain = std::clamp(gain * clip_volume, 0.0F, 1.0F);
            (void)voice->source->SetVolume(voice->gain);
        }
    }

    void set_music_voice_gain(Voice* voice, float bus_gain) noexcept {
        if (voice == nullptr || voice->source == nullptr) return;
        const auto* clip = runtime.find(static_cast<AudioClipId>(voice->asset));
        voice->gain = std::clamp(bus_gain *
            (clip == nullptr ? 1.0F : clip->volume), 0.0F, 1.0F);
        (void)voice->source->SetVolume(voice->gain);
    }

    void advance_music_fade(float delta_seconds) noexcept {
        if (music_paused) return;
        if (!music_fade.active) return;
        if (std::isfinite(delta_seconds) && delta_seconds > 0.0F)
            music_fade.elapsed += std::min(delta_seconds, 0.25F);
        const float fade_out = music_fade.fade_out_seconds <= 0.0F ? 1.0F :
            std::clamp(music_fade.elapsed / music_fade.fade_out_seconds, 0.0F, 1.0F);
        const float fade_in_elapsed = music_fade.crossfade ? music_fade.elapsed :
            std::max(0.0F, music_fade.elapsed - music_fade.fade_out_seconds);
        const float fade_in = music_fade.fade_in_seconds <= 0.0F ?
            (music_fade.crossfade ||
                music_fade.elapsed >= music_fade.fade_out_seconds ? 1.0F : 0.0F) :
            std::clamp(fade_in_elapsed / music_fade.fade_in_seconds, 0.0F, 1.0F);
        if (music_fade.previous != nullptr) {
            music_fade.previous->gain = std::clamp(
                music_fade.previous_start_gain * (1.0F - fade_out), 0.0F, 1.0F);
            (void)music_fade.previous->source->SetVolume(music_fade.previous->gain);
        }
        set_music_voice_gain(music_fade.current, music_target_gain * fade_in);
        if (fade_out < 1.0F || fade_in < 1.0F) return;
        auto* finished = music_fade.previous;
        music_fade = {};
        if (finished != nullptr)
            voices.erase(std::remove_if(voices.begin(), voices.end(),
                [finished](const auto& voice) { return voice.get() == finished; }), voices.end());
    }

    MotorVoice* create_motor_voice(std::uint64_t key) noexcept {
        if (!ready()) return nullptr;
        auto motor = std::make_unique<MotorVoice>();
        motor->key = key;
        for (std::size_t layer = 0U; layer < motor->sources.size(); ++layer) {
            HRESULT status = engine->CreateSourceVoice(&motor->sources[layer], &motor_format,
                XAUDIO2_VOICE_USEFILTER, 8.0F);
            if (FAILED(status)) return nullptr;
            XAUDIO2_BUFFER buffer{};
            buffer.AudioBytes = static_cast<UINT32>(motor_buffers[layer].size() * sizeof(std::int16_t));
            buffer.pAudioData = reinterpret_cast<const BYTE*>(motor_buffers[layer].data());
            buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
            status = motor->sources[layer]->SubmitSourceBuffer(&buffer);
            if (FAILED(status)) return nullptr;
            (void)motor->sources[layer]->SetVolume(0.0F);
            status = motor->sources[layer]->Start();
            if (FAILED(status)) return nullptr;
        }
        auto* result = motor.get();
        motors.emplace(key, std::move(motor));
        return result;
    }

    AudioRuntime& runtime;
    bool owns_com_initialization = false;
    IXAudio2* engine = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    std::uint32_t output_channels = 0U;
    X3DAUDIO_HANDLE x3d{};
    X3DAUDIO_LISTENER listener{};
    AudioWorldPosition previous_listener_position{};
    bool listener_initialized = false;
    bool previous_listener_motion_was_physical = false;
    AudioSettings settings{};
    AmbientMix ambient{};
    std::string error;
    std::unordered_map<std::wstring, std::shared_ptr<WaveData>> wave_cache;
    std::mutex wave_mutex;
    std::thread preload_thread;
    std::atomic<bool> stop_preload{false};
    std::vector<std::unique_ptr<Voice>> voices;
    std::unordered_map<std::uint64_t, std::unique_ptr<MotorVoice>> motors;
    std::unordered_map<std::uint64_t, Voice*> crossing_voices;
    Voice* approach_chime_voice = nullptr;
    std::uint64_t approach_chime_key = 0U;
    WAVEFORMATEX motor_format{};
    std::array<std::vector<std::int16_t>, train_acoustic_layer_count> motor_buffers;
    AudioAssetId current_music = AudioAssetId::None;
    struct MusicFade {
        Voice* previous = nullptr;
        Voice* current = nullptr;
        float previous_start_gain = 0.0F;
        float elapsed = 0.0F;
        float fade_out_seconds = 0.0F;
        float fade_in_seconds = 0.0F;
        bool crossfade = true;
        bool active = false;
    } music_fade{};
    float music_target_gain = 1.0F;
    bool music_paused = false;
};

XAudio2Backend::XAudio2Backend(AudioRuntime& runtime) noexcept {
    try {
        impl_ = std::make_unique<Impl>(runtime);
    } catch (...) {
        impl_.reset();
    }
}

XAudio2Backend::~XAudio2Backend() = default;

bool XAudio2Backend::play(const AudioPlaybackRequest& request, std::string* error) {
    if (!impl_) {
        set_error(error, "XAudio2 backend allocation failed");
        return false;
    }
    impl_->collect_finished();
    const auto* clip = impl_->runtime.find(static_cast<AudioClipId>(request.asset));
    if (clip != nullptr && clip->source_path.empty()) return true;
    return impl_->create_asset_voice(request.asset, request.effective_gain, false,
        &request.event, error) != nullptr;
}

bool XAudio2Backend::transition_music(AudioAssetId asset,
    const MusicTransition& transition, std::string* error) {
    if (!impl_) {
        set_error(error, "XAudio2 backend allocation failed");
        return false;
    }
    const auto* clip = impl_->runtime.find(static_cast<AudioClipId>(asset));
    const bool silent_asset = clip != nullptr && clip->source_path.empty();
    if (impl_->current_music == asset && !impl_->music_fade.active &&
        (silent_asset || impl_->loop_voice(asset) != nullptr)) {
        set_music_gain(transition.gain);
        set_ambient_mix(impl_->ambient);
        return true;
    }
    if (impl_->music_fade.active && impl_->music_fade.previous != nullptr) {
        auto* superseded = impl_->music_fade.previous;
        impl_->voices.erase(std::remove_if(impl_->voices.begin(), impl_->voices.end(),
            [superseded](const auto& voice) { return voice.get() == superseded; }),
            impl_->voices.end());
    }
    impl_->music_fade = {};
    auto* previous = impl_->loop_voice(impl_->current_music);
    auto* current = silent_asset ? nullptr :
        impl_->create_asset_voice(asset, 0.0F, true, nullptr, error);
    if (!silent_asset && current == nullptr) return false;
    impl_->current_music = asset;
    impl_->music_target_gain = std::clamp(transition.gain, 0.0F, 1.0F);
    impl_->music_fade = {previous, current,
        previous == nullptr ? 0.0F : previous->gain, 0.0F,
        static_cast<float>(transition.fade_out_ms) / 1000.0F,
        static_cast<float>(transition.fade_in_ms) / 1000.0F,
        transition.crossfade, true};
    impl_->advance_music_fade(0.0F);
    set_ambient_mix(impl_->ambient);
    return true;
}

void XAudio2Backend::set_ambient_mix(const AmbientMix& mix) noexcept {
    if (!impl_) return;
    impl_->ambient = mix;
    const float bus = impl_->settings.muted ? 0.0F :
        impl_->settings.master * impl_->settings.ambient;
    const auto* music_clip = (!impl_->settings.muted && !impl_->music_paused &&
        impl_->settings.music > 0.001F)
        ? impl_->runtime.find(static_cast<AudioClipId>(impl_->current_music))
        : nullptr;
    const auto ambient_gain = [&](AudioAssetId ambient_asset, float raw_gain) noexcept {
        if (music_clip != nullptr && !music_clip->source_path.empty()) {
            const auto* amb_clip = impl_->runtime.find(static_cast<AudioClipId>(ambient_asset));
            if (amb_clip != nullptr && amb_clip->source_path == music_clip->source_path)
                return 0.0F;
        }
        return raw_gain;
    };
    const float density = std::clamp(mix.density, 0.0F, 1.0F);
    const float quiet = std::clamp(1.0F - density * 2.0F, 0.0F, 1.0F);
    const float road = std::clamp(1.0F - std::abs(density - 0.5F) * 2.0F, 0.0F, 1.0F);
    const float metropolis = std::clamp((density - 0.45F) / 0.55F, 0.0F, 1.0F);
    impl_->set_loop_gain(AudioAssetId::AmbientResidential,
        ambient_gain(AudioAssetId::AmbientResidential, bus * quiet * 0.72F));
    impl_->set_loop_gain(AudioAssetId::AmbientCityRoad,
        ambient_gain(AudioAssetId::AmbientCityRoad, bus * road * 0.68F));
    impl_->set_loop_gain(AudioAssetId::AmbientMetropolis,
        ambient_gain(AudioAssetId::AmbientMetropolis, bus * metropolis * 0.64F));
    impl_->set_loop_gain(AudioAssetId::AmbientIndustrial,
        ambient_gain(AudioAssetId::AmbientIndustrial,
            bus * std::clamp(mix.industrial, 0.0F, 1.0F) * 0.45F));
    impl_->set_loop_gain(AudioAssetId::AmbientWaterfront,
        ambient_gain(AudioAssetId::AmbientWaterfront,
            bus * std::clamp(mix.waterfront, 0.0F, 1.0F) * 0.48F));
    impl_->set_loop_gain(AudioAssetId::TrafficBed,
        bus * std::clamp(mix.traffic, 0.0F, 1.0F) * 0.80F);
    impl_->set_loop_gain(AudioAssetId::AmbientRailStation,
        ambient_gain(AudioAssetId::AmbientRailStation,
            bus * std::clamp(mix.rail, 0.0F, 1.0F) * 0.40F));
}

void XAudio2Backend::set_settings(const AudioSettings& settings) noexcept {
    if (!impl_) return;
    impl_->settings = settings;
    if (impl_->master != nullptr)
        (void)impl_->master->SetVolume(settings.muted ? 0.0F : 1.0F);
    set_music_gain(impl_->music_target_gain);
    set_ambient_mix(impl_->ambient);
}

void XAudio2Backend::set_music_paused(bool paused) noexcept {
    if (!impl_) return;
    impl_->music_paused = paused;
    for (const auto& voice : impl_->voices) {
        const auto* clip = impl_->runtime.find(static_cast<AudioClipId>(voice->asset));
        if (!clip || clip->category != AudioCategory::Music || !voice->source) continue;
        if (paused) (void)voice->source->Stop();
        else (void)voice->source->Start();
    }
    set_ambient_mix(impl_->ambient);
}

void XAudio2Backend::set_music_gain(float gain) noexcept {
    if (!impl_) return;
    const float previous_target = impl_->music_target_gain;
    impl_->music_target_gain = std::isfinite(gain) ?
        std::clamp(gain, 0.0F, 1.0F) : 0.0F;
    if (impl_->music_fade.active) {
        if (previous_target > 0.0001F)
            impl_->music_fade.previous_start_gain *=
                impl_->music_target_gain / previous_target;
        impl_->advance_music_fade(0.0F);
    }
    else impl_->set_music_voice_gain(impl_->loop_voice(impl_->current_music),
        impl_->music_target_gain);
}

std::size_t XAudio2Backend::active_voice_count() const noexcept {
    if (!impl_) return 0U;
    impl_->collect_finished();
    return impl_->voices.size() + impl_->motors.size() * train_acoustic_layer_count;
}

std::size_t XAudio2Backend::active_voice_count(AudioAssetId asset) const noexcept {
    if (!impl_) return 0U;
    impl_->collect_finished();
    return static_cast<std::size_t>(std::count_if(impl_->voices.begin(), impl_->voices.end(),
        [asset](const auto& voice) { return voice->asset == asset; }));
}

void XAudio2Backend::update_listener(float x, float y, float z, float yaw_radians,
    float frame_delta_seconds, bool physical_listener_motion) noexcept {
    if (!impl_ || !impl_->ready() || !std::isfinite(x) || !std::isfinite(y) ||
        !std::isfinite(z) || !std::isfinite(yaw_radians)) return;
    const AudioWorldPosition position{x, y, z};
    AudioWorldPosition velocity{};
    // In the city view a camera pan is a UI operation, not physical travel.
    // Only the train cab contributes listener velocity to Doppler.
    if (physical_listener_motion && impl_->previous_listener_motion_was_physical &&
        impl_->listener_initialized && std::isfinite(frame_delta_seconds) &&
        frame_delta_seconds > 0.0001F) {
        const float inverse_delta = 1.0F / frame_delta_seconds;
        velocity = {(position.x - impl_->previous_listener_position.x) * inverse_delta,
            (position.y - impl_->previous_listener_position.y) * inverse_delta,
            (position.z - impl_->previous_listener_position.z) * inverse_delta};
        const float speed_squared = velocity.x * velocity.x + velocity.y * velocity.y +
            velocity.z * velocity.z;
        if (speed_squared > 100.0F * 100.0F) velocity = {};
    }
    impl_->previous_listener_position = position;
    impl_->listener_initialized = true;
    impl_->previous_listener_motion_was_physical = physical_listener_motion;
    impl_->listener.Position = {position.x, position.y, position.z};
    impl_->listener.Velocity = {velocity.x, velocity.y, velocity.z};
    impl_->listener.OrientFront = {std::sin(yaw_radians), 0.0F, std::cos(yaw_radians)};
    impl_->listener.OrientTop = {0.0F, 1.0F, 0.0F};
    impl_->collect_finished();
    impl_->advance_music_fade(frame_delta_seconds);
    for (const auto& voice : impl_->voices) {
        if (voice->spatial)
            impl_->apply_spatial(voice->source, voice->position, voice->velocity,
                voice->base_frequency_ratio, voice->spatial_curve_distance,
                voice->doppler);
    }
}

void XAudio2Backend::update_train_motors(std::span<const TrainMotorEmitter> emitters,
    float simulation_delta_seconds, float motor_gain) noexcept {
    if (!impl_ || !impl_->ready()) return;
    motor_gain = std::isfinite(motor_gain) ? std::clamp(motor_gain, 0.0F, 4.0F) : 1.0F;
    struct Candidate { const TrainMotorEmitter* emitter = nullptr; float distance_squared = 0.0F; };
    std::vector<Candidate> candidates;
    candidates.reserve(emitters.size());
    for (const auto& emitter : emitters) {
        if (emitter.key == 0U || !std::isfinite(emitter.position.x) ||
            !std::isfinite(emitter.position.y) || !std::isfinite(emitter.position.z) ||
            !std::isfinite(emitter.speed_metres_per_second)) continue;
        const float dx = emitter.position.x - impl_->listener.Position.x;
        const float dy = emitter.position.y - impl_->listener.Position.y;
        const float dz = emitter.position.z - impl_->listener.Position.z;
        candidates.push_back({&emitter, dx * dx + dy * dy + dz * dz});
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const auto& left, const auto& right) {
        return left.distance_squared < right.distance_squared;
    });
    if (candidates.size() > maximum_motor_emitters) candidates.resize(maximum_motor_emitters);
    std::unordered_set<std::uint64_t> active;
    active.reserve(candidates.size());
    for (const auto& candidate : candidates) {
        const auto& emitter = *candidate.emitter;
        active.insert(emitter.key);
        auto found = impl_->motors.find(emitter.key);
        auto* motor = found == impl_->motors.end() ? nullptr : found->second.get();
        if (motor == nullptr) motor = impl_->create_motor_voice(emitter.key);
        if (motor == nullptr) continue;
        motor->inactive_updates = 0U;
        if (motor->has_previous_speed && std::isfinite(simulation_delta_seconds) &&
            simulation_delta_seconds > 0.0001F) {
            const float measured = (emitter.speed_metres_per_second - motor->previous_speed) /
                simulation_delta_seconds;
            motor->acceleration += 0.35F * (std::clamp(measured, -3.0F, 3.0F) -
                motor->acceleration);
        }
        if (simulation_delta_seconds > 0.0001F || !motor->has_previous_speed) {
            motor->previous_speed = emitter.speed_metres_per_second;
            motor->has_previous_speed = true;
        }
        const auto acoustic = simulate_train_motor_acoustics({
            emitter.speed_metres_per_second, motor->acceleration, emitter.motor_cars,
            emitter.dwelling, emitter.signal_held, emitter.on_bridge},
            {.maximum_speed_metres_per_second = std::max(
                emitter.maximum_speed_metres_per_second, 1.0F)});
        const float effects_bus = impl_->settings.muted ? 0.0F :
            impl_->settings.master * impl_->settings.effects;
        // The railway bed is intentionally audible from the platform as well
        // as the cab. The owner-recorded clickety cue supplies the discrete
        // non-continuous-rail joint; retain only a little synthesized texture.
        const std::array target_gains{
            acoustic.traction_gain * 1.65F * motor_gain,
            acoustic.regenerative_gain * 1.55F * motor_gain,
            acoustic.rolling_gain * 1.35F,
            acoustic.aerodynamic_gain * 1.20F,
            acoustic.rail_joint_gain * 0.25F,
            acoustic.recorded_running_gain * 1.30F,
            acoustic.recorded_bridge_gain * 1.25F};
        const std::array target_ratios{acoustic.motor_frequency_ratio,
            acoustic.motor_frequency_ratio * 1.035F, acoustic.rolling_frequency_ratio,
            acoustic.aerodynamic_frequency_ratio,
            acoustic.rail_joint_frequency_ratio,
            acoustic.recorded_bed_frequency_ratio,
            acoustic.recorded_bed_frequency_ratio};
        const AudioWorldPosition velocity{
            std::cos(emitter.heading_radians) * emitter.speed_metres_per_second, 0.0F,
            std::sin(emitter.heading_radians) * emitter.speed_metres_per_second};
        // Traditional 25 m rail lengths produce a joint at roughly each
        // section boundary. Integrate travelled distance instead of replaying
        // the 340 ms recording as an unrealistic speed-pitched continuous bed.
        if (!emitter.dwelling && !emitter.signal_held &&
            emitter.speed_metres_per_second > 0.5F &&
            std::isfinite(simulation_delta_seconds) &&
            simulation_delta_seconds > 0.0F) {
            motor->joint_distance_metres += emitter.speed_metres_per_second *
                std::min(simulation_delta_seconds, 0.5F);
            if (motor->joint_distance_metres >= 25.0F) {
                motor->joint_distance_metres = std::fmod(motor->joint_distance_metres, 25.0F);
                auto event = make_audio_event(AudioEventType::TrainPass);
                event.world_position = emitter.position;
                std::string ignored;
                (void)impl_->create_asset_voice(AudioAssetId::TrainClickety,
                    0.80F * effects_bus, false, &event, &ignored);
            }
        }
        for (std::size_t layer = 0U; layer < motor->sources.size(); ++layer) {
            // Pose data advances at 20 Hz while audio is presented every frame.
            // Slewing gain and pitch prevents a new simulation pose or nearest-
            // emitter ranking change from becoming a discontinuity in the waveform.
            motor->gains[layer] += 0.16F * (target_gains[layer] - motor->gains[layer]);
            motor->ratios[layer] += 0.12F * (target_ratios[layer] - motor->ratios[layer]);
            (void)motor->sources[layer]->SetVolume(std::clamp(
                motor->gains[layer] * effects_bus,
                0.0F, 1.0F));
            impl_->apply_spatial(motor->sources[layer], emitter.position, velocity,
                motor->ratios[layer], 560.0F);
        }
    }
    for (auto iterator = impl_->motors.begin(); iterator != impl_->motors.end();) {
        if (active.contains(iterator->first)) {
            ++iterator;
            continue;
        }
        auto& motor = *iterator->second;
        ++motor.inactive_updates;
        float loudest = 0.0F;
        for (std::size_t layer = 0U; layer < motor.sources.size(); ++layer) {
            motor.gains[layer] *= 0.72F;
            loudest = std::max(loudest, motor.gains[layer]);
            (void)motor.sources[layer]->SetVolume(std::clamp(motor.gains[layer] *
                (impl_->settings.muted ? 0.0F : impl_->settings.master *
                    impl_->settings.effects), 0.0F, 1.0F));
        }
        if (motor.inactive_updates >= 45U && loudest < 0.0005F)
            iterator = impl_->motors.erase(iterator);
        else
            ++iterator;
    }
}

void XAudio2Backend::update_train_approach_chimes(
    std::span<const TrainApproachChime> chimes) noexcept {
    if (!impl_ || !impl_->ready()) return;
    const TrainApproachChime* closest = nullptr;
    float closest_distance_squared = 320.0F * 320.0F;
    for (const auto& chime : chimes) {
        if (chime.key == 0U) continue;
        const float dx = chime.position.x - impl_->listener.Position.x;
        const float dy = chime.position.y - impl_->listener.Position.y;
        const float dz = chime.position.z - impl_->listener.Position.z;
        const float distance_squared = dx * dx + dy * dy + dz * dz;
        if (distance_squared < closest_distance_squared) {
            closest_distance_squared = distance_squared;
            closest = &chime;
        }
    }
    const auto next_key = closest == nullptr ? 0U : closest->key;
    if (impl_->approach_chime_key != next_key) {
        auto* old_voice = impl_->approach_chime_voice;
        if (old_voice != nullptr) {
            impl_->voices.erase(std::remove_if(impl_->voices.begin(), impl_->voices.end(),
                [old_voice](const auto& voice) { return voice.get() == old_voice; }),
                impl_->voices.end());
        }
        impl_->approach_chime_voice = nullptr;
        impl_->approach_chime_key = next_key;
        if (closest != nullptr) {
            auto event = make_audio_event(AudioEventType::TrainPass);
            event.world_position = closest->position;
            std::string ignored;
            const float effects_bus = impl_->settings.muted ? 0.0F :
                impl_->settings.master * impl_->settings.effects;
            impl_->approach_chime_voice = impl_->create_asset_voice(
                AudioAssetId::RailApproachChime, 0.78F * effects_bus,
                true, &event, &ignored);
            if (impl_->approach_chime_voice != nullptr) {
                impl_->approach_chime_voice->spatial_curve_distance = 270.0F;
                impl_->approach_chime_voice->doppler = false;
            }
        }
    }
    if (closest != nullptr && impl_->approach_chime_voice != nullptr) {
        auto* voice = impl_->approach_chime_voice;
        voice->position = closest->position;
        const float effects_bus = impl_->settings.muted ? 0.0F :
            impl_->settings.master * impl_->settings.effects;
        const auto* clip = impl_->runtime.find(static_cast<AudioClipId>(
            AudioAssetId::RailApproachChime));
        (void)voice->source->SetVolume(std::clamp(0.78F * effects_bus *
            (clip == nullptr ? 1.0F : clip->volume), 0.0F, 1.0F));
        impl_->apply_spatial(voice->source, voice->position, {},
            voice->base_frequency_ratio, voice->spatial_curve_distance, false);
    }
}

void XAudio2Backend::update_level_crossings(
    std::span<const LevelCrossingAudioEmitter> emitters) noexcept {
    if (!impl_ || !impl_->ready()) return;
    // Only the closest active crossing is audible. Several identical warning
    // loops starting together used to comb-filter, while listener Doppler gave
    // each one a different pitch and turned the warning into a dissonant chord.
    std::uint64_t audible_key = 0U;
    float closest_distance_squared = std::numeric_limits<float>::max();
    for (const auto& emitter : emitters) {
        if (emitter.key == 0U || !emitter.active ||
            !std::isfinite(emitter.position.x) ||
            !std::isfinite(emitter.position.y) ||
            !std::isfinite(emitter.position.z)) continue;
        const float dx = emitter.position.x - impl_->listener.Position.x;
        const float dy = emitter.position.y - impl_->listener.Position.y;
        const float dz = emitter.position.z - impl_->listener.Position.z;
        const float distance_squared = dx * dx + dy * dy + dz * dz;
        if (distance_squared < closest_distance_squared) {
            closest_distance_squared = distance_squared;
            audible_key = emitter.key;
        }
    }
    std::unordered_set<std::uint64_t> present;
    present.reserve(emitters.size());
    const auto* clip = impl_->runtime.find(static_cast<AudioClipId>(AudioAssetId::LevelCrossing));
    const float clip_volume = clip == nullptr ? 1.0F : clip->volume;
    const float effects_bus = impl_->settings.muted ? 0.0F :
        impl_->settings.master * impl_->settings.effects;
    for (const auto& emitter : emitters) {
        if (emitter.key == 0U || !std::isfinite(emitter.position.x) ||
            !std::isfinite(emitter.position.y) || !std::isfinite(emitter.position.z)) continue;
        present.insert(emitter.key);
        auto found = impl_->crossing_voices.find(emitter.key);
        auto* voice = found == impl_->crossing_voices.end() ? nullptr : found->second;
        const bool audible = emitter.active && emitter.key == audible_key;
        if (voice == nullptr && audible) {
            auto event = make_audio_event(AudioEventType::TrainPass);
            event.category = AudioCategory::Transport;
            event.spatial = true;
            event.world_position = emitter.position;
            std::string ignored;
            voice = impl_->create_asset_voice(AudioAssetId::LevelCrossing, 0.0F, true,
                &event, &ignored);
            if (voice != nullptr) {
                // A cab should not hear every active crossing across the city.
                // The former 620 m curve masked the train's own rail texture
                // for most of the route even after nearest-emitter selection.
                voice->spatial_curve_distance = 155.0F;
                voice->doppler = false;
                impl_->crossing_voices[emitter.key] = voice;
            }
        }
        if (voice == nullptr) continue;
        voice->position = emitter.position;
        const float target = audible ? effects_bus * clip_volume * 0.58F : 0.0F;
        voice->gain += (audible ? 0.18F : 0.38F) * (target - voice->gain);
        if (!audible && voice->gain < 0.001F) {
            impl_->crossing_voices.erase(emitter.key);
            impl_->voices.erase(std::remove_if(impl_->voices.begin(), impl_->voices.end(),
                [voice](const auto& item) { return item.get() == voice; }),
                impl_->voices.end());
            continue;
        }
        (void)voice->source->SetVolume(std::clamp(voice->gain, 0.0F, 1.0F));
        impl_->apply_spatial(voice->source, voice->position, {},
            voice->base_frequency_ratio, voice->spatial_curve_distance, false);
    }
    for (auto it = impl_->crossing_voices.begin(); it != impl_->crossing_voices.end(); ) {
        if (present.contains(it->first)) {
            ++it;
            continue;
        }
        auto* voice = it->second;
        if (voice == nullptr) {
            it = impl_->crossing_voices.erase(it);
            continue;
        }
        voice->gain *= 0.72F;
        if (voice->gain < 0.001F) {
            it = impl_->crossing_voices.erase(it);
            impl_->voices.erase(std::remove_if(impl_->voices.begin(), impl_->voices.end(),
                [voice](const auto& item) { return item.get() == voice; }),
                impl_->voices.end());
            continue;
        }
        (void)voice->source->SetVolume(std::clamp(voice->gain, 0.0F, 1.0F));
        ++it;
    }
}

bool XAudio2Backend::ready() const noexcept { return impl_ && impl_->ready(); }

const std::string& XAudio2Backend::initialization_error() const noexcept {
    static const std::string allocation_error = "XAudio2 backend allocation failed";
    return impl_ ? impl_->error : allocation_error;
}

} // namespace metroplex::audio

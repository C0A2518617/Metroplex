#include "engine/audio/voicevox_synthesizer.h"

#include <bit>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#include "third_party/voicevox/voicevox_core.h"
#endif

namespace metroplex::audio {

struct VoicevoxSynthesizer::Impl {
    explicit Impl(std::filesystem::path root) : asset_root(std::move(root)) {}
    std::filesystem::path asset_root;
#ifdef _WIN32
    HMODULE module = nullptr;
    const VoicevoxOnnxruntime* onnx = nullptr;
    OpenJtalkRc* jtalk = nullptr;
    ::VoicevoxSynthesizer* synthesizer = nullptr;
    VoicevoxVoiceModelFile* model = nullptr;
    bool initialization_attempted = false;
    bool initialized = false;
    std::string initialization_error;

    decltype(&voicevox_make_default_load_onnxruntime_options) make_onnx_options = nullptr;
    decltype(&voicevox_onnxruntime_load_once) load_onnx = nullptr;
    decltype(&voicevox_open_jtalk_rc_new) new_jtalk = nullptr;
    decltype(&voicevox_open_jtalk_rc_delete) delete_jtalk = nullptr;
    decltype(&voicevox_make_default_initialize_options) make_init_options = nullptr;
    decltype(&voicevox_synthesizer_new) new_synthesizer = nullptr;
    decltype(&voicevox_synthesizer_delete) delete_synthesizer = nullptr;
    decltype(&voicevox_voice_model_file_open) open_model = nullptr;
    decltype(&voicevox_voice_model_file_delete) delete_model = nullptr;
    decltype(&voicevox_make_default_load_voice_model_options) make_model_options = nullptr;
    decltype(&voicevox_synthesizer_load_voice_model) load_model = nullptr;
    decltype(&voicevox_make_default_tts_options) make_tts_options = nullptr;
    decltype(&voicevox_synthesizer_tts) tts = nullptr;
    decltype(&voicevox_wav_free) free_wav = nullptr;
    decltype(&voicevox_error_result_to_message) error_message = nullptr;

    template<class T>
    bool bind(T& target, const char* name, std::string* error) {
        target = std::bit_cast<T>(GetProcAddress(module, name));
        if (target) return true;
        if (error) *error = std::string("VOICEVOX export missing: ") + name;
        return false;
    }

    bool checked(VoicevoxResultCode code, const char* operation, std::string* error) const {
        if (code == VOICEVOX_RESULT_OK) return true;
        if (error) *error = std::string(operation) + ": " +
            (error_message ? error_message(code) : "VOICEVOX error");
        return false;
    }

    bool initialize(std::string* error) {
        if (initialized) return true;
        if (initialization_attempted) {
            if (error) *error = initialization_error;
            return false;
        }
        initialization_attempted = true;
        std::string status;
        const auto complete = [&](bool success) {
            initialized = success;
            if (!success) {
                initialization_error = status;
                if (error) *error = initialization_error;
            }
            return success;
        };
        const auto root = asset_root / "voicevox";
        const auto dll = root / "c_api" / "lib" / "voicevox_core.dll";
        const auto onnx_path = root / "onnxruntime" / "lib" / "voicevox_onnxruntime.dll";
        const auto dict = root / "dict" / "open_jtalk_dic_utf_8-1.11";
        const auto vvm = root / "models" / "vvms" / "1.vvm";
        if (!std::filesystem::is_regular_file(dll) || !std::filesystem::is_regular_file(onnx_path) ||
            !std::filesystem::is_directory(dict) || !std::filesystem::is_regular_file(vvm)) {
            status = "VOICEVOX runtime files are missing from assets/voicevox";
            return complete(false);
        }
        module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module) {
            status = "Could not load VOICEVOX Core DLL";
            return complete(false);
        }
#define VV_BIND(member, name) if (!bind(member, name, &status)) return complete(false)
        VV_BIND(make_onnx_options, "voicevox_make_default_load_onnxruntime_options");
        VV_BIND(load_onnx, "voicevox_onnxruntime_load_once");
        VV_BIND(new_jtalk, "voicevox_open_jtalk_rc_new");
        VV_BIND(delete_jtalk, "voicevox_open_jtalk_rc_delete");
        VV_BIND(make_init_options, "voicevox_make_default_initialize_options");
        VV_BIND(new_synthesizer, "voicevox_synthesizer_new");
        VV_BIND(delete_synthesizer, "voicevox_synthesizer_delete");
        VV_BIND(open_model, "voicevox_voice_model_file_open");
        VV_BIND(delete_model, "voicevox_voice_model_file_delete");
        VV_BIND(make_model_options, "voicevox_make_default_load_voice_model_options");
        VV_BIND(load_model, "voicevox_synthesizer_load_voice_model");
        VV_BIND(make_tts_options, "voicevox_make_default_tts_options");
        VV_BIND(tts, "voicevox_synthesizer_tts");
        VV_BIND(free_wav, "voicevox_wav_free");
        VV_BIND(error_message, "voicevox_error_result_to_message");
#undef VV_BIND
        const auto onnx_u8 = onnx_path.u8string();
        const std::string onnx_name(reinterpret_cast<const char*>(onnx_u8.data()), onnx_u8.size());
        auto onnx_options = make_onnx_options();
        onnx_options.filename = onnx_name.c_str();
        if (!checked(load_onnx(onnx_options, &onnx), "Load ONNX Runtime", &status)) return complete(false);
        const auto dict_u8 = dict.u8string();
        if (!checked(new_jtalk(reinterpret_cast<const char*>(dict_u8.c_str()), &jtalk),
                "Open JTalk dictionary", &status)) return complete(false);
        auto init_options = make_init_options();
        init_options.acceleration_mode = VOICEVOX_ACCELERATION_MODE_CPU;
        if (!checked(new_synthesizer(onnx, jtalk, init_options, &synthesizer),
                "Create VOICEVOX synthesizer", &status)) return complete(false);
        const auto model_u8 = vvm.u8string();
        if (!checked(open_model(reinterpret_cast<const char*>(model_u8.c_str()), &model),
                "Open Himari model", &status)) return complete(false);
        if (!checked(load_model(synthesizer, model, make_model_options()),
                "Load Himari model", &status)) return complete(false);
        return complete(true);
    }

    ~Impl() {
        if (model && delete_model) delete_model(model);
        if (synthesizer && delete_synthesizer) delete_synthesizer(synthesizer);
        if (jtalk && delete_jtalk) delete_jtalk(jtalk);
        if (module) FreeLibrary(module);
    }
#endif
};

VoicevoxSynthesizer::VoicevoxSynthesizer(std::filesystem::path asset_root)
    : impl_(std::make_unique<Impl>(std::move(asset_root))) {}
VoicevoxSynthesizer::~VoicevoxSynthesizer() = default;
VoicevoxSynthesizer::VoicevoxSynthesizer(VoicevoxSynthesizer&&) noexcept = default;
VoicevoxSynthesizer& VoicevoxSynthesizer::operator=(VoicevoxSynthesizer&&) noexcept = default;

bool VoicevoxSynthesizer::synthesize(std::string_view text, std::vector<std::uint8_t>& wav,
    std::string* error) {
    wav.clear();
#ifdef _WIN32
    if (!impl_) {
        if (error) *error = "VOICEVOX synthesizer was moved from";
        return false;
    }
    if (!impl_->initialize(error)) return false;
    if (text.empty()) {
        if (error) *error = "VOICEVOX text is empty";
        return false;
    }
    const std::string terminated(text);
    uintptr_t size = 0;
    std::uint8_t* data = nullptr;
    if (!impl_->checked(impl_->tts(impl_->synthesizer, terminated.c_str(), 14,
            impl_->make_tts_options(), &size, &data), "Synthesize Himari voice", error)) return false;
    if (!data || !size) {
        if (error) *error = "VOICEVOX returned an empty WAV";
        return false;
    }
    wav.assign(data, data + size);
    impl_->free_wav(data);
    return true;
#else
    (void)text;
    if (error) *error = "VOICEVOX runtime is only shipped for Windows x64";
    return false;
#endif
}

} // namespace metroplex::audio

"""Generate the three fixed rail announcements with VOICEVOX:冥鳴ひまり.

Use the pinned official Windows x64 runtime under assets_source/voicevox.
The generated PCM WAV files are committed as ordinary game audio assets.
"""

from __future__ import annotations

import argparse
import ctypes
import io
import struct
import wave
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_RUNTIME = ROOT / "assets_source" / "voicevox"
DEFAULT_OUTPUT = ROOT / "assets_source" / "audio" / "rail"

ANNOUNCEMENTS = {
    "voice_approach.wav": "まもなく、ホームに電車が参ります。あぶないですから、黄色い点状ブロックの内側に下がってお待ちください。",
    "voice_boarding.wav": "ご乗車ありがとうございます。",
    "voice_door_closing.wav": "ドアが閉まります。ご注意ください。",
}


class LoadOnnxruntimeOptions(ctypes.Structure):
    _fields_ = [("filename", ctypes.c_char_p)]


class InitializeOptions(ctypes.Structure):
    _fields_ = [("acceleration_mode", ctypes.c_int), ("cpu_num_threads", ctypes.c_uint16)]


class LoadVoiceModelOptions(ctypes.Structure):
    _fields_ = [("on_existing", ctypes.c_int)]


class TtsOptions(ctypes.Structure):
    _fields_ = [("enable_interrogative_upspeak", ctypes.c_bool)]


def _bind(dll, name, restype, *argtypes):
    function = getattr(dll, name)
    function.restype = restype
    function.argtypes = argtypes
    return function


def _check(value: int, step: str) -> None:
    if value != 0:
        raise RuntimeError(f"VOICEVOX {step} failed: result={value}")


def _pcm16_mono(wav_bytes: bytes) -> bytes:
    with wave.open(io.BytesIO(wav_bytes), "rb") as source:
        channels, width, rate, count = source.getparams()[:4]
        frames = source.readframes(count)
    if width != 2 or channels not in (1, 2):
        raise RuntimeError(f"Unexpected VOICEVOX output: {channels} channels, {width * 8} bits")
    if channels == 2:
        samples = struct.iter_unpack("<hh", frames)
        frames = b"".join(struct.pack("<h", (left + right) // 2) for left, right in samples)
    if rate != 48_000:
        # VOICEVOX currently emits 24 kHz PCM. Integer sample duplication keeps
        # the exact synthesized waveform and avoids an extra third-party tool.
        if rate != 24_000:
            raise RuntimeError(f"Unexpected VOICEVOX sample rate: {rate}")
        frames = b"".join(sample + sample for (sample,) in struct.iter_unpack("2s", frames))
    output = io.BytesIO()
    with wave.open(output, "wb") as target:
        target.setnchannels(1)
        target.setsampwidth(2)
        target.setframerate(48_000)
        target.writeframes(frames)
    return output.getvalue()


def generate(runtime: Path, output: Path) -> None:
    core_path = runtime / "c_api" / "lib" / "voicevox_core.dll"
    onnx_path = runtime / "onnxruntime" / "lib" / "voicevox_onnxruntime.dll"
    dictionary_path = runtime / "dict" / "open_jtalk_dic_utf_8-1.11"
    model_path = runtime / "models" / "vvms" / "1.vvm"
    for path in (core_path, onnx_path, dictionary_path, model_path):
        if not path.exists():
            raise FileNotFoundError(f"Missing VOICEVOX component: {path}")

    core = ctypes.WinDLL(str(core_path))
    make_onnx_options = _bind(core, "voicevox_make_default_load_onnxruntime_options", LoadOnnxruntimeOptions)
    load_onnx = _bind(core, "voicevox_onnxruntime_load_once", ctypes.c_int, LoadOnnxruntimeOptions,
                      ctypes.POINTER(ctypes.c_void_p))
    open_jtalk = _bind(core, "voicevox_open_jtalk_rc_new", ctypes.c_int, ctypes.c_char_p,
                       ctypes.POINTER(ctypes.c_void_p))
    delete_jtalk = _bind(core, "voicevox_open_jtalk_rc_delete", None, ctypes.c_void_p)
    make_init_options = _bind(core, "voicevox_make_default_initialize_options", InitializeOptions)
    new_synth = _bind(core, "voicevox_synthesizer_new", ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p,
                      InitializeOptions, ctypes.POINTER(ctypes.c_void_p))
    delete_synth = _bind(core, "voicevox_synthesizer_delete", None, ctypes.c_void_p)
    open_model = _bind(core, "voicevox_voice_model_file_open", ctypes.c_int, ctypes.c_char_p,
                       ctypes.POINTER(ctypes.c_void_p))
    delete_model = _bind(core, "voicevox_voice_model_file_delete", None, ctypes.c_void_p)
    make_model_options = _bind(core, "voicevox_make_default_load_voice_model_options", LoadVoiceModelOptions)
    load_model = _bind(core, "voicevox_synthesizer_load_voice_model", ctypes.c_int, ctypes.c_void_p,
                       ctypes.c_void_p, LoadVoiceModelOptions)
    make_tts_options = _bind(core, "voicevox_make_default_tts_options", TtsOptions)
    tts = _bind(core, "voicevox_synthesizer_tts", ctypes.c_int, ctypes.c_void_p, ctypes.c_char_p,
                ctypes.c_uint32, TtsOptions, ctypes.POINTER(ctypes.c_size_t),
                ctypes.POINTER(ctypes.POINTER(ctypes.c_uint8)))
    wav_free = _bind(core, "voicevox_wav_free", None, ctypes.POINTER(ctypes.c_uint8))

    onnx = ctypes.c_void_p()
    jtalk = ctypes.c_void_p()
    synth = ctypes.c_void_p()
    model = ctypes.c_void_p()
    options = make_onnx_options()
    onnx_name = str(onnx_path).encode("utf-8")
    options.filename = onnx_name
    _check(load_onnx(options, ctypes.byref(onnx)), "load ONNX Runtime")
    try:
        _check(open_jtalk(str(dictionary_path).encode("utf-8"), ctypes.byref(jtalk)), "open dictionary")
        _check(new_synth(onnx, jtalk, make_init_options(), ctypes.byref(synth)), "create synthesizer")
        _check(open_model(str(model_path).encode("utf-8"), ctypes.byref(model)), "open model")
        _check(load_model(synth, model, make_model_options()), "load model")
        output.mkdir(parents=True, exist_ok=True)
        for filename, text in ANNOUNCEMENTS.items():
            length = ctypes.c_size_t()
            data = ctypes.POINTER(ctypes.c_uint8)()
            _check(tts(synth, text.encode("utf-8"), 14, make_tts_options(),
                       ctypes.byref(length), ctypes.byref(data)), f"synthesize {filename}")
            try:
                pcm = _pcm16_mono(ctypes.string_at(data, length.value))
            finally:
                wav_free(data)
            destination = output / filename
            destination.write_bytes(pcm)
            print(f"{destination.relative_to(ROOT)}: {len(pcm)} bytes")
    finally:
        if model:
            delete_model(model)
        if synth:
            delete_synth(synth)
        if jtalk:
            delete_jtalk(jtalk)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", type=Path, default=DEFAULT_RUNTIME)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()
    generate(args.runtime.resolve(), args.output.resolve())

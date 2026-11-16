#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>

#ifdef _WIN32
#include <Windows.h>
#include <DbgHelp.h>
#endif

namespace metroplex::app {

namespace detail {

inline std::string crash_json_escape(std::string_view value) {
    std::string escaped;
    escaped.reserve(value.size() + 8U);
    for (const unsigned char ch : value) {
        switch (ch) {
        case '\\': escaped += "\\\\"; break;
        case '"': escaped += "\\\""; break;
        case '\b': escaped += "\\b"; break;
        case '\f': escaped += "\\f"; break;
        case '\n': escaped += "\\n"; break;
        case '\r': escaped += "\\r"; break;
        case '\t': escaped += "\\t"; break;
        default:
            if (ch < 0x20U) {
                escaped += std::format("\\u{:04x}", static_cast<unsigned>(ch));
            } else {
                escaped.push_back(static_cast<char>(ch));
            }
            break;
        }
    }
    return escaped;
}

} // namespace detail

struct FatalDialogText {
    std::wstring title;
    std::wstring body;
};

inline FatalDialogText format_fatal_dialog_text(
    std::string_view language,
    const std::filesystem::path& diagnostic_path,
    const std::filesystem::path& minidump_path = {}) {
    if (language == "en") {
        std::wstring body =
            L"Metroplex encountered a fatal error and stopped.\n\n"
            L"Your previous validated save was preserved. Diagnostic details were written to:\n" +
            diagnostic_path.wstring();
        if (!minidump_path.empty()) {
            body += L"\n\nCrash minidump:\n" + minidump_path.wstring();
        }
        return {L"Metroplex - Fatal error", std::move(body)};
    }
    std::wstring body =
        L"Metroplex で致命的なエラーが発生したため終了しました。\n\n"
        L"直前の検証済みセーブデータは保持されています。診断情報は以下のファイルに保存されました:\n" +
        diagnostic_path.wstring();
    if (!minidump_path.empty()) {
        body += L"\n\nクラッシュダンプ:\n" + minidump_path.wstring();
    }
    return {L"Metroplex - 致命的なエラー", std::move(body)};
}

inline std::filesystem::path write_fatal_diagnostic_json(
    const std::filesystem::path& log_root,
    std::string_view version,
    std::string_view commit,
    std::string_view dirty,
    std::string_view error_message,
    const std::filesystem::path& minidump_path = {}) {
    const auto diagnostic_path = log_root / "fatal_diagnostic.json";
    std::error_code diagnostic_error;
    std::filesystem::create_directories(log_root, diagnostic_error);
    if (diagnostic_error) {
        return {};
    }
    const auto temporary_path = std::filesystem::path(diagnostic_path.native() + L".tmp");
    std::ofstream diagnostic(temporary_path, std::ios::binary | std::ios::trunc);
    if (!diagnostic) {
        return {};
    }
    const auto timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    diagnostic << "{\n  \"schema\":1,\n  \"timeUnixMs\":" << timestamp
        << ",\n  \"version\":\"" << detail::crash_json_escape(version)
        << "\",\n  \"commit\":\"" << detail::crash_json_escape(commit)
        << "\",\n  \"dirty\":\"" << detail::crash_json_escape(dirty)
        << "\",\n  \"error\":\"" << detail::crash_json_escape(error_message)
        << "\",\n  \"saveAction\":\"preserved previous validated save; no crash-state overwrite\"";
    if (!minidump_path.empty()) {
        diagnostic << ",\n  \"minidump\":\"" << detail::crash_json_escape(minidump_path.string()) << '"';
    }
    diagnostic << "\n}\n";
    diagnostic.close();
    if (!diagnostic) {
        return {};
    }
    std::filesystem::rename(temporary_path, diagnostic_path, diagnostic_error);
    if (diagnostic_error) {
        std::filesystem::remove(diagnostic_path, diagnostic_error);
        diagnostic_error.clear();
        std::filesystem::rename(temporary_path, diagnostic_path, diagnostic_error);
        if (diagnostic_error) {
            return {};
        }
    }
    return diagnostic_path;
}

#ifdef _WIN32
inline bool write_minidump_for_exception(
    EXCEPTION_POINTERS* exception_info,
    const std::filesystem::path& dump_path) {
    if (dump_path.empty()) {
        return false;
    }
    std::error_code fs_error;
    std::filesystem::create_directories(dump_path.parent_path(), fs_error);
    if (fs_error) {
        return false;
    }
    const HMODULE dbghelp = LoadLibraryW(L"dbghelp.dll");
    if (!dbghelp) {
        return false;
    }
    using MiniDumpWriteDumpFn = BOOL(WINAPI*)(
        HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
        PMINIDUMP_EXCEPTION_INFORMATION,
        PMINIDUMP_USER_STREAM_INFORMATION,
        PMINIDUMP_CALLBACK_INFORMATION);
    const auto write_dump = reinterpret_cast<MiniDumpWriteDumpFn>(
        GetProcAddress(dbghelp, "MiniDumpWriteDump"));
    if (!write_dump) {
        FreeLibrary(dbghelp);
        return false;
    }
    const HANDLE file = CreateFileW(
        dump_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        FreeLibrary(dbghelp);
        return false;
    }
    MINIDUMP_EXCEPTION_INFORMATION mei{};
    mei.ThreadId = GetCurrentThreadId();
    mei.ExceptionPointers = exception_info;
    mei.ClientPointers = FALSE;
    const BOOL ok = write_dump(
        GetCurrentProcess(),
        GetCurrentProcessId(),
        file,
        static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo),
        exception_info ? &mei : nullptr,
        nullptr,
        nullptr);
    CloseHandle(file);
    FreeLibrary(dbghelp);
    return ok != FALSE;
}

struct CrashHandlerContext {
    std::filesystem::path log_root;
    std::string version;
    std::string commit;
    std::string dirty;
    std::string language = "ja";
    bool report_fatal_to_user = false;
};

inline CrashHandlerContext& global_crash_handler_context() {
    static CrashHandlerContext context;
    return context;
}

inline std::atomic<bool>& crash_handler_entered() {
    static std::atomic<bool> entered{false};
    return entered;
}

inline LONG WINAPI metroplex_unhandled_exception_filter(EXCEPTION_POINTERS* exception_info) {
    if (crash_handler_entered().exchange(true)) {
        return EXCEPTION_EXECUTE_HANDLER;
    }
    const auto& ctx = global_crash_handler_context();
    const DWORD code = (exception_info && exception_info->ExceptionRecord)
        ? exception_info->ExceptionRecord->ExceptionCode
        : 0UL;
    const void* address = (exception_info && exception_info->ExceptionRecord)
        ? exception_info->ExceptionRecord->ExceptionAddress
        : nullptr;
    const auto dump_candidate = ctx.log_root / "crash_minidump.dmp";
    const bool dump_written = write_minidump_for_exception(exception_info, dump_candidate);
    const auto written_dump_path = dump_written ? dump_candidate : std::filesystem::path{};
    const auto error_message = std::format(
        "Unhandled Windows exception 0x{:08X} at 0x{:016X}",
        static_cast<unsigned long>(code),
        reinterpret_cast<std::uintptr_t>(address));
    const auto diagnostic_path = write_fatal_diagnostic_json(
        ctx.log_root, ctx.version, ctx.commit, ctx.dirty, error_message, written_dump_path);
    if (ctx.report_fatal_to_user) {
        const auto dialog = format_fatal_dialog_text(
            ctx.language,
            diagnostic_path.empty() ? (ctx.log_root / "fatal_diagnostic.json") : diagnostic_path,
            written_dump_path);
        MessageBoxW(nullptr, dialog.body.c_str(), dialog.title.c_str(), MB_OK | MB_ICONERROR);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

inline void install_unhandled_exception_handler(CrashHandlerContext context) {
    global_crash_handler_context() = std::move(context);
    SetUnhandledExceptionFilter(metroplex_unhandled_exception_filter);
}
#endif

} // namespace metroplex::app

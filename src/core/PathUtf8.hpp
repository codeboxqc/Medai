#pragma once

#include <filesystem>
#include <string>

#if defined(_WIN32)
    #include <windows.h>
#endif

namespace medai {

inline std::filesystem::path pathFromUtf8(const std::string& utf8) {
    if (utf8.empty()) return {};
#if defined(_WIN32)
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return std::filesystem::path(utf8);
    std::wstring w(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), w.data(), len);
    return std::filesystem::path(w);
#else
    return std::filesystem::path(utf8);
#endif
}

inline std::string pathToUtf8(const std::filesystem::path& p) {
#if defined(_WIN32)
    const std::wstring& w = p.native();
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return p.string();
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
#else
    return p.string();
#endif
}

} // namespace medai

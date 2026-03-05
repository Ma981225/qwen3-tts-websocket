/**
 * @file base64.hpp
 * @brief Base64 解码（用于解析 API 返回的 response.audio.delta 字段）
 */

#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace qwen_tts {
namespace detail {

/** Base64 字符表（解码时用索引换算） */
inline static const char kBase64Chars[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/**
 * 将 Base64 字符串解码为二进制数据。
 * @param encoded 可能含换行/空格的 Base64 串（会忽略非法字符）
 * @return 解码后的字节序列，API 返回的 PCM 即为此格式
 */
inline std::vector<uint8_t> base64_decode(const std::string& encoded) {
    std::string in;
    for (char c : encoded) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '+' || c == '/' || c == '=')
            in += c;
    }
    size_t len = in.size();
    if (len == 0) return {};
    std::vector<uint8_t> out;
    out.reserve((len * 3) / 4);
    auto get_val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    for (size_t i = 0; i + 4 <= len; i += 4) {
        int v0 = get_val(in[i]), v1 = get_val(in[i + 1]), v2 = get_val(in[i + 2]), v3 = get_val(in[i + 3]);
        if (v0 < 0 || v1 < 0) break;
        out.push_back(static_cast<uint8_t>((v0 << 2) | (v1 >> 4)));
        if (v2 >= 0)
            out.push_back(static_cast<uint8_t>(((v1 & 15) << 4) | (v2 >> 2)));
        if (v3 >= 0)
            out.push_back(static_cast<uint8_t>(((v2 & 3) << 6) | v3));
    }
    return out;
}

} // namespace detail
} // namespace qwen_tts

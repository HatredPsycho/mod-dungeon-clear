/*
 * mod-dungeon-clear — DcTextQuery.h
 *
 * What a player typed after a command, read without ever throwing: chat text is
 * untrusted, and an uncaught std::out_of_range on a map thread ends the server.
 * Pure (no core types), unit tested in t/TestDcTextQuery.cpp.
 */

#ifndef _DC_TEXT_QUERY_H
#define _DC_TEXT_QUERY_H

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace DcTextQuery
{
    // The whole text as an entry id. Nothing for text that is not digits only, or
    // that does not fit: a number no creature can have is simply not found.
    inline std::optional<std::uint32_t> Entry(std::string_view text)
    {
        std::uint32_t value = 0;
        auto const [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (text.empty() || error != std::errc() || end != text.data() + text.size())
            return std::nullopt;
        return value;
    }

    // Lower case for ASCII only. The cast matters: an accented letter is a negative
    // char, which std::tolower must not be given.
    inline std::string Lower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }
}

#endif

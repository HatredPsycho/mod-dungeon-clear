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
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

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

    // UTF-8 text the way people type it: lower case, without the accents of the
    // western European languages. Other letters are left as they are.
    inline std::string Fold(std::string_view text)
    {
        // U+00C0 to U+00FF, then the few letters beyond that names use.
        static constexpr std::string_view LATIN[64] = {
            "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
            "d", "n", "o", "o", "o", "o", "o", "", "o", "u", "u", "u", "u", "y", "th", "ss",
            "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
            "d", "n", "o", "o", "o", "o", "o", "", "o", "u", "u", "u", "u", "y", "th", "y"};

        std::string out;
        out.reserve(text.size());
        for (std::size_t i = 0; i < text.size(); ++i)
        {
            unsigned char const c = static_cast<unsigned char>(text[i]);
            unsigned char const next = i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : 0;
            if (c == 0xC3 && next >= 0x80 && next < 0xC0)
            {
                out += LATIN[next - 0x80];
                ++i;
            }
            else if (c == 0xC5 && (next == 0x92 || next == 0x93))
            {
                out += "oe";
                ++i;
            }
            else if (text.substr(i, 3) == "\xE2\x80\x99")  // the typographic apostrophe
            {
                out += '\'';
                i += 2;
            }
            else
                out += c < 0x80 ? static_cast<char>(std::tolower(c)) : text[i];
        }
        return out;
    }

    // Which candidates `query` means, each one known by several names. The ones
    // whose full name it is, or else every one it is a part of: more than one is the
    // player's to settle, never a guess.
    inline std::vector<std::size_t> Matching(std::vector<std::vector<std::string>> const& candidates,
                                             std::string_view query)
    {
        std::vector<std::size_t> exact;
        std::vector<std::size_t> partial;
        std::string const wanted = Fold(query);
        if (wanted.empty())
            return exact;
        for (std::size_t i = 0; i < candidates.size(); ++i)
        {
            bool isExact = false;
            bool isPart = false;
            for (std::string const& name : candidates[i])
            {
                std::string const folded = Fold(name);
                isExact = isExact || folded == wanted;
                isPart = isPart || folded.find(wanted) != std::string::npos;
            }
            if (isExact)
                exact.push_back(i);
            if (isPart)
                partial.push_back(i);
        }
        return exact.empty() ? partial : exact;
    }
}

#endif

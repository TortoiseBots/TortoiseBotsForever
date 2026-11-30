// The release feed read behind TBM:LATEST (`AiPlayerbot.UpdateCheck`): the newest release tag of a GitHub
// "releases/latest" reply. The tag is three dot-separated numbers under "tag_name", the leading "v" optional; anything
// else (an offline or empty reply, a rate-limit body, "dev", a pre-release) reads as no release. No core header and no
// legacy type; tested standalone by forever/tools/test_update_check_pure.cpp. The live half that runs curl and caches
// the two answers is host/TbUpdateCheck.cpp.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace TortoiseBots
{
namespace updatecheck
{
// "1.22.0" or "v1.22.0" into three numbers; false for anything else ("dev", "1.2", "1.2.3-beta").
inline bool ParseSemver(std::string_view text, unsigned (&out)[3])
{
    if (!text.empty() && (text[0] == 'v' || text[0] == 'V'))
        text.remove_prefix(1);
    std::size_t pos = 0;
    for (int part = 0; part < 3; ++part)
    {
        if (pos >= text.size() || text[pos] < '0' || text[pos] > '9')
            return false;
        unsigned value = 0;
        while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9')
        {
            if (value > 100000)
                return false;
            value = value * 10 + static_cast<unsigned>(text[pos] - '0');
            ++pos;
        }
        out[part] = value;
        if (part < 2)
        {
            if (pos >= text.size() || text[pos] != '.')
                return false;
            ++pos;
        }
    }
    return pos == text.size();
}

// The release tag without its "v" ("1.22.0"), or "" when the reply has no valid semantic-version tag (offline, rate
// limited, no release, a malformed body). The addon reads "" as "-": no update hint.
inline std::string ParseReleaseTag(std::string_view json)
{
    std::size_t const key = json.find("\"tag_name\"");
    if (key == std::string_view::npos)
        return std::string();
    std::size_t const colon = json.find(':', key);
    if (colon == std::string_view::npos)
        return std::string();
    std::size_t const open = json.find('"', colon + 1);
    if (open == std::string_view::npos)
        return std::string();
    std::size_t const close = json.find('"', open + 1);
    if (close == std::string_view::npos)
        return std::string();
    std::string_view tag = json.substr(open + 1, close - open - 1);
    unsigned parts[3];
    if (!ParseSemver(tag, parts))
        return std::string();
    if (tag[0] == 'v' || tag[0] == 'V')
        tag.remove_prefix(1);
    return std::string(tag);
}
}
}

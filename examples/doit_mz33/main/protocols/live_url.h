#pragma once

#include <string>
#include <string_view>

/** 保留服务商的路径前缀，拒绝可能改变认证目标或请求路径的地址。 */
inline std::string LiveEndpoint(std::string_view base, bool prepare) {
    constexpr std::string_view scheme = "https://";  // 密钥仅通过 TLS 发送。
    if (!base.starts_with(scheme) || base.find_first_of("?#@\\") != base.npos) return {};
    for (unsigned char c : base) {
        if (c <= 0x20 || c == 0x7f) return {};
    }
    while (base.ends_with('/')) base.remove_suffix(1);
    if (base.size() <= scheme.size() || base[scheme.size()] == '/' || base[scheme.size()] == ':') {
        return {};
    }
    return std::string(base) + (prepare ? "/live/connections" : "/live/sessions");
}

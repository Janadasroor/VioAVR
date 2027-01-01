#pragma once

#include "vioavr/core/types.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "ansi.hpp"

using namespace vioavr::core;

class Args {
public:
    std::string subcommand;
    std::vector<std::string> positional;
    std::map<std::string, std::string> options;

    bool has(const std::string& key) const {
        return options.find(key) != options.end();
    }

    const std::string& get(const std::string& key, const std::string& fallback = "") const {
        auto it = options.find(key);
        return it != options.end() ? it->second : fallback;
    }

    template <typename T>
    T get_as(const std::string& key, T fallback = {}) const {
        auto it = options.find(key);
        if (it == options.end()) return fallback;
        T val{};
        if constexpr (std::is_same_v<T, bool>) {
            return it->second == "true" || it->second == "1";
        } else if constexpr (std::is_integral_v<T>) {
            if (it->second.empty() || std::isspace(static_cast<unsigned char>(it->second[0]))) {
                return fallback;
            }
            const bool is_hex = it->second.size() > 2 && it->second[0] == '0' &&
                                (it->second[1] == 'x' || it->second[1] == 'X');
            const int base = is_hex ? 16 : 10;
            try {
                size_t idx = 0;
                if constexpr (std::is_signed_v<T>) {
                    long long parsed = std::stoll(it->second, &idx, base);
                    if (idx != it->second.size()) return fallback;
                    if (parsed < static_cast<long long>(std::numeric_limits<T>::min()) ||
                        parsed > static_cast<long long>(std::numeric_limits<T>::max())) {
                        return fallback;
                    }
                    return static_cast<T>(parsed);
                } else {
                    if (it->second[0] == '-') return fallback;
                    unsigned long long parsed = std::stoull(it->second, &idx, base);
                    if (idx != it->second.size()) return fallback;
                    if (parsed > static_cast<unsigned long long>(std::numeric_limits<T>::max())) {
                        return fallback;
                    }
                    return static_cast<T>(parsed);
                }
            } catch (...) {
                return fallback;
            }
        }
        return val;
    }

    u64 get_cycles(const std::string& key, u64 fallback = 0) const {
        auto it = options.find(key);
        if (it == options.end()) return fallback;
        return parse_cycles(it->second);
    }

    static u64 parse_cycles(const std::string& s) {
        if (s.empty() || s[0] == '-' || std::isspace(static_cast<unsigned char>(s[0]))) return 0;
        errno = 0;
        char* end = nullptr;
        unsigned long long tmp = std::strtoull(s.c_str(), &end, 10);
        if (errno == ERANGE || end == s.c_str()) return 0;
        u64 val = static_cast<u64>(tmp);
        if (*end == '\0') return val;
        if ((*end == 'k' || *end == 'K') && end[1] == '\0') {
            if (val > UINT64_MAX / 1000ULL) return 0;
            return val * 1000ULL;
        }
        if ((*end == 'm' || *end == 'M') && end[1] == '\0') {
            if (val > UINT64_MAX / 1'000'000ULL) return 0;
            return val * 1'000'000ULL;
        }
        return 0;
    }
};

inline bool is_boolean_flag(std::string_view key) {
    return key == "help" || key == "h" || key == "summary" || key == "show-state" ||
           key == "verbose" || key == "quiet" || key == "no-jit" ||
           key == "no-registers" || key == "mem-writes" || key == "search";
}

inline Args parse_args(int argc, char** argv) {
    Args args;
    int i = 1;
    if (i < argc && argv[i][0] != '-') {
        args.subcommand = argv[i++];
    }
    while (i < argc) {
        std::string_view arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            args.options["--help"] = "true";
            ++i;
        } else if (arg == "--color" && i + 1 < argc) {
            Terminal::set_color_mode(Terminal::parse_color_mode(argv[++i]));
            ++i;
        } else if (arg.substr(0, 8) == "--color=") {
            Terminal::set_color_mode(Terminal::parse_color_mode(arg.substr(8).data()));
            ++i;
        } else if (arg.substr(0, 2) == "--") {
            std::string key(arg.substr(2));
            if (!is_boolean_flag(key) && i + 1 < argc && argv[i + 1][0] != '-') {
                args.options[key] = argv[++i];
            } else {
                args.options[key] = "true";
            }
            ++i;
        } else if (arg.size() > 1 && arg[0] == '-') {
            std::string key(1, arg[1]);
            if (!is_boolean_flag(key) && i + 1 < argc && argv[i + 1][0] != '-') {
                args.options[key] = argv[++i];
            } else {
                args.options[key] = "true";
            }
            ++i;
        } else {
            args.positional.push_back(argv[i++]);
        }
    }
    return args;
}

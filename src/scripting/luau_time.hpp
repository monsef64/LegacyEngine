#pragma once
#include "scripting/luau_compat.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <limits>
#include <stdexcept>
#include <string>

namespace ScriptTime {
inline const auto tickOrigin = std::chrono::steady_clock::now();
struct Date {
    int year = 1970, month = 1, day = 1, hour = 0, minute = 0, second = 0;
};
inline bool leap(int y) {
    return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
}
inline void validate(const Date& d) {
    const int lengths[]{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (d.year < 1 || d.year > 9999 || d.month < 1 || d.month > 12 || d.day < 1 ||
        d.day > lengths[d.month - 1] + (d.month == 2 && leap(d.year)) || d.hour < 0 ||
        d.hour > 23 || d.minute < 0 || d.minute > 59 || d.second < 0 || d.second > 59) {
        throw std::runtime_error("Invalid calendar date/time (years 1..9999; no leap seconds)");
    }
}
inline long long days(Date d) {
    d.year -= d.month <= 2;
    const int era = (d.year >= 0 ? d.year : d.year - 399) / 400;
    const unsigned y = unsigned(d.year - era * 400);
    const unsigned doy = (153 * (d.month + (d.month > 2 ? -3 : 9)) + 2) / 5 + d.day - 1;
    return era * 146097LL + y * 365 + y / 4 - y / 100 + doy - 719468;
}
inline double unixTime(const Date& d) {
    validate(d);
    return double(days(d) * 86400 + d.hour * 3600 + d.minute * 60 + d.second);
}
inline std::tm utc(double value) {
    if (!std::isfinite(value) || value < -62135596800.0 || value >= 253402300800.0) {
        throw std::runtime_error("Unix time outside years 1..9999");
    }
    const auto whole = static_cast<long long>(std::floor(value));
    long long day = whole / 86400, seconds = whole % 86400;
    if (seconds < 0) {
        seconds += 86400;
        --day;
    }
    const long long z = day + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = unsigned(z - era * 146097),
                   yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int y = int(yoe + era * 400);
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    const int m = int(mp) + (mp < 10 ? 3 : -9), d = int(doy - (153 * mp + 2) / 5 + 1);
    y += m <= 2;
    std::tm result{};
    result.tm_year = y - 1900;
    result.tm_mon = m - 1;
    result.tm_mday = d;
    result.tm_hour = int(seconds / 3600);
    result.tm_min = int(seconds / 60 % 60);
    result.tm_sec = int(seconds % 60);
    result.tm_wday = int((day + 4) % 7 + 7) % 7;
    return result;
}
inline Date date(const std::tm& t) {
    return {t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec};
}
inline std::tm systemTime(bool useUtc) {
    const auto now = std::time(nullptr);
    std::tm t{};
#ifdef _WIN32
    const auto status = useUtc ? gmtime_s(&t, &now) : localtime_s(&t, &now);
    if (status) {
        throw std::runtime_error("Cannot read system calendar");
    }
#else
    if (!(useUtc ? gmtime_r(&now, &t) : localtime_r(&now, &t))) {
        throw std::runtime_error("Cannot read system calendar");
    }
#endif
    return t;
}
inline int integer(lua_State* L, int index, const char* name, int fallback) {
    lua_getfield(L, index, name);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return fallback;
    }
    const double n = luaL_checknumber(L, -1);
    if (!std::isfinite(n) || n != std::floor(n) || n < -1000000 || n > 1000000) {
        throw std::runtime_error("Date/time fields must be bounded integers");
    }
    lua_pop(L, 1);
    return int(n);
}
inline Date dict(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    Date d{integer(L, 1, "year", 1970),
           integer(L, 1, "month", 1),
           integer(L, 1, "day", 1),
           integer(L, 1, "hour", 0),
           integer(L, 1, "minute", 0),
           integer(L, 1, "second", 0)};
    validate(d);
    return d;
}
inline std::string format(Date d, int part, bool space) {
    validate(d);
    char out[40]{};
    if (part == 0) {
        std::snprintf(out, sizeof(out), "%04d-%02d-%02d", d.year, d.month, d.day);
    } else if (part == 1) {
        std::snprintf(out, sizeof(out), "%02d:%02d:%02d", d.hour, d.minute, d.second);
    } else {
        std::snprintf(out,
                      sizeof(out),
                      "%04d-%02d-%02d%c%02d:%02d:%02d",
                      d.year,
                      d.month,
                      d.day,
                      space ? ' ' : 'T',
                      d.hour,
                      d.minute,
                      d.second);
    }
    return out;
}
inline Date parse(const std::string& s) {
    Date d;
    if (s.size() != 10 && s.size() != 19 && s.size() != 20) {
        throw std::runtime_error(
            "Expected YYYY-MM-DD or YYYY-MM-DD[T or space]HH:MM:SS (optional Z)");
    }
    auto number = [&](int start, int count) {
        int n = 0;
        for (int i = start; i < start + count; ++i) {
            if (s[i] < '0' || s[i] > '9') {
                throw std::runtime_error("Invalid date/time string");
            }
            n = n * 10 + s[i] - '0';
        }
        return n;
    };
    if (s[4] != '-' || s[7] != '-') {
        throw std::runtime_error("Invalid date separator");
    }
    d.year = number(0, 4);
    d.month = number(5, 2);
    d.day = number(8, 2);
    if (s.size() > 10) {
        if ((s[10] != 'T' && s[10] != ' ') || s[13] != ':' || s[16] != ':' ||
            (s.size() == 20 && s[19] != 'Z')) {
            throw std::runtime_error("Invalid date/time separator or timezone suffix");
        }
        d.hour = number(11, 2);
        d.minute = number(14, 2);
        d.second = number(17, 2);
    }
    validate(d);
    return d;
}
inline bool option(lua_State* L, int i, bool fallback = false) {
    if (lua_isnoneornil(L, i)) {
        return fallback;
    }
    luaL_checktype(L, i, LUA_TBOOLEAN);
    return lua_toboolean(L, i);
}
inline void pushDict(lua_State* L, const std::tm& t, int part, bool weekday = true) {
    lua_newtable(L);
    auto set = [&](const char* name, int v) {
        lua_pushinteger(L, v);
        lua_setfield(L, -2, name);
    };
    if (part != 1) {
        set("year", t.tm_year + 1900);
        set("month", t.tm_mon + 1);
        set("day", t.tm_mday);
        if (weekday) {
            set("weekday", t.tm_wday);
        }
    }
    if (part != 0) {
        set("hour", t.tm_hour);
        set("minute", t.tm_min);
        set("second", t.tm_sec);
    }
    if (part != 1) {
        lua_pushboolean(L, t.tm_isdst > 0);
        lua_setfield(L, -2, "dst");
    }
}
inline int call(lua_State* L) {
    const int op = int(lua_tointeger(L, lua_upvalueindex(1)));
    char error[256]{};
    try {
        if (op <= 5) {
            const auto t = systemTime(option(L, 1));
            if (op < 3) {
                pushDict(L, t, op);
            } else {
                const auto s = format(date(t), op - 3, option(L, 2));
                lua_pushlstring(L, s.data(), s.size());
            }
        } else if (op == 6) {
            const auto now = std::time(nullptr);
            std::tm local{};
#ifdef _WIN32
            if (localtime_s(&local, &now)) {
                throw std::runtime_error("Cannot read timezone");
            }
#else
            if (!localtime_r(&now, &local)) {
                throw std::runtime_error("Cannot read timezone");
            }
#endif
            const int bias = int((unixTime(date(local)) - double(now)) / 60);
            char name[128]{};
            std::strftime(name, sizeof(name), "%Z", &local);
            lua_newtable(L);
            lua_pushinteger(L, bias);
            lua_setfield(L, -2, "bias");
            lua_pushstring(L, name);
            lua_setfield(L, -2, "name");
        } else if (op == 7) {
            double n = luaL_checknumber(L, 1);
            if (!std::isfinite(n) || n != std::floor(n) || std::abs(n) > 1439) {
                throw std::runtime_error("Offset must be integer minutes in -1439..1439");
            }
            const int v = std::abs(int(n));
            // Validation above limits the offset to HH:MM (at most 23:59).
            // Write the fixed-width digits directly: GCC cannot always infer
            // the integer bound from the preceding floating-point checks.
            const int hours = v / 60, minutes = v % 60;
            const char s[]{n < 0 ? '-' : '+',
                           char('0' + hours / 10),
                           char('0' + hours % 10),
                           ':',
                           char('0' + minutes / 10),
                           char('0' + minutes % 10),
                           '\0'};
            lua_pushstring(L, s);
        } else if (op == 8) {
            lua_pushnumber(
                L,
                std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch())
                    .count());
        } else if (op == 9 || op == 10) {
            const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now() - tickOrigin)
                                .count();
            lua_pushnumber(L, double(op == 9 ? us / 1000 : us));
        } else if (op == 11) {
            lua_pushnumber(L, unixTime(dict(L)));
        } else if (op == 12) {
            pushDict(L, utc(luaL_checknumber(L, 1)), 2);
        } else if (op == 13) {
            const auto s = format(date(utc(luaL_checknumber(L, 1))), 2, option(L, 2));
            lua_pushlstring(L, s.data(), s.size());
        } else if (op == 14 || op == 15) {
            std::size_t len;
            const char* text = luaL_checklstring(L, 1, &len);
            if (len > 32) {
                throw std::runtime_error("Date/time string too long");
            }
            const auto d = parse(std::string(text, len));
            const bool weekday = option(L, 2, true);
            if (op == 14) {
                pushDict(L, utc(unixTime(d)), 2, weekday);
            } else {
                lua_pushnumber(L, unixTime(d));
            }
        } else {
            const auto s = format(dict(L), 2, option(L, 2));
            lua_pushlstring(L, s.data(), s.size());
        }
        return 1;
    } catch (const std::exception& e) {
        std::snprintf(error, sizeof(error), "%s", e.what());
    }
    return luaL_error(L, "Time: %s", error);
}
inline void install(lua_State* L) {
    lua_newtable(L);
    const char* names[]{"getDateDictFromSystem",
                        "getTimeDictFromSystem",
                        "getDateTimeDictFromSystem",
                        "getDateStringFromSystem",
                        "getTimeStringFromSystem",
                        "getDateTimeStringFromSystem",
                        "getTimeZoneFromSystem",
                        "getOffsetStringFromOffsetMinutes",
                        "getUnixTimeFromSystem",
                        "getTicksMsec",
                        "getTicksUsec",
                        "getUnixTimeFromDateTime",
                        "getDateTimeDictFromUnixTime",
                        "getDateTimeStringFromUnixTime",
                        "getDateTimeDictFromDateTimeString",
                        "getUnixTimeFromDateTimeString",
                        "getDateTimeStringFromDateTimeDict"};
    for (int i = 0; i < 17; ++i) {
        lua_pushinteger(L, i);
        lua_pushcclosure(L, call, 1);
        lua_setfield(L, -2, names[i]);
    }
    const char* months[]{"JANUARY",
                         "FEBRUARY",
                         "MARCH",
                         "APRIL",
                         "MAY",
                         "JUNE",
                         "JULY",
                         "AUGUST",
                         "SEPTEMBER",
                         "OCTOBER",
                         "NOVEMBER",
                         "DECEMBER"};
    for (int i = 0; i < 12; ++i) {
        lua_pushinteger(L, i + 1);
        lua_setfield(L, -2, (std::string("MONTH_") + months[i]).c_str());
    }
    const char* days[]{
        "SUNDAY", "MONDAY", "TUESDAY", "WEDNESDAY", "THURSDAY", "FRIDAY", "SATURDAY"};
    for (int i = 0; i < 7; ++i) {
        lua_pushinteger(L, i);
        lua_setfield(L, -2, (std::string("WEEKDAY_") + days[i]).c_str());
    }
    lua_setreadonly(L, -1, true);
    lua_setglobal(L, "Time");
}
} // namespace ScriptTime

// Road Rash 64: Recompiled - COM interface IDs for RT64 built with MinGW (GCC has no __declspec(uuid)).
#pragma once
#ifdef __cplusplus
#include <d3d12.h>
#include <dxgi1_6.h>
#include <dxguids/dxguids.h>
// DXC's interfaces: turn "xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx" into a __mingw_uuidof specialization.
namespace rr64_uuid {
constexpr unsigned hex(char c) { return c >= '0' && c <= '9' ? unsigned(c - '0') : c >= 'a' && c <= 'f' ? unsigned(c - 'a' + 10) : unsigned(c - 'A' + 10); }
constexpr unsigned long long num(const char* s, int n) { unsigned long long v = 0; for (int i = 0; i < n; i++) v = v * 16 + hex(s[i]); return v; }
constexpr GUID parse(const char* s) {
    return GUID{ (unsigned long)num(s, 8), (unsigned short)num(s + 9, 4), (unsigned short)num(s + 14, 4),
        { (unsigned char)num(s + 19, 2), (unsigned char)num(s + 21, 2), (unsigned char)num(s + 24, 2), (unsigned char)num(s + 26, 2),
          (unsigned char)num(s + 28, 2), (unsigned char)num(s + 30, 2), (unsigned char)num(s + 32, 2), (unsigned char)num(s + 34, 2) } };
}
}
#define CROSS_PLATFORM_UUIDOF(interface, spec) \
    struct interface; \
    template<> struct __mingw_uuidof_s<interface> { static constexpr GUID __uuid_inst = rr64_uuid::parse(spec); }; \
    template<> constexpr const GUID& __mingw_uuidof<interface>() { return __mingw_uuidof_s<interface>::__uuid_inst; }
#endif

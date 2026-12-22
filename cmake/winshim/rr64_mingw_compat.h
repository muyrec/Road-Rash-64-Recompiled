// Road Rash 64: Recompiled - small gaps in MinGW-w64's Windows headers, included before every file.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// In kernel32 since Windows 10 1607; MinGW-w64 11 has the import but not the declaration.
#ifdef __cplusplus
__declspec(dllimport) long __stdcall SetThreadDescription(void* hThread, const wchar_t* lpThreadDescription);
#else
__declspec(dllimport) long __stdcall SetThreadDescription(void* hThread, const unsigned short* lpThreadDescription);
#endif
#ifdef __cplusplus
}
#endif
// SAL annotations used by dxcapi.h that MinGW's sal.h lacks
#ifndef _Maybenull_
#define _Maybenull_
#endif
#ifndef _declspec
#define _declspec __declspec
#endif

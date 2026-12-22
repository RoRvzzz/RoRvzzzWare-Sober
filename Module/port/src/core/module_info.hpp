#pragma once

#include "core/roblox/security/xorstr.hpp"

#ifndef ORION_VERSION
#define ORION_VERSION "1.5"
#endif

namespace ModuleInfo
{

inline const char* ExecutorName = XORSTR_STATIC("RoRvzzz-Ware");
inline constexpr const wchar_t* ExecutorNameW = L"RoRvzzz-Ware";
inline const char* BrandTitle = XORSTR_STATIC("RORVZZZ-WARE");
inline constexpr const char* Version = ORION_VERSION;
inline constexpr const char* VersionLabel = ORION_VERSION;

#ifdef __linux__

inline constexpr const char* ModuleAssetName = "libroblox_module.so";
inline constexpr const char* ModuleFileName = "libroblox_module.so";
inline constexpr const wchar_t* ModuleFileNameW = L"libroblox_module.so";
inline constexpr const char* DecompilerAssetName = "decompiler-linux";
inline constexpr const char* DecompilerFileName = "decompiler-linux";
inline constexpr const wchar_t* DecompilerFileNameW = L"decompiler-linux";
#else
inline constexpr const char* ModuleAssetName = "Module.dll";
inline constexpr const char* ModuleFileName = "Module.dll";
inline constexpr const wchar_t* ModuleFileNameW = L"Module.dll";
inline constexpr const char* DecompilerAssetName = "decompiler.exe";
inline constexpr const char* DecompilerFileName = "decompiler.exe";
inline constexpr const wchar_t* DecompilerFileNameW = L"decompiler.exe";
#endif
inline constexpr const char* ChecksumsAssetName = "SHA256SUMS.txt";

inline const char* RepoSlug = XORSTR_STATIC("RoRvzzz/RoRvzzzWare-Sober");
inline const char* AutoUpdateUrl = XORSTR_STATIC("https://api.github.com/repos/RoRvzzz/RoRvzzzWare-Sober/releases/latest");
inline const char* UpdaterUserAgent = XORSTR_STATIC("RoRvzzzWare-Updater");

inline const char* ExecutorUserAgent = XORSTR_STATIC("RoRvzzzWare/1.0");
inline const char* FingerprintHeader = XORSTR_STATIC("RoRvzzzWare-Fingerprint");
inline const char* UserIdentifierHeader = XORSTR_STATIC("RoRvzzzWare-User-Identifier");

inline constexpr const char* CommHost = "127.0.0.1";
inline constexpr const char* CommPort = "6969";
inline constexpr const char* DecompilerUrl = "http://127.0.0.1:3000/decompile/raw";
inline constexpr const char* DecompilerProbeUrl = "http://127.0.0.1:3000/";

inline const char* HiddenGuiName = XORSTR_STATIC("RoRvzzzWareHiddenGui");
inline constexpr const char* WorkspaceSubdir = "workspace";
inline constexpr const char* AutoExecSubdir = "autoexec";
} 

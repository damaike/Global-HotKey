#include "app_discovery.h"
#include "pinyin_matcher.h"
#include "common.h"
#include "guids.h"

#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <propvarutil.h>
#include <wincodec.h>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <cmath>

namespace keyvoke {

namespace {

static constexpr const wchar_t* kIgnoredKeywords[] = {
    L"uninstall", L"\u5378\u8F7D", L"readme", L"help", L"\u5E2E\u52A9", L"documentation",
    L"release notes", L"website", L"manual", L"license", L"updater"
};

bool ShouldIgnoreName(std::wstring_view name) {
    for (const wchar_t* kw : kIgnoredKeywords) {
        if (FindIgnoreCase(name, kw) >= 0) return true;
    }
    return false;
}

std::wstring GetKnownFolder(REFKNOWNFOLDERID rfid) {
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(rfid, 0, nullptr, &p)) && p) {
        std::wstring s(p);
        CoTaskMemFree(p);
        return s;
    }
    return {};
}

std::wstring DetectKind(std::wstring_view targetPath, std::wstring_view args, std::wstring_view aumid) {
    bool hasAppFlag = FindIgnoreCase(args, L"--app-id=") >= 0 || FindIgnoreCase(args, L"--app=") >= 0;

    if (EndsWithIgnoreCase(targetPath, L"msedge_proxy.exe") ||
        (EndsWithIgnoreCase(targetPath, L"msedge.exe") && hasAppFlag) ||
        (FindIgnoreCase(aumid, L"msedge") >= 0 && FindIgnoreCase(aumid, L"_crx_") >= 0)) {
        return TargetKinds::EdgePwa;
    }

    if (EndsWithIgnoreCase(targetPath, L"chrome_proxy.exe") ||
        (EndsWithIgnoreCase(targetPath, L"chrome.exe") && hasAppFlag) ||
        (FindIgnoreCase(aumid, L"chrome") >= 0 && FindIgnoreCase(aumid, L"_crx_") >= 0)) {
        return TargetKinds::ChromePwa;
    }

    if (TargetKinds::IsPwaAumid(aumid)) {
        return StartsWithIgnoreCase(aumid, L"chrome") ? TargetKinds::ChromePwa : TargetKinds::EdgePwa;
    }

    return TargetKinds::StartMenu;
}

// COM reader for Start Menu .lnk files (fresh ShellLink instance per file so IPropertyStore never retains stale AUMIDs)
struct ReusableLinkReader {
    wchar_t buf[2048];

    bool Init() { return true; }

    struct Info {
        std::wstring targetPath;
        std::wstring arguments;
        std::wstring workingDirectory;
        std::wstring iconLocation;
        int iconIndex = 0;
        std::wstring aumid;
    };

    bool Read(const std::wstring& lnkPath, Info& out) {
        ComPtr<IShellLinkW> link;
        if (FAILED(CoCreateInstance(guids::kCLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                    guids::kIID_IShellLinkW, link.PutVoid())) || !link) {
            return false;
        }
        ComPtr<IPersistFile> persist;
        if (FAILED(link->QueryInterface(guids::kIID_IPersistFile, persist.PutVoid())) || !persist) {
            return false;
        }
        if (FAILED(persist->Load(lnkPath.c_str(), STGM_READ))) return false;

        buf[0] = L'\0';
        link->GetPath(buf, static_cast<int>(std::size(buf)), nullptr, 0);
        out.targetPath = buf;

        buf[0] = L'\0';
        link->GetArguments(buf, static_cast<int>(std::size(buf)));
        out.arguments = buf;

        buf[0] = L'\0';
        link->GetWorkingDirectory(buf, static_cast<int>(std::size(buf)));
        out.workingDirectory = buf;

        buf[0] = L'\0';
        out.iconIndex = 0;
        link->GetIconLocation(buf, static_cast<int>(std::size(buf)), &out.iconIndex);
        out.iconLocation = buf;

        out.aumid.clear();
        ComPtr<IPropertyStore> propStore;
        if (SUCCEEDED(link->QueryInterface(guids::kIID_IPropertyStore, propStore.PutVoid())) && propStore) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(propStore->GetValue(guids::kPKEY_AppUserModel_ID, &pv))) {
                if (pv.vt == VT_LPWSTR && pv.pwszVal) {
                    out.aumid = pv.pwszVal;
                }
                PropVariantClear(&pv);
            }
        }
        return true;
    }
};

using DedupeSet = std::unordered_set<std::wstring, CaseInsensitiveHash, CaseInsensitiveEqual>;

void ProcessShortcut(const std::wstring& lnkPath,
                     ReusableLinkReader& reader,
                     std::vector<DiscoverableApp>& results,
                     DedupeSet& dedupeKeys) {
    std::wstring name = GetFileNameWithoutExtension(lnkPath);
    if (TrimWideView(name).empty() || ShouldIgnoreName(name)) return;

    ReusableLinkReader::Info info;
    if (!reader.Read(lnkPath, info)) return;

    if (info.targetPath.empty() && info.aumid.empty()) return;

    if (!info.targetPath.empty()) {
        std::wstring ext = ToLowerCopy(GetExtension(info.targetPath));
        if (ext == L".chm" || ext == L".hlp" || ext == L".txt" || ext == L".pdf" ||
            ext == L".url" || ext == L".html" || ext == L".htm") {
            return;
        }
    }

    std::wstring kind = DetectKind(info.targetPath, info.arguments, info.aumid);
    std::wstring exeName = info.targetPath.empty() ? std::wstring() : GetFileName(info.targetPath);
    if (!exeName.empty() &&
        (FindIgnoreCase(exeName, L"unins") >= 0 || FindIgnoreCase(exeName, L"uninst") >= 0)) {
        return;
    }

    std::wstring appId = AppDiscoveryService::ExtractChromiumAppId(info.arguments);
    if (info.aumid.empty() && !appId.empty()) {
        if (kind == TargetKinds::EdgePwa) info.aumid = L"MSEdge._crx_" + appId;
        else if (kind == TargetKinds::ChromePwa) info.aumid = L"Chrome._crx_" + appId;
    }

    std::wstring dedupeKey;
    if (!appId.empty()) dedupeKey = kind + L":" + appId;
    else if (!info.aumid.empty()) dedupeKey = L"aumid:" + info.aumid;
    else dedupeKey = L"name:" + kind + L":" + name;

    if (!dedupeKeys.insert(dedupeKey).second) return;

    DiscoverableApp app;
    app.name = std::move(name);
    app.kind = std::move(kind);
    app.target = lnkPath;
    app.arguments = std::move(info.arguments);
    app.workingDirectory = std::move(info.workingDirectory);
    app.appUserModelId = std::move(info.aumid);
    app.executablePath = std::move(info.targetPath);
    app.iconPath = !info.iconLocation.empty() ? std::move(info.iconLocation) : lnkPath;
    app.iconIndex = !app.iconPath.empty() && app.iconPath != lnkPath ? info.iconIndex : 0;
    app.UpdateSubtitle();
    results.push_back(std::move(app));
}

void ScanStartMenuFolder(const std::wstring& rootDir,
                         ReusableLinkReader& reader,
                         std::vector<DiscoverableApp>& results,
                         DedupeSet& dedupeKeys) {
    if (rootDir.empty() || !DirectoryExists(rootDir)) return;

    struct DirItem {
        std::wstring path;
        int depth = 0;
    };
    constexpr int kMaxDirDepth = 16;

    std::vector<DirItem> stack;
    stack.reserve(32);
    stack.push_back({ rootDir, 0 });

    WIN32_FIND_DATAW fd{};
    while (!stack.empty()) {
        DirItem cur = std::move(stack.back());
        stack.pop_back();

        std::wstring pattern = CombinePath(cur.path, L"*");
        HANDLE hFind = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd,
                                        FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (hFind == INVALID_HANDLE_VALUE) continue;

        do {
            const wchar_t* fn = fd.cFileName;
            if (fn[0] == L'.' && (fn[1] == L'\0' || (fn[1] == L'.' && fn[2] == L'\0'))) continue;

            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0 && cur.depth < kMaxDirDepth) {
                    stack.push_back({ CombinePath(cur.path, fn), cur.depth + 1 });
                }
            } else if (EndsWithIgnoreCase(fn, L".lnk")) {
                ProcessShortcut(CombinePath(cur.path, fn), reader, results, dedupeKeys);
            }
        } while (FindNextFileW(hFind, &fd));

        FindClose(hFind);
    }
}

std::wstring FindBrowserExecutable(std::wstring_view exeName, bool isEdge) {
    const std::wstring roots[] = {
        GetKnownFolder(guids::kFOLDERID_ProgramFiles),
        GetKnownFolder(guids::kFOLDERID_ProgramFilesX86),
        GetKnownFolder(guids::kFOLDERID_LocalAppData)
    };
    const wchar_t* rel = isEdge ? L"Microsoft\\Edge\\Application\\" : L"Google\\Chrome\\Application\\";
    for (const auto& root : roots) {
        if (root.empty()) continue;
        std::wstring cand = CombinePath(root, std::wstring(rel) + std::wstring(exeName));
        if (FileExists(cand)) return cand;
    }
    return {};
}

void ScanChromiumWebApps(const std::wstring& userDataDir,
                         std::wstring_view kind,
                         std::wstring_view proxyExeName,
                         std::wstring_view mainExeName,
                         std::wstring_view aumidPrefix,
                         std::vector<DiscoverableApp>& results,
                         DedupeSet& dedupeKeys) {
    if (userDataDir.empty() || !DirectoryExists(userDataDir)) return;

    bool isEdge = (kind == TargetKinds::EdgePwa);
    std::wstring proxyPath = FindBrowserExecutable(proxyExeName, isEdge);
    if (proxyPath.empty()) proxyPath = FindBrowserExecutable(mainExeName, isEdge);
    if (proxyPath.empty()) return;

    WIN32_FIND_DATAW pfd{};
    HANDLE hProf = FindFirstFileExW(CombinePath(userDataDir, L"*").c_str(), FindExInfoBasic, &pfd,
                                    FindExSearchLimitToDirectories, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (hProf == INVALID_HANDLE_VALUE) return;

    std::wstring proxyDir = GetDirectoryName(proxyPath);
    do {
        if ((pfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
        if (pfd.cFileName[0] == L'.') continue;

        std::wstring profileName = pfd.cFileName;
        std::wstring webAppsDir = CombinePath(CombinePath(userDataDir, profileName), L"Web Applications");
        if (!DirectoryExists(webAppsDir)) continue;

        WIN32_FIND_DATAW cfd{};
        HANDLE hCrx = FindFirstFileExW(CombinePath(webAppsDir, L"_crx_*").c_str(), FindExInfoBasic, &cfd,
                                       FindExSearchLimitToDirectories, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (hCrx == INVALID_HANDLE_VALUE) continue;

        do {
            if ((cfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
            std::wstring folderName = cfd.cFileName;
            if (folderName.size() <= 5) continue;
            std::wstring appId = folderName.substr(5);

            std::wstring dedupeKey = std::wstring(kind) + L":" + appId;
            if (dedupeKeys.find(dedupeKey) != dedupeKeys.end()) continue;

            std::wstring crxDir = CombinePath(webAppsDir, folderName);
            WIN32_FIND_DATAW ifd{};
            HANDLE hIco = FindFirstFileExW(CombinePath(crxDir, L"*.ico").c_str(), FindExInfoBasic, &ifd,
                                           FindExSearchNameMatch, nullptr, 0);
            if (hIco == INVALID_HANDLE_VALUE) continue;
            std::wstring icoName = ifd.cFileName;
            FindClose(hIco);

            std::wstring appName = GetFileNameWithoutExtension(icoName);
            if (TrimWideView(appName).empty()) continue;

            dedupeKeys.insert(dedupeKey);

            DiscoverableApp app;
            app.name = std::move(appName);
            app.kind = std::wstring(kind);
            app.target = proxyPath;
            app.arguments = L"--profile-directory=\"" + profileName + L"\" --app-id=" + appId;
            app.workingDirectory = proxyDir;
            app.appUserModelId = std::wstring(aumidPrefix) + L"._crx_" + appId;
            app.executablePath = proxyPath;
            app.iconPath = CombinePath(crxDir, icoName);
            app.iconIndex = 0;
            app.UpdateSubtitle();
            results.push_back(std::move(app));
        } while (FindNextFileW(hCrx, &cfd));
        FindClose(hCrx);
    } while (FindNextFileW(hProf, &pfd));
    FindClose(hProf);
}

// Native COM enumeration of FOLDERID_AppsFolder (zero Shell.Application IDispatch overhead!)
void ScanAppsFolderUwp(std::vector<DiscoverableApp>& results, DedupeSet& dedupeKeys) {
    std::unordered_map<std::wstring, size_t, CaseInsensitiveHash, CaseInsensitiveEqual> existingPwaByName;
    for (size_t i = 0; i < results.size(); ++i) {
        if (results[i].kind == TargetKinds::EdgePwa || results[i].kind == TargetKinds::ChromePwa) {
            existingPwaByName.try_emplace(results[i].name, i);
        }
    }

    ComPtr<IShellItem> appsFolder;
    if (FAILED(SHGetKnownFolderItem(guids::kFOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr,
                                    guids::kIID_IShellItem, appsFolder.PutVoid())) || !appsFolder) {
        return;
    }

    ComPtr<IEnumShellItems> enumerator;
    if (FAILED(appsFolder->BindToHandler(nullptr, guids::kBHID_EnumItems,
                                         guids::kIID_IEnumShellItems, enumerator.PutVoid())) || !enumerator) {
        return;
    }

    // Batch fetch 32 items at a time for minimal COM marshaling overhead
    IShellItem* batch[32] = {};
    ULONG fetched = 0;
    while (SUCCEEDED(enumerator->Next(32, batch, &fetched)) && fetched > 0) {
        for (ULONG i = 0; i < fetched; ++i) {
            ComPtr<IShellItem> item(batch[i]);
            batch[i] = nullptr;

            PWSTR rawPath = nullptr;
            if (FAILED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &rawPath)) || !rawPath) {
                continue;
            }
            std::wstring path(rawPath);
            CoTaskMemFree(rawPath);

            if (TrimWideView(path).empty() || path.find(L'\\') != std::wstring::npos || path.find(L':') != std::wstring::npos) {
                continue;
            }

            bool isPwaAumid = TargetKinds::IsPwaAumid(path);
            if (!isPwaAumid && path.find(L'!') == std::wstring::npos) continue;

            PWSTR rawName = nullptr;
            if (FAILED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &rawName)) || !rawName) {
                continue;
            }
            std::wstring name(rawName);
            CoTaskMemFree(rawName);

            if (TrimWideView(name).empty() || ShouldIgnoreName(name)) continue;

            auto itPwa = existingPwaByName.find(name);
            if (itPwa != existingPwaByName.end()) {
                if (results[itPwa->second].appUserModelId.empty()) {
                    results[itPwa->second].appUserModelId = path;
                }
                continue;
            }

            if (!dedupeKeys.insert(L"aumid:" + path).second) continue;
            if (!dedupeKeys.insert(L"name:appsfolder:" + name).second) continue;

            std::wstring kind;
            if (isPwaAumid) {
                kind = StartsWithIgnoreCase(path, L"Chrome") ? TargetKinds::ChromePwa : TargetKinds::EdgePwa;
            } else if (TargetKinds::IsSystemUwpAumid(path)) {
                kind = TargetKinds::Uwp;
            } else {
                kind = TargetKinds::StartMenu;
            }

            DiscoverableApp app;
            app.name = std::move(name);
            app.kind = std::move(kind);
            app.target = L"shell:AppsFolder\\" + path;
            app.appUserModelId = std::move(path);
            app.UpdateSubtitle();
            results.push_back(std::move(app));
        }
    }
}

// ---------------- Icon extraction & monochrome theme adaptation ----------------

void RecolorPremul(std::vector<uint8_t>& px, uint8_t tr, uint8_t tg, uint8_t tb) {
    for (size_t i = 0; i + 3 < px.size(); i += 4) {
        uint8_t a = px[i + 3];
        if (a == 0) continue;
        px[i + 0] = static_cast<uint8_t>((tb * a) / 255);
        px[i + 1] = static_cast<uint8_t>((tg * a) / 255);
        px[i + 2] = static_cast<uint8_t>((tr * a) / 255);
    }
}

void AdaptMonochromeIcon(std::vector<uint8_t>& px, bool isDarkTheme) {
    bool hasAlpha = false;
    int opaqueCount = 0;
    int nearWhiteCount = 0;
    int nearBlackCount = 0;

    for (size_t i = 0; i + 3 < px.size(); i += 4) {
        uint8_t a = px[i + 3];
        if (a != 0) hasAlpha = true;
        if (a > 24) {
            ++opaqueCount;
            int r = (px[i + 2] * 255) / a;
            int g = (px[i + 1] * 255) / a;
            int b = (px[i + 0] * 255) / a;
            if (r > 215 && g > 215 && b > 215) ++nearWhiteCount;
            if (r < 40 && g < 40 && b < 40) ++nearBlackCount;
        }
    }

    if (hasAlpha && opaqueCount > 0) {
        if (!isDarkTheme && (nearWhiteCount * 100 / opaqueCount) >= 92) {
            RecolorPremul(px, 30, 41, 59); // #1E293B
        } else if (isDarkTheme && (nearBlackCount * 100 / opaqueCount) >= 92) {
            RecolorPremul(px, 241, 245, 249); // #F1F5F9
        }
    }
}

IconBitmap DownsamplePremul(const IconBitmap& src, int dstW, int dstH) {
    if (!src.IsValid() || dstW <= 0 || dstH <= 0) return {};
    if (src.width == dstW && src.height == dstH) return src;

    IconBitmap dst;
    dst.width = dstW;
    dst.height = dstH;
    dst.bgra.resize(static_cast<size_t>(dstW) * dstH * 4);

    float scaleX = static_cast<float>(src.width) / dstW;
    float scaleY = static_cast<float>(src.height) / dstH;

    for (int y = 0; y < dstH; ++y) {
        float y0 = y * scaleY;
        float y1 = (y + 1) * scaleY;
        int iy0 = std::max(0, static_cast<int>(std::floor(y0)));
        int iy1 = std::min(src.height - 1, static_cast<int>(std::ceil(y1)) - 1);
        if (iy1 < iy0) iy1 = iy0;

        for (int x = 0; x < dstW; ++x) {
            float x0 = x * scaleX;
            float x1 = (x + 1) * scaleX;
            int ix0 = std::max(0, static_cast<int>(std::floor(x0)));
            int ix1 = std::min(src.width - 1, static_cast<int>(std::ceil(x1)) - 1);
            if (ix1 < ix0) ix1 = ix0;

            float sb = 0, sg = 0, sr = 0, sa = 0, wsum = 0;
            for (int sy = iy0; sy <= iy1; ++sy) {
                float wy = std::min(y1, static_cast<float>(sy + 1)) - std::max(y0, static_cast<float>(sy));
                if (wy <= 0) wy = 1.0f;
                for (int sx = ix0; sx <= ix1; ++sx) {
                    float wx = std::min(x1, static_cast<float>(sx + 1)) - std::max(x0, static_cast<float>(sx));
                    if (wx <= 0) wx = 1.0f;
                    float w = wx * wy;
                    size_t idx = (static_cast<size_t>(sy) * src.width + sx) * 4;
                    sb += src.bgra[idx + 0] * w;
                    sg += src.bgra[idx + 1] * w;
                    sr += src.bgra[idx + 2] * w;
                    sa += src.bgra[idx + 3] * w;
                    wsum += w;
                }
            }
            if (wsum <= 0) wsum = 1.0f;
            size_t di = (static_cast<size_t>(y) * dstW + x) * 4;
            dst.bgra[di + 0] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(sb / wsum)), 0, 255));
            dst.bgra[di + 1] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(sg / wsum)), 0, 255));
            dst.bgra[di + 2] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(sr / wsum)), 0, 255));
            dst.bgra[di + 3] = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(sa / wsum)), 0, 255));
        }
    }
    return dst;
}

IconBitmap HBitmapToIconBitmap(HBITMAP hBitmap, bool isDarkTheme, bool adaptMonochrome, int targetSize) {
    BITMAP bm{};
    if (!hBitmap || GetObjectW(hBitmap, sizeof(BITMAP), &bm) == 0 ||
        bm.bmWidth <= 0 || bm.bmHeight <= 0 || bm.bmWidth > 2048 || bm.bmHeight > 2048) {
        return {};
    }

    IconBitmap raw;
    raw.width = bm.bmWidth;
    raw.height = bm.bmHeight;
    raw.bgra.resize(static_cast<size_t>(raw.width) * raw.height * 4);

    BITMAPINFOHEADER bmi{};
    bmi.biSize = sizeof(BITMAPINFOHEADER);
    bmi.biWidth = raw.width;
    bmi.biHeight = -raw.height;
    bmi.biPlanes = 1;
    bmi.biBitCount = 32;
    bmi.biCompression = BI_RGB;

    HDC hdc = GetDC(nullptr);
    int lines = GetDIBits(hdc, hBitmap, 0, static_cast<UINT>(raw.height), raw.bgra.data(),
                          reinterpret_cast<BITMAPINFO*>(&bmi), DIB_RGB_COLORS);
    ReleaseDC(nullptr, hdc);
    if (lines == 0) return {};

    bool hasAlpha = false;
    for (size_t i = 3; i < raw.bgra.size(); i += 4) {
        if (raw.bgra[i] != 0) { hasAlpha = true; break; }
    }
    if (!hasAlpha) {
        for (size_t i = 3; i < raw.bgra.size(); i += 4) raw.bgra[i] = 255;
    }

    if (adaptMonochrome) {
        AdaptMonochromeIcon(raw.bgra, isDarkTheme);
    }
    return (targetSize > 0) ? DownsamplePremul(raw, targetSize, targetSize) : raw;
}

IconBitmap HIconToIconBitmap(HICON hIcon, int targetSize) {
    if (!hIcon) return {};
    ICONINFO ii{};
    if (!GetIconInfo(hIcon, &ii)) return {};

    int w = 32, h = 32;
    BITMAP bm{};
    if (ii.hbmColor && GetObjectW(ii.hbmColor, sizeof(BITMAP), &bm)) {
        w = bm.bmWidth;
        h = bm.bmHeight;
    } else if (ii.hbmMask && GetObjectW(ii.hbmMask, sizeof(BITMAP), &bm)) {
        w = bm.bmWidth;
        h = bm.bmHeight / 2;
    }
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    if (w <= 0 || h <= 0) { w = 32; h = 32; }

    // Use WIC CreateBitmapFromHICON for perfect alpha + mask handling!
    ComPtr<IWICImagingFactory> wic;
    if (SUCCEEDED(CoCreateInstance(guids::kCLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   guids::kIID_IWICImagingFactory, wic.PutVoid())) && wic) {
        ComPtr<IWICBitmap> wicBmp;
        if (SUCCEEDED(wic->CreateBitmapFromHICON(hIcon, wicBmp.Put())) && wicBmp) {
            UINT bw = 0, bh = 0;
            wicBmp->GetSize(&bw, &bh);
            ComPtr<IWICFormatConverter> conv;
            if (bw > 0 && bh > 0 && bw <= 2048 && bh <= 2048 &&
                SUCCEEDED(wic->CreateFormatConverter(conv.Put())) &&
                SUCCEEDED(conv->Initialize(wicBmp.Get(), guids::kGUID_WICPixelFormat32bppPBGRA,
                                           WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
                IconBitmap raw;
                raw.width = static_cast<int>(bw);
                raw.height = static_cast<int>(bh);
                raw.bgra.resize(static_cast<size_t>(bw) * bh * 4);
                if (SUCCEEDED(conv->CopyPixels(nullptr, bw * 4, static_cast<UINT>(raw.bgra.size()), raw.bgra.data()))) {
                    return (targetSize > 0) ? DownsamplePremul(raw, targetSize, targetSize) : raw;
                }
            }
        }
    }
    return {};
}

IconBitmap LoadImageFileViaWic(const std::wstring& filePath, int targetSize) {
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(guids::kCLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                guids::kIID_IWICImagingFactory, wic.PutVoid())) || !wic) {
        return {};
    }

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wic->CreateDecoderFromFilename(filePath.c_str(), nullptr, GENERIC_READ,
                                              WICDecodeMetadataCacheOnDemand, decoder.Put())) || !decoder) {
        return {};
    }

    UINT frameCount = 0;
    decoder->GetFrameCount(&frameCount);
    if (frameCount == 0) return {};

    UINT bestIdx = 0;
    for (UINT i = 0; i < frameCount; ++i) {
        ComPtr<IWICBitmapFrameDecode> f;
        if (SUCCEEDED(decoder->GetFrame(i, f.Put())) && f) {
            UINT fw = 0, fh = 0;
            f->GetSize(&fw, &fh);
            if (fw >= 32 && fw <= 64) { bestIdx = i; break; }
        }
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(bestIdx, frame.Put())) || !frame) return {};

    UINT fw = 0, fh = 0;
    frame->GetSize(&fw, &fh);
    if (fw == 0 || fh == 0 || fw > 2048 || fh > 2048) return {};

    ComPtr<IWICFormatConverter> conv;
    if (FAILED(wic->CreateFormatConverter(conv.Put())) || !conv) return {};
    if (FAILED(conv->Initialize(frame.Get(), guids::kGUID_WICPixelFormat32bppPBGRA,
                                WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return {};
    }

    IconBitmap raw;
    raw.width = static_cast<int>(fw);
    raw.height = static_cast<int>(fh);
    raw.bgra.resize(static_cast<size_t>(fw) * fh * 4);
    if (FAILED(conv->CopyPixels(nullptr, fw * 4, static_cast<UINT>(raw.bgra.size()), raw.bgra.data()))) {
        return {};
    }
    return (targetSize > 0) ? DownsamplePremul(raw, targetSize, targetSize) : raw;
}

std::wstring FindAppxPackageRoot(std::wstring_view pkgNamePrefix, std::wstring_view pubSuffix) {
    constexpr const wchar_t* kRegPath =
        L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages";
    HKEY hPackages = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegPath, 0, KEY_READ, &hPackages) != ERROR_SUCCESS) return {};

    wchar_t subName[256];
    DWORD idx = 0;
    std::wstring result;
    while (true) {
        DWORD subLen = static_cast<DWORD>(std::size(subName));
        if (RegEnumKeyExW(hPackages, idx++, subName, &subLen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
            break;
        }
        std::wstring_view sv(subName, subLen);
        if (StartsWithIgnoreCase(sv, pkgNamePrefix) && EndsWithIgnoreCase(sv, pubSuffix)) {
            HKEY hPkg = nullptr;
            if (RegOpenKeyExW(hPackages, subName, 0, KEY_READ, &hPkg) == ERROR_SUCCESS) {
                std::wstring root;
                if (ReadRegStringValue(hPkg, L"PackageRootFolder", root) && DirectoryExists(root)) {
                    result = std::move(root);
                }
                RegCloseKey(hPkg);
                if (!result.empty()) break;
            }
        }
    }
    RegCloseKey(hPackages);
    return result;
}

std::wstring ExtractXmlAttr(std::wstring_view tag, std::wstring_view attrName) {
    int pos = FindIgnoreCase(tag, attrName);
    while (pos >= 0) {
        size_t after = static_cast<size_t>(pos) + attrName.size();
        while (after < tag.size() && IsWideSpace(tag[after])) ++after;
        if (after < tag.size() && tag[after] == L'=') {
            ++after;
            while (after < tag.size() && IsWideSpace(tag[after])) ++after;
            if (after < tag.size() && (tag[after] == L'"' || tag[after] == L'\'')) {
                wchar_t q = tag[after++];
                size_t end = tag.find(q, after);
                if (end != std::wstring_view::npos) {
                    return std::wstring(tag.substr(after, end - after));
                }
            }
        }
        int next = FindIgnoreCase(tag.substr(static_cast<size_t>(pos) + 1), attrName);
        if (next < 0) break;
        pos = pos + 1 + next;
    }
    return {};
}

std::wstring ReadLogoFromAppxManifest(const std::wstring& manifestPath, std::wstring_view appId) {
    HANDLE h = CreateFileW(manifestPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > 1024 * 1024) {
        CloseHandle(h);
        return {};
    }
    std::string raw(static_cast<size_t>(sz.QuadPart), '\0');
    DWORD read = 0;
    ReadFile(h, raw.data(), static_cast<DWORD>(raw.size()), &read, nullptr);
    CloseHandle(h);
    raw.resize(read);

    std::wstring xml = Utf8ToWide(raw);

    // Search for <Application ... Id="..."> ... <...VisualElements ... Square44x44Logo="...">
    size_t searchPos = 0;
    std::wstring fallbackLogo;
    while (true) {
        int appPos = FindIgnoreCase(std::wstring_view(xml).substr(searchPos), L"<Application");
        if (appPos < 0) break;
        size_t start = searchPos + static_cast<size_t>(appPos);
        size_t openEnd = xml.find(L'>', start);
        if (openEnd == std::wstring::npos) break;
        int closePos = FindIgnoreCase(std::wstring_view(xml).substr(openEnd), L"</Application>");
        size_t blockEnd = (closePos >= 0) ? (openEnd + static_cast<size_t>(closePos)) : xml.size();

        std::wstring_view appTag(xml.data() + start, openEnd - start + 1);
        std::wstring id = ExtractXmlAttr(appTag, L"Id");

        std::wstring_view block(xml.data() + openEnd, blockEnd - openEnd);
        int vePos = FindIgnoreCase(block, L"VisualElements");
        if (vePos >= 0) {
            size_t veEnd = block.find(L'>', static_cast<size_t>(vePos));
            if (veEnd != std::wstring_view::npos) {
                std::wstring_view veTag = block.substr(static_cast<size_t>(vePos), veEnd - static_cast<size_t>(vePos) + 1);
                std::wstring logo = ExtractXmlAttr(veTag, L"Square44x44Logo");
                if (logo.empty()) logo = ExtractXmlAttr(veTag, L"Square150x150Logo");
                if (!logo.empty()) {
                    if (EqualsIgnoreCase(id, appId)) return logo;
                    if (fallbackLogo.empty()) fallbackLogo = std::move(logo);
                }
            }
        }
        searchPos = blockEnd;
    }

    if (!fallbackLogo.empty()) return fallbackLogo;

    int logoTag = FindIgnoreCase(xml, L"<Logo>");
    if (logoTag >= 0) {
        size_t start = static_cast<size_t>(logoTag) + 6;
        int end = FindIgnoreCase(std::wstring_view(xml).substr(start), L"</Logo>");
        if (end > 0) return TrimWide(std::wstring_view(xml).substr(start, static_cast<size_t>(end)));
    }
    return {};
}

std::wstring ResolveBestThemeLogoFile(const std::wstring& pkgRoot, std::wstring logoRel, bool isDarkTheme) {
    for (wchar_t& c : logoRel) if (c == L'/') c = L'\\';
    // Prevent path traversal (CWE-22) out of package root
    if (logoRel.empty() || logoRel[0] == L'\\' || logoRel.find(L':') != std::wstring::npos) return {};
    for (wchar_t c : logoRel) {
        if (c < 0x20 || c == L'"' || c == L'<' || c == L'>' || c == L'|' || c == L'*' || c == L'?') return {};
    }
    size_t pos = 0;
    while (pos < logoRel.size()) {
        size_t sep = logoRel.find(L'\\', pos);
        std::wstring_view seg = (sep == std::wstring::npos)
            ? std::wstring_view(logoRel).substr(pos)
            : std::wstring_view(logoRel).substr(pos, sep - pos);
        if (seg == L"..") return {};
        if (sep == std::wstring::npos) break;
        pos = sep + 1;
    }

    std::wstring fullBase = CombinePath(pkgRoot, logoRel);
    wchar_t canonRoot[MAX_PATH * 4] = {};
    wchar_t canonBase[MAX_PATH * 4] = {};
    DWORD rLen = GetFullPathNameW(pkgRoot.c_str(), static_cast<DWORD>(std::size(canonRoot)), canonRoot, nullptr);
    DWORD bLen = GetFullPathNameW(fullBase.c_str(), static_cast<DWORD>(std::size(canonBase)), canonBase, nullptr);
    if (rLen == 0 || bLen == 0) return {};
    std::wstring rootPrefix(canonRoot, rLen);
    if (!rootPrefix.empty() && rootPrefix.back() != L'\\') rootPrefix.push_back(L'\\');
    if (!StartsWithIgnoreCase(std::wstring_view(canonBase, bLen), rootPrefix)) return {};

    std::wstring dir = GetDirectoryName(fullBase);
    std::wstring stem = GetFileNameWithoutExtension(fullBase);
    std::wstring ext = GetExtension(fullBase);
    if (dir.empty() || !DirectoryExists(dir)) return {};

    const wchar_t* preferred = isDarkTheme ? L"_altform-unplated" : L"_altform-lightunplated";
    const wchar_t* fallback = isDarkTheme ? L"_altform-lightunplated" : L"_altform-unplated";
    static constexpr int kSizes[] = { 48, 64, 44, 32, 60, 72, 80, 96, 256, 40, 36, 30, 24 };

    for (int s : kSizes) {
        std::wstring cand = CombinePath(dir, stem + L".targetsize-" + IntToWStr(s) + preferred + ext);
        if (FileExists(cand)) return cand;
    }

    const std::wstring scaleCandidates[] = {
        CombinePath(dir, stem + L".scale-200" + ext),
        CombinePath(dir, stem + L".scale-150" + ext),
        CombinePath(dir, stem + L".scale-125" + ext),
        CombinePath(dir, stem + L".scale-100" + ext),
        fullBase
    };
    for (const auto& c : scaleCandidates) {
        if (FileExists(c)) return c;
    }

    for (int s : kSizes) {
        std::wstring cand = CombinePath(dir, stem + L".targetsize-" + IntToWStr(s) + fallback + ext);
        if (FileExists(cand)) return cand;
    }
    return {};
}

IconBitmap TryLoadAppxManifestLogo(std::wstring_view aumid, bool isDarkTheme, int targetSize) {
    size_t bang = aumid.find(L'!');
    if (bang == std::wstring_view::npos || bang == 0) return {};

    std::wstring_view pfn = aumid.substr(0, bang);
    std::wstring_view appId = aumid.substr(bang + 1);
    size_t lastUnderscore = pfn.rfind(L'_');
    if (lastUnderscore == std::wstring_view::npos || lastUnderscore == 0) return {};

    std::wstring pkgNamePrefix = std::wstring(pfn.substr(0, lastUnderscore)) + L"_";
    std::wstring pubSuffix = L"__" + std::wstring(pfn.substr(lastUnderscore + 1));

    std::wstring pkgRoot = FindAppxPackageRoot(pkgNamePrefix, pubSuffix);
    if (pkgRoot.empty()) return {};

    std::wstring manifestPath = CombinePath(pkgRoot, L"AppxManifest.xml");
    if (!FileExists(manifestPath)) return {};

    std::wstring logoRel = ReadLogoFromAppxManifest(manifestPath, appId);
    if (logoRel.empty()) return {};

    std::wstring bestFile = ResolveBestThemeLogoFile(pkgRoot, logoRel, isDarkTheme);
    if (bestFile.empty() || !FileExists(bestFile)) return {};

    return LoadImageFileViaWic(bestFile, targetSize);
}

} // namespace

std::wstring AppDiscoveryService::ExtractChromiumAppId(std::wstring_view args) {
    if (args.empty()) return {};
    int idx = FindIgnoreCase(args, L"--app-id=");
    if (idx < 0) return {};
    size_t start = static_cast<size_t>(idx) + 9;
    if (start >= args.size()) return {};
    size_t end = start;
    while (end < args.size() && !IsWideSpace(args[end]) && args[end] != L'"') ++end;
    return (end > start) ? std::wstring(args.substr(start, end - start)) : std::wstring();
}

std::vector<DiscoverableApp> AppDiscoveryService::DiscoverAll(bool prepareSearch) {
    EnsureComInitialized();
    std::vector<DiscoverableApp> results;
    results.reserve(256);
    DedupeSet dedupeKeys;
    dedupeKeys.reserve(512);

    // Run shell:AppsFolder enumeration in parallel on a worker STA thread while main thread scans Start Menu + Chromium WebApps
    struct AppsFolderTask {
        std::vector<DiscoverableApp> apps;
        DedupeSet dedupe;
    };
    AppsFolderTask uwpTask;
    HANDLE hUwpThread = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
        auto* t = static_cast<AppsFolderTask*>(p);
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ScanAppsFolderUwp(t->apps, t->dedupe);
        if (SUCCEEDED(hr)) CoUninitialize();
        return 0;
    }, &uwpTask, 0, nullptr);

    ReusableLinkReader linkReader;
    linkReader.Init();

    // 1. Start Menu (user + common)
    ScanStartMenuFolder(GetKnownFolder(guids::kFOLDERID_Programs), linkReader, results, dedupeKeys);
    ScanStartMenuFolder(GetKnownFolder(guids::kFOLDERID_CommonPrograms), linkReader, results, dedupeKeys);

    // 2. Edge & Chrome local Web Applications
    std::wstring localAppData = GetKnownFolder(guids::kFOLDERID_LocalAppData);
    if (!localAppData.empty()) {
        ScanChromiumWebApps(CombinePath(localAppData, L"Microsoft\\Edge\\User Data"),
                            TargetKinds::EdgePwa, L"msedge_proxy.exe", L"msedge.exe", L"MSEdge",
                            results, dedupeKeys);
        ScanChromiumWebApps(CombinePath(localAppData, L"Google\\Chrome\\User Data"),
                            TargetKinds::ChromePwa, L"chrome_proxy.exe", L"chrome.exe", L"Chrome",
                            results, dedupeKeys);
    }

    // 3. Merge parallel shell:AppsFolder results (deduplicating against Start Menu & Chromium PWAs)
    if (hUwpThread) {
        WaitForSingleObject(hUwpThread, INFINITE);
        CloseHandle(hUwpThread);

        std::unordered_map<std::wstring, size_t, CaseInsensitiveHash, CaseInsensitiveEqual> existingPwaByName;
        for (size_t i = 0; i < results.size(); ++i) {
            if (results[i].kind == TargetKinds::EdgePwa || results[i].kind == TargetKinds::ChromePwa) {
                existingPwaByName.try_emplace(results[i].name, i);
            }
        }
        for (auto& uwpApp : uwpTask.apps) {
            auto itPwa = existingPwaByName.find(uwpApp.name);
            if (itPwa != existingPwaByName.end()) {
                if (results[itPwa->second].appUserModelId.empty()) {
                    results[itPwa->second].appUserModelId = uwpApp.appUserModelId;
                }
                continue;
            }
            if (!dedupeKeys.insert(L"aumid:" + uwpApp.appUserModelId).second) continue;
            if (!dedupeKeys.insert(L"name:appsfolder:" + uwpApp.name).second) continue;
            results.push_back(std::move(uwpApp));
        }
    } else {
        ScanAppsFolderUwp(results, dedupeKeys);
    }

    if (prepareSearch) {
        for (auto& app : results) {
            PinyinMatcher::BuildSearchTokens(app.name, app.searchTokens);
        }
    }

    std::sort(results.begin(), results.end(), [](const DiscoverableApp& a, const DiscoverableApp& b) {
        return CompareLocalizedIgnoreCase(a.name, b.name) < 0;
    });

    return results;
}

void AppDiscoveryService::DiscoverAsync(std::function<void(std::vector<DiscoverableApp>)> onCompleted, bool prepareSearch) {
    struct AsyncTask {
        std::function<void(std::vector<DiscoverableApp>)> cb;
        bool prepareSearch;
    };
    auto* task = new AsyncTask{ std::move(onCompleted), prepareSearch };
    HANDLE h = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
        std::unique_ptr<AsyncTask> t(static_cast<AsyncTask*>(p));
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        auto apps = DiscoverAll(t->prepareSearch);
        if (SUCCEEDED(hr)) CoUninitialize();
        if (t->cb) t->cb(std::move(apps));
        return 0;
    }, task, 0, nullptr);
    if (h) CloseHandle(h);
    else delete task;
}

IconBitmap AppDiscoveryService::ExtractShellItemIcon(const std::wstring& parsingName, bool isDarkTheme, int targetSize) {
    if (parsingName.empty()) return {};

    std::wstring_view aumid = parsingName;
    if (StartsWithIgnoreCase(aumid, L"shell:AppsFolder\\")) {
        aumid.remove_prefix(17);
    }

    IconBitmap manifestLogo = TryLoadAppxManifestLogo(aumid, isDarkTheme, targetSize);
    if (manifestLogo.IsValid()) return manifestLogo;

    ComPtr<IShellItemImageFactory> factory;
    if (FAILED(SHCreateItemFromParsingName(parsingName.c_str(), nullptr,
                                           guids::kIID_IShellItemImageFactory, factory.PutVoid())) || !factory) {
        return {};
    }

    SIZE sz{ 48, 48 };
    HBITMAP hbm = nullptr;
    static constexpr int kFlags[] = { SIIGBF_BIGGERSIZEOK | SIIGBF_ICONONLY, SIIGBF_RESIZETOFIT, SIIGBF_ICONONLY };
    for (int f : kFlags) {
        if (SUCCEEDED(factory->GetImage(sz, f, &hbm)) && hbm) break;
        hbm = nullptr;
    }
    if (!hbm) return {};

    IconBitmap bmp = HBitmapToIconBitmap(hbm, isDarkTheme, true, targetSize);
    DeleteObject(hbm);
    return bmp;
}

IconBitmap AppDiscoveryService::ExtractIconBitmap(const std::wstring& primaryPath,
                                                  int iconIndex,
                                                  const std::wstring& fallbackPath,
                                                  bool isDarkTheme,
                                                  int targetSize) {
    std::wstring expandedPrimary = ExpandEnvStrings(primaryPath);
    std::wstring expandedFallback = ExpandEnvStrings(fallbackPath);

    if (StartsWithIgnoreCase(expandedPrimary, L"shell:AppsFolder\\")) {
        return ExtractShellItemIcon(expandedPrimary, isDarkTheme, targetSize);
    }

    std::wstring pathToUse = expandedPrimary;
    if (pathToUse.empty() || !FileExists(pathToUse)) {
        pathToUse = expandedFallback;
    }
    if (pathToUse.empty()) return {};

    if (StartsWithIgnoreCase(pathToUse, L"shell:AppsFolder\\")) {
        return ExtractShellItemIcon(pathToUse, isDarkTheme, targetSize);
    }

    if (EndsWithIgnoreCase(pathToUse, L".ico") && FileExists(pathToUse)) {
        IconBitmap ico = LoadImageFileViaWic(pathToUse, targetSize);
        if (ico.IsValid()) return ico;
    }

    if ((iconIndex != 0 || EndsWithIgnoreCase(pathToUse, L".exe") || EndsWithIgnoreCase(pathToUse, L".dll")) &&
        FileExists(pathToUse)) {
        HICON hLarge = nullptr;
        UINT count = ExtractIconExW(pathToUse.c_str(), iconIndex, &hLarge, nullptr, 1);
        if (count > 0 && hLarge) {
            IconBitmap bmp = HIconToIconBitmap(hLarge, targetSize);
            DestroyIcon(hLarge);
            if (bmp.IsValid()) return bmp;
        }
    }

    SHFILEINFOW shfi{};
    UINT flags = SHGFI_ICON | SHGFI_LARGEICON;
    if (!FileExists(pathToUse) && !DirectoryExists(pathToUse)) {
        flags |= SHGFI_USEFILEATTRIBUTES;
    }
    if (SHGetFileInfoW(pathToUse.c_str(), FILE_ATTRIBUTE_NORMAL, &shfi, sizeof(shfi), flags) && shfi.hIcon) {
        IconBitmap bmp = HIconToIconBitmap(shfi.hIcon, targetSize);
        DestroyIcon(shfi.hIcon);
        return bmp;
    }
    return {};
}

} // namespace keyvoke

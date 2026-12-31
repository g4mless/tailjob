#include "QsvEncoder.h"
#include "Encoder.h"

#include <d3d11.h>
#include <d3d9.h>
#include <dxgi.h>
#include <dxva2api.h>
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace tv {
namespace {

using FnDirect3DCreate9Ex = HRESULT(WINAPI*)(UINT, IDirect3D9Ex**);
using FnDXVA2CreateDirect3DDeviceManager9 = HRESULT(WINAPI*)(UINT*, IDirect3DDeviceManager9**);

const char* mfxStatusName(mfx::mfxStatus st) {
    switch (st) {
    case mfx::MFX_ERR_NONE:                     return "MFX_ERR_NONE";
    case mfx::MFX_ERR_UNKNOWN:                  return "MFX_ERR_UNKNOWN";
    case mfx::MFX_ERR_NULL_PTR:                 return "MFX_ERR_NULL_PTR";
    case mfx::MFX_ERR_UNSUPPORTED:              return "MFX_ERR_UNSUPPORTED";
    case mfx::MFX_ERR_MEMORY_ALLOC:             return "MFX_ERR_MEMORY_ALLOC";
    case mfx::MFX_ERR_NOT_ENOUGH_BUFFER:        return "MFX_ERR_NOT_ENOUGH_BUFFER";
    case mfx::MFX_ERR_INVALID_HANDLE:           return "MFX_ERR_INVALID_HANDLE";
    case mfx::MFX_ERR_LOCK_MEMORY:              return "MFX_ERR_LOCK_MEMORY";
    case mfx::MFX_ERR_NOT_INITIALIZED:          return "MFX_ERR_NOT_INITIALIZED";
    case mfx::MFX_ERR_NOT_FOUND:                return "MFX_ERR_NOT_FOUND";
    case mfx::MFX_ERR_MORE_DATA:                return "MFX_ERR_MORE_DATA";
    case mfx::MFX_ERR_MORE_SURFACE:             return "MFX_ERR_MORE_SURFACE";
    case mfx::MFX_ERR_ABORTED:                  return "MFX_ERR_ABORTED";
    case mfx::MFX_ERR_DEVICE_LOST:              return "MFX_ERR_DEVICE_LOST";
    case mfx::MFX_ERR_INCOMPATIBLE_VIDEO_PARAM: return "MFX_ERR_INCOMPATIBLE_VIDEO_PARAM";
    case mfx::MFX_ERR_INVALID_VIDEO_PARAM:      return "MFX_ERR_INVALID_VIDEO_PARAM";
    case mfx::MFX_ERR_UNDEFINED_BEHAVIOR:       return "MFX_ERR_UNDEFINED_BEHAVIOR";
    case mfx::MFX_ERR_DEVICE_FAILED:            return "MFX_ERR_DEVICE_FAILED";
    case mfx::MFX_ERR_MORE_BITSTREAM:           return "MFX_ERR_MORE_BITSTREAM";
    default:                                    return "MFX_ERR";
    }
}

void setMfxError(mfx::mfxStatus st, const char* op, std::string* err) {
    if (!err) return;
    char buf[160];
    std::snprintf(buf, sizeof(buf), "%s (%s %d)", op, mfxStatusName(st), static_cast<int>(st));
    *err = buf;
}

bool adapterLuidFromD3D11(ID3D11Device* device, LUID& outLuid) {
    if (!device) return false;
    ComPtr<IDXGIDevice> dxgi;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgi)))) return false;
    ComPtr<IDXGIAdapter> adapter;
    if (FAILED(dxgi->GetAdapter(&adapter))) return false;
    DXGI_ADAPTER_DESC desc{};
    if (FAILED(adapter->GetDesc(&desc))) return false;
    outLuid = desc.AdapterLuid;
    return true;
}

bool readRegString(HKEY root, const wchar_t* subKey, const wchar_t* valueName, std::wstring& out) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    DWORD type = 0;
    DWORD size = 0;
    LONG rc = RegQueryValueExW(key, valueName, nullptr, &type, nullptr, &size);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size < sizeof(wchar_t)) {
        RegCloseKey(key);
        return false;
    }
    std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
    rc = RegQueryValueExW(key, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS) return false;
    while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    if (type == REG_EXPAND_SZ) {
        DWORD expanded = ExpandEnvironmentStringsW(buf.c_str(), nullptr, 0);
        if (expanded > 1) {
            std::wstring expBuf(expanded, L'\0');
            ExpandEnvironmentStringsW(buf.c_str(), expBuf.data(), expanded);
            while (!expBuf.empty() && expBuf.back() == L'\0') expBuf.pop_back();
            out = std::move(expBuf);
            return !out.empty();
        }
    }
    out = std::move(buf);
    return !out.empty();
}

bool fileExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void collectDispatchPaths(HKEY root, std::vector<std::wstring>& outPaths) {
    static constexpr const wchar_t* kDispatchKey = L"Software\\Intel\\MediaSDK\\Dispatch";
#ifdef _WIN64
    static constexpr const wchar_t* kDllName = L"libmfxhw64.dll";
#else
    static constexpr const wchar_t* kDllName = L"libmfxhw32.dll";
#endif

    HKEY dispatchKey = nullptr;
    if (RegOpenKeyExW(root, kDispatchKey, 0, KEY_READ, &dispatchKey) != ERROR_SUCCESS) return;

    DWORD index = 0;
    wchar_t subName[256]{};
    for (;;) {
        DWORD subLen = static_cast<DWORD>(sizeof(subName) / sizeof(subName[0]));
        LONG rc = RegEnumKeyExW(dispatchKey, index++, subName, &subLen, nullptr, nullptr, nullptr, nullptr);
        if (rc != ERROR_SUCCESS) break;

        std::wstring fullKey = kDispatchKey;
        fullKey.push_back(L'\\');
        fullKey.append(subName, subLen);

        std::wstring dllPath;
        if (readRegString(root, fullKey.c_str(), L"Path", dllPath) && fileExists(dllPath)) {
            outPaths.push_back(std::move(dllPath));
            continue;
        }
        std::wstring storeDir;
        if (readRegString(root, fullKey.c_str(), L"DriverStorePathForMediaSDK", storeDir)) {
            if (!storeDir.empty() && storeDir.back() != L'\\' && storeDir.back() != L'/') {
                storeDir.push_back(L'\\');
            }
            std::wstring candidate = storeDir + kDllName;
            if (fileExists(candidate)) outPaths.push_back(std::move(candidate));
        }
    }
    RegCloseKey(dispatchKey);
}

HMODULE tryLoadMfxDll() {
#ifdef _WIN64
    static constexpr const wchar_t* kDllName = L"libmfxhw64.dll";
#else
    static constexpr const wchar_t* kDllName = L"libmfxhw32.dll";
#endif

    // Check Intel Media SDK Dispatch registry (same mechanism as obs-qsv11.dll).
    // Prefer driver-store / explicit paths installed by legacy Gen 3 (15.33.x) drivers.
    std::vector<std::wstring> candidates;
    collectDispatchPaths(HKEY_LOCAL_MACHINE, candidates);
    collectDispatchPaths(HKEY_CURRENT_USER, candidates);

    // Search newest/last entries first as well as direct entries.
    for (const auto& path : candidates) {
        if (HMODULE mod = LoadLibraryW(path.c_str())) {
            return mod;
        }
    }

    // Standard Windows search path fallback (System32 / Intel driver directory).
    if (HMODULE mod = LoadLibraryW(kDllName)) {
        return mod;
    }

    // Explicit System32 fallback in case DLL search order is restricted.
    wchar_t sysDir[MAX_PATH]{};
    UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        std::wstring path(sysDir, n);
        path.push_back(L'\\');
        path += kDllName;
        if (HMODULE mod = LoadLibraryW(path.c_str())) {
            return mod;
        }
    }
    return nullptr;
}

template <typename T>
bool loadSym(HMODULE mod, const char* name, T& out) {
    out = reinterpret_cast<T>(GetProcAddress(mod, name));
    return out != nullptr;
}

mfx::mfxU16 mapAvcProfile(H264Profile profile) {
    switch (profile) {
    case H264Profile::High: return mfx::MFX_PROFILE_AVC_HIGH;
    case H264Profile::Main: return mfx::MFX_PROFILE_AVC_MAIN;
    default:                return mfx::MFX_PROFILE_AVC_BASELINE;
    }
}

void computeKbpsAndBuffer(int bitrateBps, int fps, mfx::mfxU16& targetKbps, mfx::mfxU16& maxKbps,
                          mfx::mfxU16& bufferKB, mfx::mfxU16& initialDelayKB) {
    const int kbps = std::clamp(bitrateBps / 1000, 100, 60000);
    targetKbps = static_cast<mfx::mfxU16>(kbps);
    maxKbps = static_cast<mfx::mfxU16>(kbps);
    // Low-latency HRD buffer sized for ~0.5s (clamped safely to u16 range).
    const int bufKB = std::clamp(kbps / 16, 64, 8192);
    bufferKB = static_cast<mfx::mfxU16>(bufKB);
    initialDelayKB = static_cast<mfx::mfxU16>(std::max(16, bufKB / 2));
    (void)fps;
}

} // namespace

QsvEncoder::QsvEncoder() = default;

QsvEncoder::~QsvEncoder() {
    close();
}

void QsvEncoder::close() {
    {
        std::lock_guard lk(callbackMutex_);
        packetCallback_ = {};
    }
    std::lock_guard lk(encodeMutex_);
    if (encoderInitialized_ && session_ && fn_.encClose) {
        fn_.encClose(session_);
    }
    encoderInitialized_ = false;
    if (session_ && fn_.close) {
        fn_.close(session_);
    }
    session_ = nullptr;
    surfaces_.clear();
    bitstreamBuf_.clear();
    bitstream_ = {};
    for (auto*& tex : staging_) {
        if (tex) {
            tex->Release();
            tex = nullptr;
        }
    }
    stagingWrite_ = 0;
    stagingPrimed_ = false;
    if (captureContext_) {
        captureContext_->Release();
        captureContext_ = nullptr;
    }
    if (captureDevice_) {
        captureDevice_->Release();
        captureDevice_ = nullptr;
    }
    releaseD3D9();
    if (mfxModule_) {
        FreeLibrary(static_cast<HMODULE>(mfxModule_));
        mfxModule_ = nullptr;
    }
    fn_ = {};
    hasLastPts_ = false;
    lastPts_ = 0;
    lastMfxTime_ = 0;
}

void QsvEncoder::releaseD3D9() {
    if (d3d9Manager_) {
        d3d9Manager_->Release();
        d3d9Manager_ = nullptr;
    }
    if (d3d9Device_) {
        d3d9Device_->Release();
        d3d9Device_ = nullptr;
    }
    if (d3d9_) {
        d3d9_->Release();
        d3d9_ = nullptr;
    }
    if (dxva2Module_) {
        FreeLibrary(static_cast<HMODULE>(dxva2Module_));
        dxva2Module_ = nullptr;
    }
    if (d3d9Module_) {
        FreeLibrary(static_cast<HMODULE>(d3d9Module_));
        d3d9Module_ = nullptr;
    }
    d3d9ResetToken_ = 0;
}

bool QsvEncoder::loadMfxRuntime(std::string* err) {
    HMODULE mod = tryLoadMfxDll();
    if (!mod) {
        if (err) *err = "Intel Media SDK hardware runtime (libmfxhw64.dll) not found";
        return false;
    }
    mfxModule_ = mod;
    const bool ok =
        loadSym(mod, "MFXInit", fn_.init) &&
        loadSym(mod, "MFXClose", fn_.close) &&
        loadSym(mod, "MFXQueryIMPL", fn_.queryImpl) &&
        loadSym(mod, "MFXQueryVersion", fn_.queryVersion) &&
        loadSym(mod, "MFXVideoCORE_SetHandle", fn_.setHandle) &&
        loadSym(mod, "MFXVideoCORE_SyncOperation", fn_.syncOp) &&
        loadSym(mod, "MFXVideoENCODE_Query", fn_.encQuery) &&
        loadSym(mod, "MFXVideoENCODE_QueryIOSurf", fn_.encQueryIOSurf) &&
        loadSym(mod, "MFXVideoENCODE_Init", fn_.encInit) &&
        loadSym(mod, "MFXVideoENCODE_Reset", fn_.encReset) &&
        loadSym(mod, "MFXVideoENCODE_Close", fn_.encClose) &&
        loadSym(mod, "MFXVideoENCODE_EncodeFrameAsync", fn_.encFrameAsync);
    if (!ok) {
        if (err) *err = "libmfxhw64.dll is missing required MFX entry points";
        FreeLibrary(mod);
        mfxModule_ = nullptr;
        fn_ = {};
        return false;
    }
    return true;
}

bool QsvEncoder::initD3D9Device(const LUID* targetLuid, std::string* err) {
    HMODULE d3d9Mod = LoadLibraryW(L"d3d9.dll");
    HMODULE dxva2Mod = LoadLibraryW(L"dxva2.dll");
    if (!d3d9Mod || !dxva2Mod) {
        if (d3d9Mod) FreeLibrary(d3d9Mod);
        if (dxva2Mod) FreeLibrary(dxva2Mod);
        if (err) *err = "Failed to load d3d9.dll / dxva2.dll for legacy QSV";
        return false;
    }
    d3d9Module_ = d3d9Mod;
    dxva2Module_ = dxva2Mod;

    FnDirect3DCreate9Ex create9Ex = nullptr;
    FnDXVA2CreateDirect3DDeviceManager9 createMgr9 = nullptr;
    if (!loadSym(d3d9Mod, "Direct3DCreate9Ex", create9Ex) ||
        !loadSym(dxva2Mod, "DXVA2CreateDirect3DDeviceManager9", createMgr9)) {
        if (err) *err = "Missing D3D9Ex / DXVA2 procedures for legacy QSV";
        return false;
    }

    HRESULT hr = create9Ex(D3D_SDK_VERSION, &d3d9_);
    if (FAILED(hr) || !d3d9_) {
        return setHrError(FAILED(hr) ? hr : E_FAIL, "Direct3DCreate9Ex", err);
    }

    // Match the Intel adapter by LUID first, then by VendorId 0x8086.
    UINT adapterIdx = D3DADAPTER_DEFAULT;
    const UINT count = d3d9_->GetAdapterCount();
    bool matched = false;
    if (targetLuid) {
        for (UINT i = 0; i < count; ++i) {
            LUID luid{};
            if (SUCCEEDED(d3d9_->GetAdapterLUID(i, &luid)) &&
                luid.LowPart == targetLuid->LowPart && luid.HighPart == targetLuid->HighPart) {
                adapterIdx = i;
                matched = true;
                break;
            }
        }
    }
    if (!matched) {
        for (UINT i = 0; i < count; ++i) {
            D3DADAPTER_IDENTIFIER9 id{};
            if (SUCCEEDED(d3d9_->GetAdapterIdentifier(i, 0, &id)) && id.VendorId == 0x8086) {
                adapterIdx = i;
                matched = true;
                break;
            }
        }
    }
    if (!matched) {
        if (err) *err = "No Intel D3D9 adapter found for legacy QSV";
        return false;
    }

    D3DPRESENT_PARAMETERS pp{};
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_UNKNOWN;
    pp.BackBufferWidth = 1;
    pp.BackBufferHeight = 1;
    pp.BackBufferCount = 1;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    pp.Flags = D3DPRESENTFLAG_VIDEO;

    // Use GetDesktopWindow() for headless D3D9Ex creation without spawning any UI window.
    HWND hwnd = GetDesktopWindow();
    const DWORD flags = D3DCREATE_HARDWARE_VERTEXPROCESSING |
                        D3DCREATE_MULTITHREADED |
                        D3DCREATE_FPU_PRESERVE;
    hr = d3d9_->CreateDeviceEx(adapterIdx, D3DDEVTYPE_HAL, hwnd, flags, &pp, nullptr, &d3d9Device_);
    if (FAILED(hr) || !d3d9Device_) {
        // Fallback to software vertex processing if driver rejects HW VP on headless Intel adapter.
        const DWORD swFlags = D3DCREATE_SOFTWARE_VERTEXPROCESSING |
                              D3DCREATE_MULTITHREADED |
                              D3DCREATE_FPU_PRESERVE;
        hr = d3d9_->CreateDeviceEx(adapterIdx, D3DDEVTYPE_HAL, hwnd, swFlags, &pp, nullptr, &d3d9Device_);
        if (FAILED(hr) || !d3d9Device_) {
            return setHrError(FAILED(hr) ? hr : E_FAIL, "IDirect3D9Ex::CreateDeviceEx (QSV)", err);
        }
    }

    hr = createMgr9(&d3d9ResetToken_, &d3d9Manager_);
    if (FAILED(hr) || !d3d9Manager_) {
        return setHrError(FAILED(hr) ? hr : E_FAIL, "DXVA2CreateDirect3DDeviceManager9 (QSV)", err);
    }
    hr = d3d9Manager_->ResetDevice(d3d9Device_, d3d9ResetToken_);
    if (FAILED(hr)) {
        return setHrError(hr, "IDirect3DDeviceManager9::ResetDevice (QSV)", err);
    }
    return true;
}

bool QsvEncoder::initSession(const LUID* targetLuid, std::string* err) {
    // Prefer D3D9Ex path (matches obs-qsv11.dll's "impl: D3D09 / surf: SysMem" for Gen 3 Intel).
    // Try API 1.1 then 1.0 so old Ivy Bridge (15.33.x) drivers initialize cleanly.
    const mfx::mfxVersion versions[] = {
        {{1, 1}},
        {{0, 1}},
    };
    const mfx::mfxIMPL impls[] = {
        mfx::MFX_IMPL_HARDWARE_ANY | mfx::MFX_IMPL_VIA_D3D9,
        mfx::MFX_IMPL_HARDWARE | mfx::MFX_IMPL_VIA_D3D9,
        mfx::MFX_IMPL_HARDWARE_ANY,
    };

    mfx::mfxStatus lastSt = mfx::MFX_ERR_UNSUPPORTED;
    bool usingD3D9 = false;

    for (mfx::mfxIMPL impl : impls) {
        const bool isD3D9 = (impl & mfx::MFX_IMPL_VIA_D3D9) != 0;
        for (mfx::mfxVersion ver : versions) {
            mfx::mfxSession sess = nullptr;
            mfx::mfxStatus st = fn_.init(impl, &ver, &sess);
            if (st != mfx::MFX_ERR_NONE || !sess) {
                lastSt = st;
                continue;
            }
            mfx::mfxIMPL actualImpl = mfx::MFX_IMPL_AUTO;
            if (fn_.queryImpl(sess, &actualImpl) == mfx::MFX_ERR_NONE &&
                mfx::implBaseType(actualImpl) == mfx::MFX_IMPL_SOFTWARE) {
                fn_.close(sess);
                lastSt = mfx::MFX_ERR_UNSUPPORTED;
                continue;
            }
            if (isD3D9) {
                std::string d3d9Err;
                if (!d3d9Manager_ && !initD3D9Device(targetLuid, &d3d9Err)) {
                    fn_.close(sess);
                    if (err) *err = d3d9Err;
                    continue;
                }
                st = fn_.setHandle(sess, mfx::MFX_HANDLE_D3D9_DEVICE_MANAGER, d3d9Manager_);
                if (st != mfx::MFX_ERR_NONE) {
                    fn_.close(sess);
                    lastSt = st;
                    continue;
                }
                usingD3D9 = true;
            }
            session_ = sess;
            mfx::mfxVersion actualVer{};
            fn_.queryVersion(session_, &actualVer);
            char label[96];
            std::snprintf(label, sizeof(label), "Intel QSV H.264 (MFX %u.%u, %s/SysMem)",
                          static_cast<unsigned>(actualVer.Major),
                          static_cast<unsigned>(actualVer.Minor),
                          usingD3D9 ? "D3D9" : "HW");
            friendlyName_ = label;
            return true;
        }
    }

    if (err && err->empty()) {
        setMfxError(lastSt, "MFXInit (legacy QSV)", err);
    }
    return false;
}

bool QsvEncoder::initEncoderParams(int width, int height, int fps, int bitrate,
                                   H264Profile h264Profile, std::string* err) {
    width_ = width;
    height_ = height;
    alignedWidth_ = (width + 15) & ~15;
    alignedHeight_ = (height + 15) & ~15;
    fps_ = std::max(1, fps);
    targetBitrate_ = std::max(100000, bitrate);
    appliedBitrate_ = targetBitrate_;

    mfx::mfxU16 targetKbps = 0, maxKbps = 0, bufferKB = 0, initialDelayKB = 0;
    computeKbpsAndBuffer(targetBitrate_, fps_, targetKbps, maxKbps, bufferKB, initialDelayKB);

    auto fillBase = [&](mfx::mfxU16 rcMode, mfx::mfxU16 profile, bool attachCodingOpt) {
        std::memset(&params_, 0, sizeof(params_));
        params_.AsyncDepth = 1;
        params_.IOPattern = mfx::MFX_IOPATTERN_IN_SYSTEM_MEMORY;

        auto& m = params_.mfx;
        m.CodecId = mfx::MFX_CODEC_AVC;
        m.CodecProfile = profile;
        m.TargetUsage = mfx::MFX_TARGETUSAGE_BEST_SPEED;
        m.RateControlMethod = rcMode;
        m.TargetKbps = targetKbps;
        m.MaxKbps = maxKbps;
        m.BufferSizeInKB = bufferKB;
        m.InitialDelayInKB = initialDelayKB;
        m.GopPicSize = static_cast<mfx::mfxU16>(std::min(fps_ * 4, 600));
        m.GopRefDist = 1; // No B-frames: minimum latency on Gen 3 Intel.
        m.IdrInterval = 0;
        m.NumRefFrame = 1;
        m.EncodedOrder = 0;

        auto& fi = m.FrameInfo;
        fi.FourCC = mfx::MFX_FOURCC_NV12;
        fi.ChromaFormat = mfx::MFX_CHROMAFORMAT_YUV420;
        fi.PicStruct = mfx::MFX_PICSTRUCT_PROGRESSIVE;
        fi.FrameRateExtN = static_cast<mfx::mfxU32>(fps_);
        fi.FrameRateExtD = 1;
        fi.Width = static_cast<mfx::mfxU16>(alignedWidth_);
        fi.Height = static_cast<mfx::mfxU16>(alignedHeight_);
        fi.CropX = 0;
        fi.CropY = 0;
        fi.CropW = static_cast<mfx::mfxU16>(width_);
        fi.CropH = static_cast<mfx::mfxU16>(height_);
        fi.AspectRatioW = 1;
        fi.AspectRatioH = 1;

        if (attachCodingOpt) {
            std::memset(&codingOpt_, 0, sizeof(codingOpt_));
            codingOpt_.Header.BufferId = mfx::MFX_EXTBUFF_CODING_OPTION;
            codingOpt_.Header.BufferSz = sizeof(codingOpt_);
            codingOpt_.MaxDecFrameBuffering = 1;
            codingOpt_.PicTimingSEI = mfx::MFX_CODINGOPTION_OFF;
            codingOpt_.VuiNalHrdParameters = mfx::MFX_CODINGOPTION_OFF;
            codingOpt_.SingleSeiNalUnit = mfx::MFX_CODINGOPTION_ON;
            extParams_[0] = &codingOpt_.Header;
            params_.ExtParam = extParams_;
            params_.NumExtParam = 1;
            useCodingOpt_ = true;
        } else {
            params_.ExtParam = nullptr;
            params_.NumExtParam = 0;
            useCodingOpt_ = false;
        }
    };

    const mfx::mfxU16 preferredProfile = mapAvcProfile(h264Profile);
    const mfx::mfxU16 profiles[] = {
        preferredProfile,
        mfx::MFX_PROFILE_AVC_MAIN,
        mfx::MFX_PROFILE_AVC_BASELINE,
        0,
    };
    const mfx::mfxU16 rcModes[] = {
        mfx::MFX_RATECONTROL_CBR,
        mfx::MFX_RATECONTROL_VBR,
    };

    mfx::mfxStatus lastSt = mfx::MFX_ERR_UNSUPPORTED;
    bool initialized = false;
    for (bool tryOpt : {true, false}) {
        for (mfx::mfxU16 rc : rcModes) {
            for (mfx::mfxU16 prof : profiles) {
                fillBase(rc, prof, tryOpt);
                mfx::mfxStatus qst = fn_.encQuery(session_, &params_, &params_);
                if (qst < mfx::MFX_ERR_NONE) {
                    lastSt = qst;
                    continue;
                }
                mfx::mfxStatus ist = fn_.encInit(session_, &params_);
                if (ist >= mfx::MFX_ERR_NONE) {
                    initialized = true;
                    break;
                }
                lastSt = ist;
            }
            if (initialized) break;
        }
        if (initialized) break;
    }

    if (!initialized) {
        setMfxError(lastSt, "MFXVideoENCODE_Init (legacy QSV)", err);
        return false;
    }
    encoderInitialized_ = true;

    mfx::mfxFrameAllocRequest req{};
    mfx::mfxStatus rst = fn_.encQueryIOSurf(session_, &params_, &req);
    mfx::mfxU16 surfCount = 4;
    if (rst >= mfx::MFX_ERR_NONE && req.NumFrameSuggested > surfCount) {
        surfCount = std::min<mfx::mfxU16>(req.NumFrameSuggested, 16);
    }
    if (!allocateSurfaces(surfCount, err)) return false;

    const size_t bsSize = std::max<size_t>(static_cast<size_t>(alignedWidth_) * static_cast<size_t>(alignedHeight_) * 2u,
                                           2u * 1024u * 1024u);
    bitstreamBuf_.assign(bsSize, 0);
    std::memset(&bitstream_, 0, sizeof(bitstream_));
    bitstream_.Data = bitstreamBuf_.data();
    bitstream_.MaxLength = static_cast<mfx::mfxU32>(bitstreamBuf_.size());
    return true;
}

bool QsvEncoder::allocateSurfaces(mfx::mfxU16 count, std::string* err) {
    surfaces_.clear();
    surfaces_.resize(count);
    const size_t planeY = static_cast<size_t>(alignedWidth_) * static_cast<size_t>(alignedHeight_);
    const size_t totalSize = planeY + planeY / 2;
    if (totalSize == 0) {
        if (err) *err = "Invalid QSV surface size";
        return false;
    }
    for (auto& slot : surfaces_) {
        slot.buffer.assign(totalSize, 0);
        std::memset(&slot.surface, 0, sizeof(slot.surface));
        slot.surface.Info = params_.mfx.FrameInfo;
        slot.surface.Data.Y = slot.buffer.data();
        slot.surface.Data.UV = slot.buffer.data() + planeY;
        slot.surface.Data.Pitch = static_cast<mfx::mfxU16>(alignedWidth_);
    }
    return true;
}

bool QsvEncoder::open(ID3D11Device* captureDevice, ID3D11Device* intelDevice,
                      int width, int height, int fps, int bitrate,
                      H264Profile h264Profile, std::string* err) {
    close();
    if (width < 2 || height < 2 || (width & 1) != 0 || (height & 1) != 0) {
        if (err) *err = "Invalid frame dimensions for QSV";
        return false;
    }

    if (!loadMfxRuntime(err)) {
        close();
        return false;
    }

    LUID targetLuid{};
    const bool hasLuid = adapterLuidFromD3D11(intelDevice ? intelDevice : captureDevice, targetLuid);
    if (!initSession(hasLuid ? &targetLuid : nullptr, err)) {
        close();
        return false;
    }

    if (!initEncoderParams(width, height, fps, bitrate, h264Profile, err)) {
        close();
        return false;
    }

    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    if (captureDevice) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.Format = DXGI_FORMAT_NV12;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        for (int i = 0; i < 2; ++i) {
            if (!setHrError(captureDevice->CreateTexture2D(&desc, nullptr, &staging_[i]),
                            "Create QSV staging readback surface", err)) {
                close();
                return false;
            }
        }
        stagingWrite_ = 0;
        stagingPrimed_ = false;
        captureDevice->AddRef();
        captureDevice_ = captureDevice;
        captureDevice_->GetImmediateContext(&captureContext_);
    }
    return true;
}

QsvEncoder::SurfaceSlot* QsvEncoder::acquireSurface() {
    for (auto& slot : surfaces_) {
        if (!slot.surface.Data.Locked) return &slot;
    }
    return nullptr;
}

void QsvEncoder::setPacketCallback(PacketCallback callback) {
    std::lock_guard lk(callbackMutex_);
    packetCallback_ = std::move(callback);
}

bool QsvEncoder::applyBitrateResetLocked(int bitrate) {
    if (!encoderInitialized_ || !session_ || bitrate <= 0) return false;
    static ULONGLONG lastResetTick = 0;
    const ULONGLONG now = GetTickCount64();
    const int prev = appliedBitrate_ > 0 ? appliedBitrate_ : bitrate;
    const int diff = bitrate > prev ? (bitrate - prev) : (prev - bitrate);
    if (lastResetTick != 0 && (now - lastResetTick) < 1000ULL) return false;
    if (diff < 250000 && diff * 100 < prev * 15) return false;
    mfx::mfxU16 targetKbps = 0, maxKbps = 0, bufferKB = 0, initialDelayKB = 0;
    computeKbpsAndBuffer(bitrate, fps_, targetKbps, maxKbps, bufferKB, initialDelayKB);
    if (params_.mfx.TargetKbps == targetKbps && params_.mfx.MaxKbps == maxKbps) {
        appliedBitrate_ = bitrate;
        lastResetTick = now;
        return true;
    }
    params_.mfx.TargetKbps = targetKbps;
    params_.mfx.MaxKbps = maxKbps;
    params_.mfx.BufferSizeInKB = bufferKB;
    params_.mfx.InitialDelayInKB = initialDelayKB;
    mfx::mfxStatus st = fn_.encReset(session_, &params_);
    if (st >= mfx::MFX_ERR_NONE) {
        appliedBitrate_ = bitrate;
        lastResetTick = now;
        return true;
    }
    return false;
}

void QsvEncoder::setBitrate(int bitrate) {
    if (bitrate <= 0) return;
    std::lock_guard lk(encodeMutex_);
    targetBitrate_ = bitrate;
    applyBitrateResetLocked(bitrate);
}

bool QsvEncoder::encodeTexture(ID3D11Texture2D* texture, int64_t pts, bool key, std::string* err) {
    if (!texture || !staging_[0] || !staging_[1] || !captureContext_) {
        if (err) *err = "QSV staging device not ready";
        return false;
    }
    std::lock_guard lk(encodeMutex_);
    SurfaceSlot* slot = acquireSurface();
    if (!slot) {
        if (err) *err = "No free QSV input surface";
        return false;
    }
    // Queue copy into write slot on AMD GPU, map previous slot so CopyResource and Map overlap.
    const int writeIdx = stagingWrite_;
    const int readIdx = stagingPrimed_ ? (writeIdx ^ 1) : writeIdx;
    captureContext_->CopyResource(staging_[writeIdx], texture);
    stagingWrite_ = writeIdx ^ 1;
    stagingPrimed_ = true;

    D3D11_MAPPED_SUBRESOURCE src{};
    if (!setHrError(captureContext_->Map(staging_[readIdx], 0, D3D11_MAP_READ, 0, &src),
                    "Map QSV staging frame", err)) {
        return false;
    }
    const auto* srcBytes = static_cast<const uint8_t*>(src.pData);
    uint8_t* dstY = slot->surface.Data.Y;
    uint8_t* dstUV = slot->surface.Data.UV;
    const size_t pitch = static_cast<size_t>(alignedWidth_);
    const size_t copyW = static_cast<size_t>(width_);
    const int uvRows = height_ / 2;
    if (src.RowPitch == pitch && copyW == pitch) {
        const size_t planeY = pitch * static_cast<size_t>(height_);
        std::memcpy(dstY, srcBytes, planeY);
        std::memcpy(dstUV, srcBytes + planeY, planeY / 2);
    } else {
        for (int y = 0; y < height_; ++y) {
            std::memcpy(dstY + y * pitch, srcBytes + static_cast<size_t>(y) * src.RowPitch, copyW);
        }
        const uint8_t* srcUV = srcBytes + static_cast<size_t>(height_) * src.RowPitch;
        for (int y = 0; y < uvRows; ++y) {
            std::memcpy(dstUV + y * pitch, srcUV + static_cast<size_t>(y) * src.RowPitch, copyW);
        }
    }
    captureContext_->Unmap(staging_[readIdx], 0);
    return submitSurface(slot, pts, key, err);
}

bool QsvEncoder::encodeNv12(const uint8_t* nv12, int64_t pts, bool key, std::string* err) {
    if (!nv12) {
        if (err) *err = "Missing NV12 frame";
        return false;
    }
    std::lock_guard lk(encodeMutex_);
    SurfaceSlot* slot = acquireSurface();
    if (!slot) {
        if (err) *err = "No free QSV input surface";
        return false;
    }
    uint8_t* dstY = slot->surface.Data.Y;
    uint8_t* dstUV = slot->surface.Data.UV;
    const size_t pitch = static_cast<size_t>(alignedWidth_);
    const size_t copyW = static_cast<size_t>(width_);
    for (int y = 0; y < height_; ++y) {
        std::memcpy(dstY + y * pitch, nv12 + y * copyW, copyW);
    }
    const uint8_t* srcUV = nv12 + static_cast<size_t>(height_) * copyW;
    const int uvRows = height_ / 2;
    for (int y = 0; y < uvRows; ++y) {
        std::memcpy(dstUV + y * pitch, srcUV + y * copyW, copyW);
    }
    return submitSurface(slot, pts, key, err);
}

bool QsvEncoder::submitSurface(SurfaceSlot* slot, int64_t pts, bool key, std::string* err) {
    if (!session_ || !encoderInitialized_) {
        if (err) *err = "QSV encoder not initialized";
        return false;
    }

    const int64_t frameTicks = 90000LL / fps_;
    int64_t mfxTime = 0;
    if (hasLastPts_) {
        const int64_t delta = static_cast<int32_t>(static_cast<uint32_t>(pts) - static_cast<uint32_t>(lastPts_));
        mfxTime = lastMfxTime_ + (delta > 0 ? delta : frameTicks);
    }
    lastPts_ = pts;
    lastMfxTime_ = mfxTime;
    hasLastPts_ = true;

    slot->surface.Data.TimeStamp = static_cast<mfx::mfxU64>(mfxTime);

    mfx::mfxEncodeCtrl ctrl{};
    mfx::mfxEncodeCtrl* pCtrl = nullptr;
    if (key) {
        ctrl.FrameType = mfx::MFX_FRAMETYPE_I | mfx::MFX_FRAMETYPE_REF | mfx::MFX_FRAMETYPE_IDR;
        pCtrl = &ctrl;
    }

    bitstream_.DataOffset = 0;
    bitstream_.DataLength = 0;
    bitstream_.TimeStamp = 0;

    const auto startTime = std::chrono::steady_clock::now();
    mfx::mfxSyncPoint syncp = nullptr;
    mfx::mfxStatus st = mfx::MFX_WRN_DEVICE_BUSY;
    for (int retry = 0; retry < 100; ++retry) {
        st = fn_.encFrameAsync(session_, pCtrl, &slot->surface, &bitstream_, &syncp);
        if (st == mfx::MFX_WRN_DEVICE_BUSY) {
            SwitchToThread();
            continue;
        }
        break;
    }
    if (st == mfx::MFX_ERR_MORE_DATA) {
        return true;
    }
    if (st < mfx::MFX_ERR_NONE) {
        setMfxError(st, "MFXVideoENCODE_EncodeFrameAsync", err);
        return false;
    }
    if (!syncp) return true;

    mfx::mfxStatus syncSt = fn_.syncOp(session_, syncp, 2000);
    if (syncSt < mfx::MFX_ERR_NONE) {
        setMfxError(syncSt, "MFXVideoCORE_SyncOperation", err);
        return false;
    }

    const double encodeSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime).count();
    if (bitstream_.DataLength > 0) {
        const bool isKey = (bitstream_.FrameType & (mfx::MFX_FRAMETYPE_IDR | mfx::MFX_FRAMETYPE_I)) != 0;
        const int64_t outPts = static_cast<int64_t>(bitstream_.TimeStamp);
        std::lock_guard cbLk(callbackMutex_);
        if (packetCallback_) {
            EncodedPacket pkt{
                bitstream_.Data + bitstream_.DataOffset,
                bitstream_.DataLength,
                outPts,
                isKey,
                encodeSeconds
            };
            packetCallback_(pkt);
        }
    }
    return true;
}

bool QsvEncoder::drain(unsigned /*timeoutMs*/, std::string* err) {
    std::lock_guard lk(encodeMutex_);
    if (!session_ || !encoderInitialized_) return true;
    for (int i = 0; i < 32; ++i) {
        bitstream_.DataOffset = 0;
        bitstream_.DataLength = 0;
        mfx::mfxSyncPoint syncp = nullptr;
        const auto startTime = std::chrono::steady_clock::now();
        mfx::mfxStatus st = fn_.encFrameAsync(session_, nullptr, nullptr, &bitstream_, &syncp);
        if (st == mfx::MFX_ERR_MORE_DATA) break;
        if (st == mfx::MFX_WRN_DEVICE_BUSY) {
            SwitchToThread();
            continue;
        }
        if (st < mfx::MFX_ERR_NONE) {
            setMfxError(st, "MFXVideoENCODE_EncodeFrameAsync (drain)", err);
            return false;
        }
        if (!syncp) break;
        mfx::mfxStatus syncSt = fn_.syncOp(session_, syncp, 500);
        if (syncSt < mfx::MFX_ERR_NONE) {
            setMfxError(syncSt, "MFXVideoCORE_SyncOperation (drain)", err);
            return false;
        }
        if (bitstream_.DataLength > 0) {
            const double encodeSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime).count();
            const bool isKey = (bitstream_.FrameType & (mfx::MFX_FRAMETYPE_IDR | mfx::MFX_FRAMETYPE_I)) != 0;
            const int64_t outPts = static_cast<int64_t>(bitstream_.TimeStamp);
            std::lock_guard cbLk(callbackMutex_);
            if (packetCallback_) {
                EncodedPacket pkt{
                    bitstream_.Data + bitstream_.DataOffset,
                    bitstream_.DataLength,
                    outPts,
                    isKey,
                    encodeSeconds
                };
                packetCallback_(pkt);
            }
        }
    }
    return true;
}

} // namespace tv

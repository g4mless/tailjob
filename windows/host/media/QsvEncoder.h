#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "EncoderSelection.h"
#include "QsvMfxAbi.h"
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Texture2D;
struct IDirect3D9Ex;
struct IDirect3DDevice9Ex;
struct IDirect3DDeviceManager9;

namespace tv {

struct EncodedPacket;

// Legacy Intel Quick Sync Video H.264 encoder using Intel Media SDK (libmfxhw64.dll)
// over D3D9Ex + system-memory NV12 surfaces (same fallback strategy as OBS obs-qsv11.dll).
// Enables hardware H.264 encoding on 3rd Gen Intel (Ivy Bridge, e.g. i3-3220 / HD 2500)
// and older drivers where Media Foundation D3D11 MFT fails or is unavailable.
class QsvEncoder {
public:
    using PacketCallback = std::function<void(const EncodedPacket&)>;

    QsvEncoder();
    QsvEncoder(const QsvEncoder&) = delete;
    QsvEncoder& operator=(const QsvEncoder&) = delete;
    ~QsvEncoder();

    bool open(ID3D11Device* captureDevice, ID3D11Device* intelDevice,
              int width, int height, int fps, int bitrate,
              H264Profile h264Profile, std::string* err);
    void close();
    void setPacketCallback(PacketCallback callback);
    void setBitrate(int bitrate);
    bool encodeTexture(ID3D11Texture2D* texture, int64_t pts, bool key, std::string* err);
    bool encodeNv12(const uint8_t* nv12, int64_t pts, bool key, std::string* err);
    bool drain(unsigned timeoutMs, std::string* err);
    const std::string& friendlyName() const { return friendlyName_; }

private:
    struct MfxFunctions {
        mfx::FnMFXInit init = nullptr;
        mfx::FnMFXClose close = nullptr;
        mfx::FnMFXQueryIMPL queryImpl = nullptr;
        mfx::FnMFXQueryVersion queryVersion = nullptr;
        mfx::FnMFXVideoCORE_SetHandle setHandle = nullptr;
        mfx::FnMFXVideoCORE_SyncOperation syncOp = nullptr;
        mfx::FnMFXVideoENCODE_Query encQuery = nullptr;
        mfx::FnMFXVideoENCODE_QueryIOSurf encQueryIOSurf = nullptr;
        mfx::FnMFXVideoENCODE_Init encInit = nullptr;
        mfx::FnMFXVideoENCODE_Reset encReset = nullptr;
        mfx::FnMFXVideoENCODE_Close encClose = nullptr;
        mfx::FnMFXVideoENCODE_EncodeFrameAsync encFrameAsync = nullptr;
    };

    struct SurfaceSlot {
        mfx::mfxFrameSurface1 surface{};
        std::vector<uint8_t> buffer;
    };

    bool loadMfxRuntime(std::string* err);
    bool initD3D9Device(const LUID* targetLuid, std::string* err);
    bool initSession(const LUID* targetLuid, std::string* err);
    bool initEncoderParams(int width, int height, int fps, int bitrate,
                           H264Profile h264Profile, std::string* err);
    bool allocateSurfaces(mfx::mfxU16 count, std::string* err);
    SurfaceSlot* acquireSurface();
    bool submitSurface(SurfaceSlot* slot, int64_t pts, bool key, std::string* err);
    bool applyBitrateResetLocked(int bitrate);
    void releaseD3D9();

    void* mfxModule_ = nullptr;
    void* d3d9Module_ = nullptr;
    void* dxva2Module_ = nullptr;
    MfxFunctions fn_{};
    mfx::mfxSession session_ = nullptr;
    mfx::mfxVideoParam params_{};
    mfx::mfxExtCodingOption codingOpt_{};
    mfx::mfxExtBuffer* extParams_[1]{};
    bool useCodingOpt_ = false;
    bool encoderInitialized_ = false;

    IDirect3D9Ex* d3d9_ = nullptr;
    IDirect3DDevice9Ex* d3d9Device_ = nullptr;
    IDirect3DDeviceManager9* d3d9Manager_ = nullptr;
    UINT d3d9ResetToken_ = 0;

    ID3D11Device* captureDevice_ = nullptr;
    ID3D11DeviceContext* captureContext_ = nullptr;
    ID3D11Texture2D* staging_[2]{};
    int stagingWrite_ = 0;
    bool stagingPrimed_ = false;

    std::vector<SurfaceSlot> surfaces_;
    std::vector<uint8_t> bitstreamBuf_;
    mfx::mfxBitstream bitstream_{};

    std::mutex encodeMutex_;
    std::mutex callbackMutex_;
    PacketCallback packetCallback_;

    std::string friendlyName_;
    int width_ = 0;
    int height_ = 0;
    int alignedWidth_ = 0;
    int alignedHeight_ = 0;
    int fps_ = 60;
    int targetBitrate_ = 0;
    int appliedBitrate_ = 0;
    int64_t lastPts_ = 0;
    int64_t lastMfxTime_ = 0;
    bool hasLastPts_ = false;
};

} // namespace tv

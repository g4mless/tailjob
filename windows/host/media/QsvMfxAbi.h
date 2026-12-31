#pragma once

// Minimal Intel Media SDK 1.x C ABI subset for runtime loading of libmfxhw64.dll.
// Derived from Intel-Media-SDK/MediaSDK (MIT License, Copyright Intel Corporation).
// Kept self-contained so TailRemote requires zero external SDKs or bundled DLLs.

#include <cstdint>

#if defined(_WIN32)
#define MFX_CDECL __cdecl
#else
#define MFX_CDECL
#endif

namespace tv::mfx {

using mfxU8  = uint8_t;
using mfxI8  = int8_t;
using mfxU16 = uint16_t;
using mfxI16 = int16_t;
using mfxU32 = uint32_t;
using mfxI32 = int32_t;
using mfxU64 = uint64_t;
using mfxI64 = int64_t;
using mfxHDL = void*;
using mfxMemId = void*;
using mfxIMPL = mfxI32;

struct mfxI16Pair {
    mfxI16 x;
    mfxI16 y;
};

constexpr mfxU32 makeFourCC(char a, char b, char c, char d) {
    return static_cast<mfxU32>(static_cast<mfxU8>(a)) |
           (static_cast<mfxU32>(static_cast<mfxU8>(b)) << 8) |
           (static_cast<mfxU32>(static_cast<mfxU8>(c)) << 16) |
           (static_cast<mfxU32>(static_cast<mfxU8>(d)) << 24);
}

enum mfxStatus : mfxI32 {
    MFX_ERR_NONE                     = 0,
    MFX_ERR_UNKNOWN                  = -1,
    MFX_ERR_NULL_PTR                 = -2,
    MFX_ERR_UNSUPPORTED              = -3,
    MFX_ERR_MEMORY_ALLOC             = -4,
    MFX_ERR_NOT_ENOUGH_BUFFER        = -5,
    MFX_ERR_INVALID_HANDLE           = -6,
    MFX_ERR_LOCK_MEMORY              = -7,
    MFX_ERR_NOT_INITIALIZED          = -8,
    MFX_ERR_NOT_FOUND                = -9,
    MFX_ERR_MORE_DATA                = -10,
    MFX_ERR_MORE_SURFACE             = -11,
    MFX_ERR_ABORTED                  = -12,
    MFX_ERR_DEVICE_LOST              = -13,
    MFX_ERR_INCOMPATIBLE_VIDEO_PARAM = -14,
    MFX_ERR_INVALID_VIDEO_PARAM      = -15,
    MFX_ERR_UNDEFINED_BEHAVIOR       = -16,
    MFX_ERR_DEVICE_FAILED            = -17,
    MFX_ERR_MORE_BITSTREAM           = -18,
    MFX_WRN_IN_EXECUTION             = 1,
    MFX_WRN_DEVICE_BUSY              = 2,
    MFX_WRN_VIDEO_PARAM_CHANGED      = 3,
    MFX_WRN_PARTIAL_ACCELERATION     = 4,
    MFX_WRN_INCOMPATIBLE_VIDEO_PARAM = 5,
    MFX_WRN_VALUE_NOT_CHANGED        = 6,
    MFX_WRN_OUT_OF_RANGE             = 7,
    MFX_WRN_FILTER_SKIPPED           = 10,
};

enum : mfxIMPL {
    MFX_IMPL_AUTO         = 0x0000,
    MFX_IMPL_SOFTWARE     = 0x0001,
    MFX_IMPL_HARDWARE     = 0x0002,
    MFX_IMPL_AUTO_ANY     = 0x0003,
    MFX_IMPL_HARDWARE_ANY = 0x0004,
    MFX_IMPL_HARDWARE2    = 0x0005,
    MFX_IMPL_HARDWARE3    = 0x0006,
    MFX_IMPL_HARDWARE4    = 0x0007,
    MFX_IMPL_VIA_ANY      = 0x0100,
    MFX_IMPL_VIA_D3D9     = 0x0200,
    MFX_IMPL_VIA_D3D11    = 0x0300,
};

inline mfxIMPL implBaseType(mfxIMPL x) { return x & 0x00ff; }

enum : mfxI32 {
    MFX_HANDLE_DIRECT3D_DEVICE_MANAGER9 = 1,
    MFX_HANDLE_D3D9_DEVICE_MANAGER      = MFX_HANDLE_DIRECT3D_DEVICE_MANAGER9,
    MFX_HANDLE_D3D11_DEVICE             = 3,
};

enum : mfxU32 {
    MFX_FOURCC_NV12 = makeFourCC('N', 'V', '1', '2'),
    MFX_CODEC_AVC   = makeFourCC('A', 'V', 'C', ' '),
    MFX_EXTBUFF_CODING_OPTION = makeFourCC('C', 'D', 'O', 'P'),
};

enum : mfxU16 {
    MFX_PICSTRUCT_PROGRESSIVE       = 0x01,
    MFX_CHROMAFORMAT_YUV420         = 1,
    MFX_IOPATTERN_IN_VIDEO_MEMORY   = 0x01,
    MFX_IOPATTERN_IN_SYSTEM_MEMORY  = 0x02,
    MFX_TARGETUSAGE_BALANCED        = 4,
    MFX_TARGETUSAGE_BEST_SPEED      = 7,
    MFX_RATECONTROL_CBR             = 1,
    MFX_RATECONTROL_VBR             = 2,
    MFX_CODINGOPTION_UNKNOWN        = 0x00,
    MFX_CODINGOPTION_ON             = 0x10,
    MFX_CODINGOPTION_OFF            = 0x20,
    MFX_PROFILE_AVC_BASELINE        = 66,
    MFX_PROFILE_AVC_MAIN            = 77,
    MFX_PROFILE_AVC_HIGH            = 100,
    MFX_PROFILE_AVC_CONSTRAINED_BASELINE = 66 + 0x0200,
    MFX_FRAMETYPE_UNKNOWN           = 0x0000,
    MFX_FRAMETYPE_I                 = 0x0001,
    MFX_FRAMETYPE_P                 = 0x0002,
    MFX_FRAMETYPE_B                 = 0x0004,
    MFX_FRAMETYPE_REF               = 0x0040,
    MFX_FRAMETYPE_IDR               = 0x0080,
};

struct _mfxSession;
using mfxSession = _mfxSession*;
struct _mfxSyncPoint;
using mfxSyncPoint = _mfxSyncPoint*;
struct _mfxEncryptedData;
using mfxEncryptedData = _mfxEncryptedData;

#pragma pack(push, 4)
struct mfxExtBuffer {
    mfxU32 BufferId;
    mfxU32 BufferSz;
};

union mfxVersion {
    struct {
        mfxU16 Minor;
        mfxU16 Major;
    };
    mfxU32 Version;
};

struct mfxFrameId {
    mfxU16 TemporalId;
    mfxU16 PriorityId;
    union {
        struct {
            mfxU16 DependencyId;
            mfxU16 QualityId;
        };
        struct {
            mfxU16 ViewId;
        };
    };
};

struct mfxFrameInfo {
    mfxU32     reserved[4];
    mfxU16     reserved4;
    mfxU16     BitDepthLuma;
    mfxU16     BitDepthChroma;
    mfxU16     Shift;
    mfxFrameId FrameId;
    mfxU32     FourCC;
    union {
        struct {
            mfxU16 Width;
            mfxU16 Height;
            mfxU16 CropX;
            mfxU16 CropY;
            mfxU16 CropW;
            mfxU16 CropH;
        };
        struct {
            mfxU64 BufferSize;
            mfxU32 reserved5;
        };
    };
    mfxU32 FrameRateExtN;
    mfxU32 FrameRateExtD;
    mfxU16 reserved3;
    mfxU16 AspectRatioW;
    mfxU16 AspectRatioH;
    mfxU16 PicStruct;
    mfxU16 ChromaFormat;
    mfxU16 reserved2;
};

struct mfxInfoMFX {
    mfxU32       reserved[7];
    mfxU16       LowPower;
    mfxU16       BRCParamMultiplier;
    mfxFrameInfo FrameInfo;
    mfxU32       CodecId;
    mfxU16       CodecProfile;
    mfxU16       CodecLevel;
    mfxU16       NumThread;
    union {
        struct {
            mfxU16 TargetUsage;
            mfxU16 GopPicSize;
            mfxU16 GopRefDist;
            mfxU16 GopOptFlag;
            mfxU16 IdrInterval;
            mfxU16 RateControlMethod;
            union {
                mfxU16 InitialDelayInKB;
                mfxU16 QPI;
                mfxU16 Accuracy;
            };
            mfxU16 BufferSizeInKB;
            union {
                mfxU16 TargetKbps;
                mfxU16 QPP;
                mfxU16 ICQQuality;
            };
            union {
                mfxU16 MaxKbps;
                mfxU16 QPB;
                mfxU16 Convergence;
            };
            mfxU16 NumSlice;
            mfxU16 NumRefFrame;
            mfxU16 EncodedOrder;
        };
        mfxU16 reservedEnc[13];
    };
};

struct mfxInfoVPP {
    mfxU32       reserved[8];
    mfxFrameInfo In;
    mfxFrameInfo Out;
};

struct mfxExtCodingOption {
    mfxExtBuffer Header;
    mfxU16       reserved1;
    mfxU16       RateDistortionOpt;
    mfxU16       MECostType;
    mfxU16       MESearchType;
    mfxI16Pair   MVSearchWindow;
    mfxU16       EndOfSequence;
    mfxU16       FramePicture;
    mfxU16       CAVLC;
    mfxU16       reserved2[2];
    mfxU16       RecoveryPointSEI;
    mfxU16       ViewOutput;
    mfxU16       NalHrdConformance;
    mfxU16       SingleSeiNalUnit;
    mfxU16       VuiVclHrdParameters;
    mfxU16       RefPicListReordering;
    mfxU16       ResetRefList;
    mfxU16       RefPicMarkRep;
    mfxU16       FieldOutput;
    mfxU16       IntraPredBlockSize;
    mfxU16       InterPredBlockSize;
    mfxU16       MVPrecision;
    mfxU16       MaxDecFrameBuffering;
    mfxU16       AUDelimiter;
    mfxU16       EndOfStream;
    mfxU16       PicTimingSEI;
    mfxU16       VuiNalHrdParameters;
};

struct mfxFrameAllocRequest {
    union {
        mfxU32 AllocId;
        mfxU32 reserved[1];
    };
    mfxU32       reserved3[3];
    mfxFrameInfo Info;
    mfxU16       Type;
    mfxU16       NumFrameMin;
    mfxU16       NumFrameSuggested;
    mfxU16       reserved2;
};
#pragma pack(pop)

#pragma pack(push, 8)
struct mfxBitstream {
    union {
        struct {
            mfxEncryptedData* EncryptedData;
            mfxExtBuffer**    ExtParam;
            mfxU16            NumExtParam;
        };
        mfxU32 reserved[6];
    };
    mfxI64 DecodeTimeStamp;
    mfxU64 TimeStamp;
    mfxU8* Data;
    mfxU32 DataOffset;
    mfxU32 DataLength;
    mfxU32 MaxLength;
    mfxU16 PicStruct;
    mfxU16 FrameType;
    mfxU16 DataFlag;
    mfxU16 reserved2;
};

struct mfxFrameData {
    union {
        mfxExtBuffer** ExtParam;
        mfxU64         reserved2;
    };
    mfxU16   NumExtParam;
    mfxU16   reserved[9];
    mfxU16   MemType;
    mfxU16   PitchHigh;
    mfxU64   TimeStamp;
    mfxU32   FrameOrder;
    mfxU16   Locked;
    union {
        mfxU16 Pitch;
        mfxU16 PitchLow;
    };
    union {
        mfxU8*  Y;
        mfxU16* Y16;
        mfxU8*  R;
    };
    union {
        mfxU8*  UV;
        mfxU8*  CbCr;
        mfxU8*  U;
    };
    union {
        mfxU8* Cr;
        mfxU8* V;
        mfxU8* B;
    };
    mfxU8*   A;
    mfxMemId MemId;
    mfxU16   Corrupted;
    mfxU16   DataFlag;
};

struct mfxFrameSurface1 {
    mfxU32       reserved[4];
    mfxFrameInfo Info;
    mfxFrameData Data;
};

struct mfxVideoParam {
    mfxU32 AllocId;
    mfxU32 reserved[2];
    mfxU16 reserved3;
    mfxU16 AsyncDepth;
    union {
        mfxInfoMFX mfx;
        mfxInfoVPP vpp;
    };
    mfxU16         Protected;
    mfxU16         IOPattern;
    mfxExtBuffer** ExtParam;
    mfxU16         NumExtParam;
    mfxU16         reserved2;
};

struct mfxEncodeCtrl {
    mfxExtBuffer   Header;
    mfxU32         reserved[5];
    mfxU16         SkipFrame;
    mfxU16         QP;
    mfxU16         FrameType;
    mfxU16         NumExtParam;
    mfxU16         NumPayload;
    mfxU16         reserved2;
    mfxExtBuffer** ExtParam;
    void**         Payload;
};
#pragma pack(pop)

// Runtime function pointers exported by libmfxhw64.dll / libmfxhw32.dll
using FnMFXInit                      = mfxStatus(MFX_CDECL*)(mfxIMPL, mfxVersion*, mfxSession*);
using FnMFXClose                     = mfxStatus(MFX_CDECL*)(mfxSession);
using FnMFXQueryIMPL                 = mfxStatus(MFX_CDECL*)(mfxSession, mfxIMPL*);
using FnMFXQueryVersion              = mfxStatus(MFX_CDECL*)(mfxSession, mfxVersion*);
using FnMFXVideoCORE_SetHandle       = mfxStatus(MFX_CDECL*)(mfxSession, mfxI32, mfxHDL);
using FnMFXVideoCORE_SyncOperation   = mfxStatus(MFX_CDECL*)(mfxSession, mfxSyncPoint, mfxU32);
using FnMFXVideoENCODE_Query         = mfxStatus(MFX_CDECL*)(mfxSession, mfxVideoParam*, mfxVideoParam*);
using FnMFXVideoENCODE_QueryIOSurf   = mfxStatus(MFX_CDECL*)(mfxSession, mfxVideoParam*, mfxFrameAllocRequest*);
using FnMFXVideoENCODE_Init          = mfxStatus(MFX_CDECL*)(mfxSession, mfxVideoParam*);
using FnMFXVideoENCODE_Reset         = mfxStatus(MFX_CDECL*)(mfxSession, mfxVideoParam*);
using FnMFXVideoENCODE_Close         = mfxStatus(MFX_CDECL*)(mfxSession);
using FnMFXVideoENCODE_EncodeFrameAsync = mfxStatus(MFX_CDECL*)(mfxSession, mfxEncodeCtrl*, mfxFrameSurface1*, mfxBitstream*, mfxSyncPoint*);

} // namespace tv::mfx

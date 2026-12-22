// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "H264Encoder.h"

#include "codec_api.h"

#include <cstring>

namespace coachman {

bool H264Encoder::open(int width, int height, int fps, int bitrate, std::string &error)
{
    close();
    if (WelsCreateSVCEncoder(&m_encoder) != 0 || !m_encoder) {
        m_encoder = nullptr;
        error = "could not create the encoder";
        return false;
    }
    int quiet = WELS_LOG_QUIET;
    m_encoder->SetOption(ENCODER_OPTION_TRACE_LEVEL, &quiet);

    SEncParamExt p;
    m_encoder->GetDefaultParams(&p);
    p.iUsageType = CAMERA_VIDEO_REAL_TIME;
    p.iPicWidth = width;
    p.iPicHeight = height;
    p.fMaxFrameRate = float(fps);
    p.iTargetBitrate = bitrate;
    p.iMaxBitrate = UNSPECIFIED_BIT_RATE;
    p.iRCMode = RC_BITRATE_MODE;
    p.bEnableFrameSkip = false;
    p.uiIntraPeriod = unsigned(fps) * 2;
    p.eSpsPpsIdStrategy = CONSTANT_ID; // the codec config stays the same for the whole stream
    p.iEntropyCodingModeFlag = 0;      // Android Auto wants baseline: no CABAC, no B-frames
    p.iNumRefFrame = 1;
    p.iMultipleThreadIdc = 1;
    p.iTemporalLayerNum = 1;
    p.iSpatialLayerNum = 1;
    p.bEnableSceneChangeDetect = false;
    p.bEnableAdaptiveQuant = false;
    p.bEnableBackgroundDetection = false;
    SSpatialLayerConfig &layer = p.sSpatialLayers[0];
    layer.iVideoWidth = width;
    layer.iVideoHeight = height;
    layer.fFrameRate = float(fps);
    layer.iSpatialBitrate = bitrate;
    layer.iMaxSpatialBitrate = UNSPECIFIED_BIT_RATE;
    layer.uiProfileIdc = PRO_BASELINE;
    layer.sSliceArgument.uiSliceMode = SM_SINGLE_SLICE;
    const int rv = m_encoder->InitializeExt(&p);
    if (rv != cmResultSuccess) {
        error = "encoder rejected " + std::to_string(width) + "x" + std::to_string(height) + " (error "
                + std::to_string(rv) + ")";
        close();
        return false;
    }
    int format = videoFormatI420;
    m_encoder->SetOption(ENCODER_OPTION_DATAFORMAT, &format);
    m_width = width;
    m_height = height;
    m_forceKey = false;
    return true;
}

void H264Encoder::close()
{
    if (!m_encoder)
        return;
    m_encoder->Uninitialize();
    WelsDestroySVCEncoder(m_encoder);
    m_encoder = nullptr;
}

bool H264Encoder::encode(const uint8_t *const planes[3], const int strides[3], int64_t ptsUs, Bytes &out)
{
    out.clear();
    if (!m_encoder)
        return false;
    if (m_forceKey.exchange(false))
        m_encoder->ForceIntraFrame(true);

    SSourcePicture pic;
    std::memset(&pic, 0, sizeof pic);
    pic.iColorFormat = videoFormatI420;
    pic.iPicWidth = m_width;
    pic.iPicHeight = m_height;
    pic.uiTimeStamp = ptsUs / 1000;
    for (int i = 0; i < 3; ++i) {
        pic.pData[i] = const_cast<uint8_t *>(planes[i]);
        pic.iStride[i] = strides[i];
    }
    SFrameBSInfo info;
    std::memset(&info, 0, sizeof info);
    if (m_encoder->EncodeFrame(&pic, &info) != cmResultSuccess)
        return false;
    if (info.eFrameType == videoFrameTypeSkip)
        return true;
    for (int l = 0; l < info.iLayerNum; ++l) {
        const SLayerBSInfo &layer = info.sLayerInfo[l];
        size_t size = 0;
        for (int n = 0; n < layer.iNalCount; ++n)
            size += size_t(layer.pNalLengthInByte[n]);
        out.insert(out.end(), layer.pBsBuf, layer.pBsBuf + size);
    }
    return true;
}

} // namespace coachman

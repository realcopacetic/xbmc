/*
 *  Copyright (C) 2024 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "TextureGLES.h"

#include "ServiceBroker.h"
#include "guilib/TextureFormats.h"
#include "guilib/TextureManager.h"
#include "messaging/ApplicationMessenger.h"
#include "rendering/GLExtensions.h"
#include "rendering/RenderSystem.h"
#include "rendering/gles/RenderSystemGLES.h"
#include "settings/AdvancedSettings.h"
#include "settings/SettingsComponent.h"
#include "utils/GLUtils.h"
#include "utils/Map.h"
#include "utils/MemUtils.h"
#include "utils/log.h"

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>

namespace
{
// clang-format off
// GLES 2.0 texture formats.
// Any extension used here is in the core 3.0 profile (except BGRA)
// format = (unsized) internalFormat (with core 2.0)
constexpr auto TextureMappingGLES20 = make_map<KD_TEX_FMT, TextureFormat>(
{
#if defined(GL_EXT_texture_rg)
  {KD_TEX_FMT_SDR_R8, {GL_RED_EXT}},
  {KD_TEX_FMT_SDR_RG8, {GL_RG_EXT}},
#endif
  {KD_TEX_FMT_SDR_R5G6B5, {GL_RGB, GL_FALSE, GL_FALSE, GL_UNSIGNED_SHORT_5_6_5}},
  {KD_TEX_FMT_SDR_RGB5_A1, {GL_RGBA, GL_FALSE, GL_FALSE, GL_UNSIGNED_SHORT_5_5_5_1}},
  {KD_TEX_FMT_SDR_RGBA4, {GL_RGBA, GL_FALSE, GL_FALSE, GL_UNSIGNED_SHORT_4_4_4_4}},
#if defined(GL_EXT_sRGB)
  {KD_TEX_FMT_SDR_RGB8, {GL_RGB, GL_SRGB_EXT}},
  {KD_TEX_FMT_SDR_RGBA8, {GL_RGBA, GL_SRGB_ALPHA_EXT}},
#else
  {KD_TEX_FMT_SDR_RGB8, {GL_RGB}},
  {KD_TEX_FMT_SDR_RGBA8, {GL_RGBA}},
#endif

#if defined(GL_EXT_texture_format_BGRA8888) || defined(GL_IMG_texture_format_BGRA8888)
  {KD_TEX_FMT_SDR_BGRA8, {GL_BGRA_EXT}},
#endif

#if defined(GL_EXT_texture_type_2_10_10_10_REV)
  {KD_TEX_FMT_HDR_RGB10_A2, {GL_RGBA, GL_FALSE, GL_FALSE, GL_UNSIGNED_INT_2_10_10_10_REV_EXT}},
#endif
#if defined(GL_OES_texture_half_float_linear)
  {KD_TEX_FMT_HDR_RGBA16f, {GL_RGBA, GL_FALSE, GL_FALSE, GL_HALF_FLOAT_OES}},
#endif

#if defined(GL_OES_compressed_ETC1_RGB8_texture)
  {KD_TEX_FMT_ETC1_RGB8, {GL_ETC1_RGB8_OES}},
#endif
});

// GLES 3.0 texture formats.
#if defined(GL_ES_VERSION_3_0)
constexpr auto TextureMappingGLES30 = make_map<KD_TEX_FMT, TextureFormat>(
{
#if defined(GL_EXT_texture_sRGB_R8) && defined(GL_EXT_texture_sRGB_RG8) // in gl2ext.h, but spec says >= 3.0
  {KD_TEX_FMT_SDR_R8, {GL_R8, GL_SR8_EXT, GL_RED}},
  {KD_TEX_FMT_SDR_RG8, {GL_RG8, GL_SRG8_EXT, GL_RG}},
#else
  {KD_TEX_FMT_SDR_R8, {GL_R8, GL_FALSE, GL_RED}},
  {KD_TEX_FMT_SDR_RG8, {GL_RG8, GL_FALSE, GL_RG}},
#endif
  {KD_TEX_FMT_SDR_R5G6B5, {GL_RGB565, GL_FALSE, GL_RGB, GL_UNSIGNED_SHORT_5_6_5}},
  {KD_TEX_FMT_SDR_RGB5_A1, {GL_RGB5_A1, GL_FALSE, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1}},
  {KD_TEX_FMT_SDR_RGBA4, {GL_RGBA4, GL_FALSE, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4}},
  {KD_TEX_FMT_SDR_RGB8, {GL_RGB8, GL_SRGB8, GL_RGB}},
  {KD_TEX_FMT_SDR_RGBA8, {GL_RGBA8, GL_SRGB8_ALPHA8, GL_RGBA}},

  {KD_TEX_FMT_HDR_R16f, {GL_R16F, GL_FALSE, GL_RED, GL_HALF_FLOAT}},
  {KD_TEX_FMT_HDR_RG16f, {GL_RG16F, GL_FALSE, GL_RG, GL_HALF_FLOAT}},
  {KD_TEX_FMT_HDR_R11F_G11F_B10F, {GL_R11F_G11F_B10F, GL_FALSE, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV}},
  {KD_TEX_FMT_HDR_RGB9_E5, {GL_RGB9_E5, GL_FALSE, GL_RGB, GL_UNSIGNED_INT_5_9_9_9_REV}},
  {KD_TEX_FMT_HDR_RGB10_A2, {GL_RGB10_A2, GL_FALSE, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV}},
  {KD_TEX_FMT_HDR_RGBA16f, {GL_RGBA16F, GL_FALSE, GL_RGBA, GL_HALF_FLOAT}},

  {KD_TEX_FMT_ETC1_RGB8, {GL_COMPRESSED_RGB8_ETC2, GL_COMPRESSED_SRGB8_ETC2}},

  {KD_TEX_FMT_ETC2_R11, {GL_COMPRESSED_R11_EAC}},
  {KD_TEX_FMT_ETC2_RG11, {GL_COMPRESSED_RG11_EAC}},
  {KD_TEX_FMT_ETC2_RGB8, {GL_COMPRESSED_RGB8_ETC2, GL_COMPRESSED_SRGB8_ETC2}},
  {KD_TEX_FMT_ETC2_RGB8_A1, {GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2, GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2}},
  {KD_TEX_FMT_ETC2_RGBA8, {GL_COMPRESSED_RGBA8_ETC2_EAC, GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC}},
});
#endif // GL_ES_VERSION_3_0

// Common GLES extensions (texture compression)
constexpr auto TextureMappingGLESExtensions = make_map<KD_TEX_FMT, TextureFormat>(
{
#if defined(GL_EXT_texture_compression_s3tc) && defined(GL_EXT_texture_compression_s3tc_srgb)
  {KD_TEX_FMT_S3TC_RGB8, {GL_COMPRESSED_RGB_S3TC_DXT1_EXT, GL_COMPRESSED_SRGB_S3TC_DXT1_EXT}},
  {KD_TEX_FMT_S3TC_RGB8_A1, {GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT}},
  {KD_TEX_FMT_S3TC_RGB8_A4, {GL_COMPRESSED_RGBA_S3TC_DXT3_EXT, GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT}},
  {KD_TEX_FMT_S3TC_RGBA8, {GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT}},
#elif defined(GL_EXT_texture_compression_s3tc)
  {KD_TEX_FMT_S3TC_RGB8, {GL_COMPRESSED_RGB_S3TC_DXT1_EXT}},
  {KD_TEX_FMT_S3TC_RGB8_A1, {GL_COMPRESSED_RGBA_S3TC_DXT1_EXT}},
  {KD_TEX_FMT_S3TC_RGB8_A4, {GL_COMPRESSED_RGBA_S3TC_DXT3_EXT}},
  {KD_TEX_FMT_S3TC_RGBA8, {GL_COMPRESSED_RGBA_S3TC_DXT5_EXT}},
#elif defined(GL_EXT_texture_compression_dxt1)
  {KD_TEX_FMT_S3TC_RGB8, {GL_COMPRESSED_RGB_S3TC_DXT1_EXT}},
  {KD_TEX_FMT_S3TC_RGB8_A1, {GL_COMPRESSED_RGBA_S3TC_DXT1_EXT}},
#endif

#if defined(GL_EXT_texture_compression_rgtc)
  {KD_TEX_FMT_RGTC_R11, {GL_COMPRESSED_RED_RGTC1_EXT}},
  {KD_TEX_FMT_RGTC_RG11, {GL_COMPRESSED_RED_GREEN_RGTC2_EXT}},
#endif

#if defined(GL_EXT_texture_compression_bptc)
  {KD_TEX_FMT_BPTC_RGB16F, {GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_EXT}},
  {KD_TEX_FMT_BPTC_RGBA8, {GL_COMPRESSED_RGBA_BPTC_UNORM_EXT, GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_EXT}},
#endif

#if defined(GL_KHR_texture_compression_astc_ldr) || defined(GL_KHR_texture_compression_astc_hdr)
  {KD_TEX_FMT_ASTC_LDR_4x4, {GL_COMPRESSED_RGBA_ASTC_4x4_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR}},
  {KD_TEX_FMT_ASTC_LDR_5x4, {GL_COMPRESSED_RGBA_ASTC_5x4_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_5x4_KHR}},
  {KD_TEX_FMT_ASTC_LDR_5x5, {GL_COMPRESSED_RGBA_ASTC_5x5_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_5x5_KHR}},
  {KD_TEX_FMT_ASTC_LDR_6x5, {GL_COMPRESSED_RGBA_ASTC_6x5_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_6x5_KHR}},
  {KD_TEX_FMT_ASTC_LDR_6x6, {GL_COMPRESSED_RGBA_ASTC_6x6_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_6x6_KHR}},
  {KD_TEX_FMT_ASTC_LDR_8x5, {GL_COMPRESSED_RGBA_ASTC_8x5_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_8x5_KHR}},
  {KD_TEX_FMT_ASTC_LDR_8x6, {GL_COMPRESSED_RGBA_ASTC_8x6_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_8x6_KHR}},
  {KD_TEX_FMT_ASTC_LDR_8x8, {GL_COMPRESSED_RGBA_ASTC_8x8_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_8x8_KHR}},
  {KD_TEX_FMT_ASTC_LDR_10x5, {GL_COMPRESSED_RGBA_ASTC_10x5_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_10x5_KHR}},
  {KD_TEX_FMT_ASTC_LDR_10x6, {GL_COMPRESSED_RGBA_ASTC_10x6_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_10x6_KHR}},
  {KD_TEX_FMT_ASTC_LDR_10x8, {GL_COMPRESSED_RGBA_ASTC_10x8_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_10x8_KHR}},
  {KD_TEX_FMT_ASTC_LDR_10x10, {GL_COMPRESSED_RGBA_ASTC_10x10_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_10x10_KHR}},
  {KD_TEX_FMT_ASTC_LDR_12x10, {GL_COMPRESSED_RGBA_ASTC_12x10_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_12x10_KHR}},
  {KD_TEX_FMT_ASTC_LDR_12x12, {GL_COMPRESSED_RGBA_ASTC_12x12_KHR, GL_COMPRESSED_SRGB8_ALPHA8_ASTC_12x12_KHR}},

  {KD_TEX_FMT_ASTC_HDR_4x4, {GL_COMPRESSED_RGBA_ASTC_4x4_KHR}},
  {KD_TEX_FMT_ASTC_HDR_5x4, {GL_COMPRESSED_RGBA_ASTC_5x4_KHR}},
  {KD_TEX_FMT_ASTC_HDR_5x5, {GL_COMPRESSED_RGBA_ASTC_5x5_KHR}},
  {KD_TEX_FMT_ASTC_HDR_6x5, {GL_COMPRESSED_RGBA_ASTC_6x5_KHR}},
  {KD_TEX_FMT_ASTC_HDR_6x6, {GL_COMPRESSED_RGBA_ASTC_6x6_KHR}},
  {KD_TEX_FMT_ASTC_HDR_8x5, {GL_COMPRESSED_RGBA_ASTC_8x5_KHR}},
  {KD_TEX_FMT_ASTC_HDR_8x6, {GL_COMPRESSED_RGBA_ASTC_8x6_KHR}},
  {KD_TEX_FMT_ASTC_HDR_8x8, {GL_COMPRESSED_RGBA_ASTC_8x8_KHR}},
  {KD_TEX_FMT_ASTC_HDR_10x5, {GL_COMPRESSED_RGBA_ASTC_10x5_KHR}},
  {KD_TEX_FMT_ASTC_HDR_10x6, {GL_COMPRESSED_RGBA_ASTC_10x6_KHR}},
  {KD_TEX_FMT_ASTC_HDR_10x8, {GL_COMPRESSED_RGBA_ASTC_10x8_KHR}},
  {KD_TEX_FMT_ASTC_HDR_10x10, {GL_COMPRESSED_RGBA_ASTC_10x10_KHR}},
  {KD_TEX_FMT_ASTC_HDR_12x10, {GL_COMPRESSED_RGBA_ASTC_12x10_KHR}},
  {KD_TEX_FMT_ASTC_HDR_12x12, {GL_COMPRESSED_RGBA_ASTC_12x12_KHR}},
#endif
});

constexpr auto SwizzleMapGLES = make_map<KD_TEX_SWIZ, TextureSwizzle>(
{
  {KD_TEX_SWIZ_RGBA, {GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA}},
  {KD_TEX_SWIZ_RGB1, {GL_RED, GL_GREEN, GL_BLUE, GL_ONE}},
  {KD_TEX_SWIZ_RRR1, {GL_RED, GL_RED, GL_RED, GL_ONE}},
  {KD_TEX_SWIZ_111R, {GL_ONE, GL_ONE, GL_ONE, GL_RED}},
  {KD_TEX_SWIZ_RRRG, {GL_RED, GL_RED, GL_RED, GL_GREEN}},
  {KD_TEX_SWIZ_RRRR, {GL_RED, GL_RED, GL_RED, GL_RED}},
  {KD_TEX_SWIZ_GGG1, {GL_GREEN, GL_GREEN, GL_GREEN, GL_ONE}},
  {KD_TEX_SWIZ_111G, {GL_ONE, GL_ONE, GL_ONE, GL_GREEN}},
  {KD_TEX_SWIZ_GGGA, {GL_GREEN, GL_GREEN, GL_GREEN, GL_ALPHA}},
  {KD_TEX_SWIZ_GGGG, {GL_GREEN, GL_GREEN, GL_GREEN, GL_GREEN}},
});
// clang-format on
} // namespace

std::unique_ptr<CTexture> CTexture::CreateTexture(unsigned int width,
                                                  unsigned int height,
                                                  XB_FMT format)
{
  return std::make_unique<CGLESTexture>(width, height, format);
}

#if defined(GL_ES_VERSION_3_0)
namespace
{
// Smaller pictures cost the main thread too little to be worth a buffer's fixed cost.
constexpr size_t PIXEL_BUFFER_MIN_SIZE = 4 * 1024 * 1024;
constexpr std::chrono::milliseconds PIXEL_BUFFER_WAIT{50};

struct PixelBufferRequest
{
  size_t size{0};
  GLuint buffer{0};
  void* data{nullptr};
  bool served{false};
  bool abandoned{false};
  std::mutex mutex;
  std::condition_variable answered;
  KODI::MESSAGING::ThreadMessageCallback message;
};

struct DroppedPixelBuffer
{
  KODI::MESSAGING::ThreadMessageCallback message;
  GLuint buffer;
};
} // namespace
#endif

CGLESTexture::CGLESTexture(unsigned int width, unsigned int height, XB_FMT format)
  : CTexture(width, height, format)
{
#if defined(GL_ES_VERSION_3_0)
  m_isGLESVersion30orNewer =
      static_cast<CRenderSystemGLES*>(CServiceBroker::GetRenderSystem())->SupportsTextureSwizzle();

#endif
}

CGLESTexture::~CGLESTexture()
{
  DestroyTextureObject();
#if defined(GL_ES_VERSION_3_0)
  if (m_pixelBuffer)
  {
    // never drawn: the buffer has to go on the thread that owns the context
    auto* dropped = new DroppedPixelBuffer{{}, m_pixelBuffer};
    dropped->message.userptr = dropped;
    dropped->message.callback = [](void* data)
    {
      std::unique_ptr<DroppedPixelBuffer> dropped(static_cast<DroppedPixelBuffer*>(data));
      glDeleteBuffers(1, &dropped->buffer);
    };
    CServiceBroker::GetAppMessenger()->PostMsg(TMSG_CALLBACK, -1, -1, &dropped->message);
  }
#endif
}

void CGLESTexture::StagePixels()
{
#if defined(GL_ES_VERSION_3_0)
  const int formatType = m_textureFormat & KD_TEX_FMT_TYPE_MASK;
  if (!m_isGLESVersion30orNewer || !m_pixels || m_bCacheMemory || IsMipmapped() ||
      (formatType != KD_TEX_FMT_SDR && formatType != KD_TEX_FMT_HDR) ||
      CServiceBroker::GetAppMessenger()->IsProcessThread())
    return;

  const size_t size = static_cast<size_t>(GetPitch()) * GetRows();
  if (size < PIXEL_BUFFER_MIN_SIZE)
    return;

  // Only the thread with the context can make and map the buffer; any thread can fill it.
  auto request = std::make_shared<PixelBufferRequest>();
  request->size = size;
  request->message.userptr = new std::shared_ptr<PixelBufferRequest>(request);
  request->message.callback = [](void* data)
  {
    std::unique_ptr<std::shared_ptr<PixelBufferRequest>> owner(
        static_cast<std::shared_ptr<PixelBufferRequest>*>(data));
    PixelBufferRequest& request = **owner;
    std::unique_lock lock(request.mutex);
    if (request.abandoned)
      return;

    const auto start = std::chrono::steady_clock::now(); // test builds only
    glGenBuffers(1, &request.buffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, request.buffer);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, request.size, nullptr, GL_STREAM_DRAW);
    request.data = glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, request.size,
                                    GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    if (!request.data)
    {
      glDeleteBuffers(1, &request.buffer);
      request.buffer = 0;
    }
    request.served = true;
    request.answered.notify_one();
    CLog::Log(LOGINFO, "PIXELBUFFER stage {} bytes {} us", request.size,
              std::chrono::duration_cast<std::chrono::microseconds>(
                  std::chrono::steady_clock::now() - start)
                  .count());
  };
  CServiceBroker::GetAppMessenger()->PostMsg(TMSG_CALLBACK, -1, -1, &request->message);

  {
    std::unique_lock lock(request->mutex);
    if (!request->answered.wait_for(lock, PIXEL_BUFFER_WAIT, [&] { return request->served; }))
    {
      // a busy main thread: hand over the old way rather than hold the picture back
      request->abandoned = true;
      CLog::LogF(LOGDEBUG, "no pixel buffer within {} ms, {}x{} goes the plain way",
                 PIXEL_BUFFER_WAIT.count(), m_textureWidth, m_textureHeight);
      return;
    }
  }
  if (!request->data)
    return;

  std::memcpy(request->data, m_pixels, size);
  KODI::MEMORY::AlignedFree(m_pixels);
  m_pixels = nullptr;
  m_pixelBuffer = request->buffer;
#endif
}

void CGLESTexture::ReleasePixelBuffer()
{
#if defined(GL_ES_VERSION_3_0)
  if (!m_pixelBuffer)
    return;
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
  glDeleteBuffers(1, &m_pixelBuffer);
  m_pixelBuffer = 0;
#endif
}

void CGLESTexture::CreateTextureObject()
{
  glGenTextures(1, (GLuint*)&m_texture);
}

void CGLESTexture::DestroyTextureObject()
{
  if (m_texture)
    CServiceBroker::GetGUI()->GetTextureManager().ReleaseHwTexture(m_texture);
}

void CGLESTexture::LoadToGPU()
{
  if (!m_pixels && !m_pixelBuffer)
  {
    // nothing to load - probably same image (no change)
    return;
  }
#if defined(GL_ES_VERSION_3_0)
  // Test builds only: lets a kit's script confirm which way this start hands pictures over.
  static std::once_flag logged;
  std::call_once(logged, [this]
  {
    CLog::Log(LOGINFO, "PIXELBUFFER upload={} gles3={}",
              CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_guiPixelBufferUpload,
              m_isGLESVersion30orNewer);
  });
  // Test builds only: what each hand-over of 256 KiB or more costs the main thread.
  struct HandOverTimer
  {
    const CGLESTexture& texture;
    const bool buffer;
    const std::chrono::steady_clock::time_point start{std::chrono::steady_clock::now()};
    ~HandOverTimer()
    {
      if (static_cast<size_t>(texture.GetPitch()) * texture.GetRows() >= 256 * 1024)
        CLog::Log(LOGINFO, "PIXELBUFFER handover {}x{} buffer={} {} us", texture.GetWidth(),
                  texture.GetHeight(), buffer,
                  std::chrono::duration_cast<std::chrono::microseconds>(
                      std::chrono::steady_clock::now() - start)
                      .count());
    }
  } timer{*this, m_pixelBuffer != 0};
#endif

  if (m_texture == 0)
  {
    // Have OpenGL generate a texture object handle for us
    // this happens only one time - the first time the texture is loaded
    CreateTextureObject();
  }

  // Bind the texture object
  glBindTexture(GL_TEXTURE_2D, m_texture);

  GLenum filter = (m_scalingMethod == TEXTURE_SCALING::NEAREST ? GL_NEAREST : GL_LINEAR);

  // Set the texture's stretching properties
  if (IsMipmapped())
  {
    GLenum mipmapFilter = (m_scalingMethod == TEXTURE_SCALING::NEAREST ? GL_LINEAR_MIPMAP_NEAREST
                                                                       : GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmapFilter);
  }
  else
  {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
  }

  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

#ifdef GL_TEXTURE_MAX_ANISOTROPY_EXT
  if (CGLExtensions::IsExtensionSupported(CGLExtensions::EXT_texture_filter_anisotropic))
  {
    int32_t aniso =
        CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_guiAnisotropicFiltering;
    if (aniso > 1)
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso);
  }
#endif

  unsigned int maxSize = CServiceBroker::GetRenderSystem()->GetMaxTextureSize();

  if (m_textureHeight > maxSize)
  {
    CLog::LogF(LOGERROR,
               "Image height {} too big to fit into single texture unit, truncating to {}",
               m_textureHeight, maxSize);
    m_textureHeight = maxSize;
  }

  if (m_textureWidth > maxSize)
  {
#if defined(GL_PACK_ROW_LENGTH)
    if (m_isGLESVersion30orNewer)
    {
      CLog::LogF(LOGERROR,
                 "Image width {} too big to fit into single texture unit, truncating to {}",
                 m_textureWidth, maxSize);

      glPixelStorei(GL_UNPACK_ROW_LENGTH, m_textureWidth);

      m_textureWidth = maxSize;
    }
    else
#endif
    {
      CLog::LogF(LOGERROR, "Image width {} too big, upload to GPU will fail", m_textureWidth);
    }
  }

  // there might not be any padding for the following formats, so we have to
  // read one/two bytes at the time.
  if (m_textureFormat == KD_TEX_FMT_SDR_R8)
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  if (m_textureFormat == KD_TEX_FMT_SDR_RG8)
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);

  TextureFormat glesFormat;
  if (m_isGLESVersion30orNewer)
  {
    KD_TEX_FMT textureFormat = m_textureFormat;
    bool swapRB = false;
    // Support for BGRA is hit and miss, swizzle instead
    if (textureFormat == KD_TEX_FMT_SDR_BGRA8)
    {
      textureFormat = KD_TEX_FMT_SDR_RGBA8;
      swapRB = true;
    }
    SetSwizzle(swapRB);
    glesFormat = GetFormatGLES30(textureFormat);
  }
  else
  {
    glesFormat = GetFormatGLES20(m_textureFormat);
  }

  if (glesFormat.internalFormat == GL_FALSE)
  {
    CLog::LogF(LOGDEBUG, "Failed to load texture. Unsupported format {}", m_textureFormat);
    ReleasePixelBuffer();
    m_loadedToGPU = true;
    return;
  }

  const int formatType = m_textureFormat & KD_TEX_FMT_TYPE_MASK;
  if (formatType == KD_TEX_FMT_SDR || formatType == KD_TEX_FMT_HDR)
  {
#if defined(GL_ES_VERSION_3_0)
    if (m_pixelBuffer)
    {
      // the pixels are in the buffer already (StagePixels), so the driver only has to adopt them
      glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_pixelBuffer);
      glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
    }
#endif
    glTexImage2D(GL_TEXTURE_2D, 0, glesFormat.internalFormat, m_textureWidth, m_textureHeight, 0,
                 glesFormat.format, glesFormat.type, m_pixels);
    ReleasePixelBuffer();
  }
  else
  {
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, glesFormat.internalFormat, m_textureWidth,
                           m_textureHeight, 0, GetPitch() * GetRows(), m_pixels);
  }
  if (IsMipmapped())
  {
    glGenerateMipmap(GL_TEXTURE_2D);
  }

#if defined(GL_UNPACK_ROW_LENGTH)
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
#endif

  VerifyGLState();

  if (!m_bCacheMemory)
  {
    KODI::MEMORY::AlignedFree(m_pixels);
    m_pixels = NULL;
  }

  m_loadedToGPU = true;
}

void CGLESTexture::BindToUnit(unsigned int unit)
{
  glActiveTexture(GL_TEXTURE0 + unit);
  glBindTexture(GL_TEXTURE_2D, m_texture);
}

bool CGLESTexture::SupportsFormat(KD_TEX_FMT textureFormat, KD_TEX_SWIZ textureSwizzle)
{
  // GLES 3.0 supports swizzles
  if (m_isGLESVersion30orNewer)
    return true;

  // GL_LUMINANCE;
  if (textureFormat == KD_TEX_FMT_SDR_R8 && textureSwizzle == KD_TEX_SWIZ_RRR1)
    return true;

  // GL_LUMINANCE_ALPHA;
  if (textureFormat == KD_TEX_FMT_SDR_RG8 && textureSwizzle == KD_TEX_SWIZ_RRRG)
    return true;

  // Shader based swizzling;
  if (textureSwizzle == KD_TEX_SWIZ_111R)
    return true;

  // all other GLES 2.0 swizzles would need separate shaders
  return textureSwizzle == KD_TEX_SWIZ_RGBA;
}

void CGLESTexture::SetSwizzle(bool swapRB)
{
#if defined(GL_ES_VERSION_3_0)
  TextureSwizzle swiz;

  const auto it = SwizzleMapGLES.find(m_textureSwizzle);
  if (it != SwizzleMapGLES.cend())
    swiz = it->second;

  if (swapRB)
  {
    SwapBlueRedSwizzle(swiz.r);
    SwapBlueRedSwizzle(swiz.g);
    SwapBlueRedSwizzle(swiz.b);
    SwapBlueRedSwizzle(swiz.a);
  }

  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, swiz.r);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, swiz.g);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, swiz.b);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, swiz.a);
#endif
}

void CGLESTexture::SwapBlueRedSwizzle(GLint& component)
{
  if (component == GL_RED)
    component = GL_BLUE;
  else if (component == GL_BLUE)
    component = GL_RED;
}

TextureFormat CGLESTexture::GetFormatGLES20(KD_TEX_FMT textureFormat)
{
  TextureFormat glFormat;
  const int formatType = textureFormat & KD_TEX_FMT_TYPE_MASK;

  // GLES 2.0 does not support swizzling. But for some Kodi formats+swizzles,
  // we can map GLES formats (Luminance, Luminance-Alpha, BGRA). The swizzle
  // "111R" is supported via fragment shaders. Other swizzles would need
  // additional specialized shaders, or format conversions.

  if (m_textureFormat == KD_TEX_FMT_SDR_R8 &&
      (m_textureSwizzle == KD_TEX_SWIZ_RRR1 || m_textureSwizzle == KD_TEX_SWIZ_111R))
  {
    glFormat.format = glFormat.internalFormat = GL_LUMINANCE;
  }
  else if (m_textureFormat == KD_TEX_FMT_SDR_RG8 && m_textureSwizzle == KD_TEX_SWIZ_RRRG)
  {
    glFormat.format = glFormat.internalFormat = GL_LUMINANCE_ALPHA;
  }
  else if (m_textureFormat == KD_TEX_FMT_SDR_BGRA8 && m_textureSwizzle == KD_TEX_SWIZ_RGBA &&
           !CGLExtensions::IsExtensionSupported(CGLExtensions::EXT_texture_format_BGRA8888) &&
           !CGLExtensions::IsExtensionSupported(CGLExtensions::IMG_texture_format_BGRA8888))
  {
#if defined(GL_APPLE_texture_format_BGRA8888)
    if (CGLExtensions::IsExtensionSupported(CGLExtensions::APPLE_texture_format_BGRA8888))
    {
      glFormat.internalFormat = GL_RGBA;
      glFormat.format = GL_BGRA_EXT;
    }
    else
#endif
    {
      SwapBlueRed(m_pixels, m_textureHeight, GetPitch());
      glFormat.format = glFormat.internalFormat = GL_RGBA;
    }
  }
  else if (formatType == KD_TEX_FMT_SDR || formatType == KD_TEX_FMT_HDR ||
           formatType == KD_TEX_FMT_ETC1)
  {
    const auto it = TextureMappingGLES20.find(textureFormat);
    if (it != TextureMappingGLES20.cend())
      glFormat = it->second;
    glFormat.format = glFormat.internalFormat;
  }
  else
  {
    const auto it = TextureMappingGLESExtensions.find(textureFormat);
    if (it != TextureMappingGLESExtensions.cend())
      glFormat = it->second;
  }

  return glFormat;
}

TextureFormat CGLESTexture::GetFormatGLES30(KD_TEX_FMT textureFormat)
{
  TextureFormat glFormat;
  const int formatType = textureFormat & KD_TEX_FMT_TYPE_MASK;

  if (formatType == KD_TEX_FMT_SDR || formatType == KD_TEX_FMT_HDR ||
      formatType == KD_TEX_FMT_ETC1 || formatType == KD_TEX_FMT_ETC2)
  {
#if defined(GL_ES_VERSION_3_0)
    const auto it = TextureMappingGLES30.find(textureFormat);
    if (it != TextureMappingGLES30.cend())
      glFormat = it->second;
#else
    const auto it = TextureMappingGLES20.find(textureFormat);
    if (it != TextureMappingGLES20.cend())
      glFormat = it->second;
    glFormat.format = glFormat.internalFormat;
#endif
  }
  else
  {
    const auto it = TextureMappingGLESExtensions.find(textureFormat);
    if (it != TextureMappingGLESExtensions.cend())
      glFormat = it->second;
  }

  return glFormat;
}

GLuint CGLESTexture::GetTextureID() const
{
  return m_texture;
}

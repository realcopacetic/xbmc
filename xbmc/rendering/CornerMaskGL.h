/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#pragma once

#include "system_gl.h"

struct CornerMask;

/*! \brief Fills in the matrix and scale of a mask for the current transform. */
bool ProjectCornerMask(CornerMask& mask, const GLint viewPort[4]);

/*! \brief The uniforms of a shader that fades its output at the corners of group masks. */
class CCornerMaskUniforms
{
public:
  static constexpr int MAX_MASKS = 2;

  void Locate(GLuint program);

  /*! \brief Uploads the innermost masks in force. The shader is built for as many as there are. */
  void Upload() const;

private:
  GLint m_matrix{-1};
  GLint m_rect{-1};
  GLint m_radii{-1};
  GLint m_scale{-1};
};

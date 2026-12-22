/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

uniform mat3 m_maskMatrix[KODI_CORNER_MASKS]; // clip space x, y, w to mask coordinates
#ifdef GL_FRAGMENT_PRECISION_HIGH
varying highp vec3 m_maskPos[KODI_CORNER_MASKS];
#else
varying mediump vec3 m_maskPos[KODI_CORNER_MASKS];
#endif

void setMaskPos()
{
  for (int i = 0; i < KODI_CORNER_MASKS; i++)
    m_maskPos[i] = m_maskMatrix[i] * gl_Position.xyw;
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#ifdef GL_FRAGMENT_PRECISION_HIGH
#define MASK_PRECISION highp
#else
#define MASK_PRECISION mediump
#endif

varying MASK_PRECISION vec3 m_maskPos[KODI_CORNER_MASKS];
uniform MASK_PRECISION vec4 m_maskRect[KODI_CORNER_MASKS]; // center, half size
uniform MASK_PRECISION vec4 m_maskRadii[KODI_CORNER_MASKS]; // tl, tr, br, bl
uniform MASK_PRECISION float m_maskScale[KODI_CORNER_MASKS]; // pixels per unit

// Coverage of this pixel by every rounded group mask it is drawn in.
float cornerMask()
{
  float coverage = 1.0;
  for (int i = 0; i < KODI_CORNER_MASKS; i++)
  {
    MASK_PRECISION vec2 p = m_maskPos[i].xy / m_maskPos[i].z - m_maskRect[i].xy;
    MASK_PRECISION vec2 side = p.x < 0.0 ? m_maskRadii[i].xw : m_maskRadii[i].yz;
    MASK_PRECISION float radius = p.y < 0.0 ? side.x : side.y;
    MASK_PRECISION vec2 q = abs(p) - m_maskRect[i].zw + radius;
    MASK_PRECISION float distance = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
    coverage = min(coverage, clamp(0.5 - distance * m_maskScale[i], 0.0, 1.0));
  }
  return coverage;
}

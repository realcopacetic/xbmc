/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

varying vec3 m_maskPos[KODI_CORNER_MASKS];
uniform vec4 m_maskRect[KODI_CORNER_MASKS]; // center, half size
uniform vec4 m_maskRadii[KODI_CORNER_MASKS]; // tl, tr, br, bl
uniform float m_maskScale[KODI_CORNER_MASKS]; // pixels per unit

// Coverage of this pixel by every rounded group mask it is drawn in.
float cornerMask()
{
  float coverage = 1.0;
  for (int i = 0; i < KODI_CORNER_MASKS; i++)
  {
    vec2 p = m_maskPos[i].xy / m_maskPos[i].z - m_maskRect[i].xy;
    vec2 side = p.x < 0.0 ? m_maskRadii[i].xw : m_maskRadii[i].yz;
    float radius = p.y < 0.0 ? side.x : side.y;
    vec2 q = abs(p) - m_maskRect[i].zw + radius;
    float distance = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
    coverage = min(coverage, clamp(0.5 - distance * m_maskScale[i], 0.0, 1.0));
  }
  return coverage;
}

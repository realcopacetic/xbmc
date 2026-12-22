/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "CornerMaskGL.h"

#include "MatrixGL.h"
#include "ServiceBroker.h"
#include "windowing/GraphicContext.h"
#include "windowing/WinSystem.h"

#include <algorithm>
#include <array>
#include <cmath>

bool ProjectCornerMask(CornerMask& mask, const GLint viewPort[4])
{
  CMatrixGL full = glMatrixProject.Get();
  full.MultMatrixf(glMatrixModview.Get());
  full.MultMatrixf(CMatrixGL(CServiceBroker::GetWinSystem()->GetGfxContext().GetGUIMatrix()));
  std::array<double, 16> m;
  std::copy_n(static_cast<const float*>(full), m.size(), m.begin());

  // The mask lies in the plane z = 0, so its position in clip space is a 3x3 matrix of x, y and 1.
  const double a = m[0], b = m[4], c = m[12];
  const double d = m[1], e = m[5], f = m[13];
  const double g = m[3], h = m[7], i = m[15];
  const double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
  if (std::abs(det) < 1e-12)
    return false;

  const std::array<double, 9> inverse{e * i - f * h, f * g - d * i, d * h - e * g,
                                      c * h - b * i, a * i - c * g, b * g - a * h,
                                      b * f - c * e, c * d - a * f, a * e - b * d};
  for (std::size_t n = 0; n < inverse.size(); n++)
    mask.matrix[n] = static_cast<float>(inverse[n] / det);

  // The area scale of a projective map is its determinant over w cubed.
  const CPoint center((mask.rect.x1 + mask.rect.x2) / 2, (mask.rect.y1 + mask.rect.y2) / 2);
  const double w = g * static_cast<double>(center.x) + h * static_cast<double>(center.y) + i;
  mask.scale =
      static_cast<float>(std::sqrt(std::abs(det / (w * w * w)) * viewPort[2] * viewPort[3] / 4.0));
  return true;
}

void CCornerMaskUniforms::Locate(GLuint program)
{
  m_matrix = glGetUniformLocation(program, "m_maskMatrix");
  m_rect = glGetUniformLocation(program, "m_maskRect");
  m_radii = glGetUniformLocation(program, "m_maskRadii");
  m_scale = glGetUniformLocation(program, "m_maskScale");
}

void CCornerMaskUniforms::Upload() const
{
  if (m_matrix < 0)
    return;

  const auto& masks = CServiceBroker::GetWinSystem()->GetGfxContext().GetCornerMasks();
  const int count = std::min(static_cast<int>(masks.size()), MAX_MASKS);
  std::array<std::array<float, 9>, MAX_MASKS> matrices{};
  std::array<std::array<float, 4>, MAX_MASKS> rects{};
  std::array<std::array<float, 4>, MAX_MASKS> radii{};
  std::array<float, MAX_MASKS> scales{};
  for (int i = 0; i < count; i++)
  {
    const CornerMask& mask = masks[masks.size() - count + i];
    const CRect& r = mask.rect;
    matrices[i] = mask.matrix;
    rects[i] = {(r.x1 + r.x2) / 2, (r.y1 + r.y2) / 2, r.Width() / 2, r.Height() / 2};
    radii[i] = mask.radii;
    scales[i] = mask.scale;
  }
  glUniformMatrix3fv(m_matrix, count, GL_FALSE, matrices[0].data());
  glUniform4fv(m_rect, count, rects[0].data());
  glUniform4fv(m_radii, count, radii[0].data());
  glUniform1fv(m_scale, count, scales.data());
}

/*
 *  Copyright (C) 2005-2018 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "GUIControlGroupMask.h"

#include "GUITexture.h"
#include "ServiceBroker.h"
#include "guilib/GUIControl.h"
#include "guilib/GUIControlGroup.h"
#include "rendering/RenderSystem.h"
#include "utils/Geometry.h"
#include "windowing/GraphicContext.h"
#include "windowing/WinSystem.h"

#include <algorithm>

using namespace KODI;

CGUIControlGroupMask::CGUIControlGroupMask(
    int parentID, int controlID, float posX, float posY, float width, float height)
  : CGUIControlGroup(parentID, controlID, posX, posY, width, height)
{
  ControlType = GUICONTROL_GROUPMASK;
}

CGUIControlGroupMask::CGUIControlGroupMask(const CGUIControlGroupMask& control)
  : CGUIControlGroup(control),
    m_cornerRadii(control.m_cornerRadii)
{
  ControlType = GUICONTROL_GROUPMASK;
}

void CGUIControlGroupMask::Process(unsigned int currentTime, CDirtyRegionList& dirtyregions)
{
  CGUIControl::Process(currentTime, dirtyregions);

  CPoint pos(GetPosition());
  CServiceBroker::GetWinSystem()->GetGfxContext().SetOrigin(pos.x, pos.y);

  for (auto* control : m_children)
  {
    control->UpdateVisibility(m_item);
    // dirty regions are greedy atm, and should be restricted to the m_renderRegion
    control->DoProcess(currentTime, dirtyregions);
  }

  CServiceBroker::GetWinSystem()->GetGfxContext().RestoreOrigin();
  m_item = nullptr;
}

void CGUIControlGroupMask::UpdateVisibility(const CGUIListItem* item)
{
  CGUIControlGroup::UpdateVisibility(item);
  m_item = item;
}

void CGUIControlGroupMask::UpdateInfo(const CGUIListItem* item)
{
  for (auto* control : m_children)
  {
    control->UpdateInfo(item);
    control->UpdateVisibility(item);
  }
}

bool CGUIControlGroupMask::HasCorners() const
{
  return std::ranges::any_of(m_cornerRadii, [](float radius) { return radius > 0.0f; });
}

CornerMask CGUIControlGroupMask::MakeCornerMask() const
{
  CornerMask mask{.rect = CalcRenderRegion()};
  const float limit = std::min(mask.rect.Width(), mask.rect.Height()) / 2;
  std::ranges::transform(m_cornerRadii, mask.radii.begin(),
                         [limit](float radius) { return std::clamp(radius, 0.0f, limit); });
  return mask;
}

void CGUIControlGroupMask::Render()
{
  CGraphicContext& context = CServiceBroker::GetWinSystem()->GetGfxContext();
  CornerMask mask;
  const bool rounded = HasCorners() && [&]
  {
    mask = MakeCornerMask();
    return CServiceBroker::GetRenderSystem()->PrepareCornerMask(mask);
  }();

  const RENDER_ORDER renderOrder = CServiceBroker::GetWinSystem()->GetGfxContext().GetRenderOrder();
  if (renderOrder == RENDER_ORDER_FRONT_TO_BACK || renderOrder == RENDER_ORDER_ALL_BACK_TO_FRONT)
  {
    // Smart redraw can skip Process(), so reserve layers for the masks being rendered.
    m_stencilLayer = STENCIL_LAYER::NONE;
    // we need a stencil mask if have a rotation (or in case we have more complex geometry)
    // the shaders of a rounded mask cut its rotated edges too
    if (!rounded && context.GetGUIMatrix().HasRotation())
      m_stencilLayer =
          CServiceBroker::GetWinSystem()->GetGfxContext().AddStencilRectToBucket(m_renderRegion);
  }

  // limit of all available stencil layers has been reached.
  if (m_stencilLayer == STENCIL_LAYER::INVALID)
    return;

  const CRect oldScissor = CServiceBroker::GetWinSystem()->GetGfxContext().GetScissors();
  CRect region = m_renderRegion;
  region.Intersect(oldScissor);

  CServiceBroker::GetWinSystem()->GetGfxContext().SetScissors(region);

  if (m_stencilLayer != STENCIL_LAYER::NONE)
  {
    // rendering just once is enough, as long as it is the first pass.
    if (renderOrder == RENDER_ORDER_FRONT_TO_BACK || renderOrder == RENDER_ORDER_ALL_BACK_TO_FRONT)
      CGUITexture::DrawStencilQuad(CalcRenderRegion(), m_stencilLayer);

    CServiceBroker::GetWinSystem()->GetGfxContext().SetStencilLayer(m_stencilLayer);
  }

  if (rounded)
    context.SetCornerMask(mask);

  CGUIControlGroup::Render();

  if (rounded)
    context.RestoreCornerMask();

  if (m_stencilLayer != STENCIL_LAYER::NONE)
    CServiceBroker::GetWinSystem()->GetGfxContext().RestoreStencilLayer();

  CServiceBroker::GetWinSystem()->GetGfxContext().SetScissors(oldScissor);
}

EVENT_RESULT CGUIControlGroupMask::SendMouseEvent(const CPoint& point,
                                                  const MOUSE::CMouseEvent& event)
{
  // transform our position into child coordinates
  CPoint childPoint(point);
  m_transform.InverseTransformPosition(childPoint.x, childPoint.y);

  // bail if we don't hit the masked area
  // all checks are done on a transformed quad
  if (!HitTest(childPoint))
  {
    m_focusedControl = 0;
    return EVENT_RESULT_UNHANDLED;
  }

  return CGUIControlGroup::SendMouseEvent(point, event);
}

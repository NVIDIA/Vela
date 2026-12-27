// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#include "vsr/rendering/view/ViewThroughCamera.hpp"
// vsr_scene
#include "vsr/scene/algorithms/cameraNode.hpp"
// std
#include <algorithm>
#include <string_view>
#include <vector>

namespace vsr::rendering {

namespace {

bool isFrameParameter(std::string_view name)
{
  return name == "position" || name == "direction" || name == "up";
}

// Whether 'p', a parameter of 'source', also means something to a camera with
// another subtype. Values nobody changed don't count: they would only reset
// what was chosen for that camera, like where it is focused.
bool isTransferable(const scene::Camera &source,
    const char *name,
    const scene::Parameter &p,
    const scene::Camera &view)
{
  const scene::Camera defaults(source.subtype());
  const auto *d = defaults.parameter(name);
  if (d && d->value() == p.value() && d->isEnabled() == p.isEnabled())
    return false;
  // 'aspect' applies to all cameras, but only exists once it was set.
  const auto *v = view.parameter(name);
  return v ? v->value().type() == p.value().type()
           : std::string_view(name) == "aspect";
}

struct Assignment
{
  core::Token name;
  core::Any value;
  bool enabled{true};
};

bool differs(const scene::Camera &view, const Assignment &a)
{
  const auto *p = view.parameter(a.name);
  return !p || !(p->value() == a.value) || p->isEnabled() != a.enabled;
}

void assign(scene::Camera &view, const Assignment &a)
{
  auto *p = view.parameter(a.name);
  if (!p)
    p = &view.addParameter(a.name);
  if (!(p->value() == a.value))
    p->setValue(a.value);
  if (p->isEnabled() != a.enabled)
    p->setEnabled(a.enabled);
}

} // namespace

ViewThroughSync syncViewCameraFromNode(
    scene::Camera &view, scene::LayerNodeRef node)
{
  const auto *source = scene::cameraOf(node);
  const auto frame = scene::resolveCameraFrame(node);
  if (!source || !frame)
    return ViewThroughSync::NO_CAMERA;

  const bool sameSubtype = source->subtype() == view.subtype();
  std::vector<Assignment> assignments;
  for (size_t i = 0; i < source->numParameters(); ++i) {
    const char *name = source->parameterNameAt(i);
    const auto &p = source->parameterAt(i);
    if (isFrameParameter(name) || anari::isObject(p.value().type()))
      continue;
    if (!sameSubtype && !isTransferable(*source, name, p, view))
      continue;
    assignments.push_back({name, p.value(), p.isEnabled()});
  }
  assignments.push_back({"position", core::Any(frame->position)});
  assignments.push_back({"direction", core::Any(frame->direction)});
  assignments.push_back({"up", core::Any(frame->up)});

  // Even an empty batch counts as a parameter change: open one only when a
  // value really differs.
  assignments.erase(std::remove_if(assignments.begin(),
                        assignments.end(),
                        [&](const Assignment &a) { return !differs(view, a); }),
      assignments.end());
  if (assignments.empty())
    return ViewThroughSync::UPDATED;

  view.beginParameterBatch();
  for (const auto &a : assignments)
    assign(view, a);
  view.endParameterBatch();

  return ViewThroughSync::UPDATED;
}

std::optional<CameraView> makeCameraViewFromParameters(const scene::Camera &c)
{
  const scene::CameraFrame defaults;
  const auto eye =
      c.parameterValueAs<math::float3>("position").value_or(defaults.position);
  const auto dir = c.parameterValueAs<math::float3>("direction")
                       .value_or(defaults.direction);
  const auto up = c.parameterValueAs<math::float3>("up").value_or(defaults.up);

  std::optional<CameraView> view;
  if (c.subtype() == scene::tokens::camera::perspective) {
    view = CameraView::perspective(eye,
        dir,
        up,
        c.parameterValueAs<float>("fovy").value_or(math::radians(40.f)));
  } else if (c.subtype() == scene::tokens::camera::orthographic) {
    view = CameraView::orthographic(
        eye, dir, up, c.parameterValueAs<float>("height").value_or(1.f));
  }
  if (view)
    view->aspect = c.parameterValueAs<float>("aspect").value_or(0.f);
  return view;
}

} // namespace vsr::rendering

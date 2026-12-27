// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#include "vsr/scene/algorithms/cameraNode.hpp"
#include "vsr/scene/Layer.hpp"
#include "vsr/scene/Scene.hpp"
#include "vsr/scene/objects/Camera.hpp"
// std
#include <cmath>

namespace vsr::scene {

namespace {

math::float3 orDefault(const Camera &c, const char *name, math::float3 fallback)
{
  return c.parameterValueAs<math::float3>(name).value_or(fallback);
}

math::float3 transformPoint(const math::mat4 &m, const math::float3 &p)
{
  const auto r = math::mul(m, math::float4(p, 1.f));
  return math::float3(r.x, r.y, r.z);
}

math::float3 transformVector(const math::mat4 &m, const math::float3 &v)
{
  const auto r = math::mul(m, math::float4(v, 0.f));
  return math::float3(r.x, r.y, r.z);
}

bool normalizeInPlace(math::float3 &v)
{
  const float l = math::length(v);
  if (!(l > 0.f) || !std::isfinite(l))
    return false;
  v = v / l;
  return true;
}

} // namespace

bool isCameraNode(LayerNodeRef node)
{
  return cameraOf(node) != nullptr;
}

Camera *cameraOf(LayerNodeRef node)
{
  if (!node.valid() || (*node)->type() != ANARI_CAMERA)
    return nullptr;
  return static_cast<Camera *>((*node)->getObject());
}

bool isEnabledInLayer(LayerNodeRef node)
{
  for (auto n = node; n.valid(); n = n->parent()) {
    if (!(*n)->isEnabled())
      return false;
  }
  return node.valid();
}

math::mat4 worldTransformOf(LayerNodeRef node)
{
  auto m = math::IDENTITY_MAT4;
  for (auto n = node; n.valid(); n = n->parent()) {
    if ((*n)->isTransform())
      m = math::mul((*n)->getTransform(), m);
  }
  return m;
}

std::optional<CameraFrame> resolveCameraFrame(LayerNodeRef node)
{
  const auto *camera = cameraOf(node);
  if (!camera || !isEnabledInLayer(node))
    return std::nullopt;

  const CameraFrame local;
  const auto m = worldTransformOf(node);

  CameraFrame pose;
  pose.position =
      transformPoint(m, orDefault(*camera, "position", local.position));
  pose.direction =
      transformVector(m, orDefault(*camera, "direction", local.direction));
  pose.up = transformVector(m, orDefault(*camera, "up", local.up));

  if (!normalizeInPlace(pose.direction))
    pose.direction = local.direction;
  // A non-uniform scale can skew up away from direction; keep the frame
  // orthogonal, falling back to the transformed local up axis if they align.
  pose.up = pose.up - math::dot(pose.up, pose.direction) * pose.direction;
  if (!normalizeInPlace(pose.up)) {
    pose.up = transformVector(m, local.up);
    pose.up = pose.up - math::dot(pose.up, pose.direction) * pose.direction;
    if (!normalizeInPlace(pose.up))
      pose.up = local.up;
  }
  return pose;
}

std::vector<LayerNodeRef> findCameraNodes(Layer &layer)
{
  std::vector<LayerNodeRef> nodes;
  layer.traverse(layer.root(), [&](LayerNode &n, int) {
    if (n->type() == ANARI_CAMERA && n->getObject())
      nodes.push_back(layer.at(n.index()));
    return true;
  });
  return nodes;
}

LayerNodeRef firstCameraNodeOf(Scene &scene, const Camera &camera)
{
  // Most Cameras are referenced by no Layer at all: skip the traversal.
  if (camera.useCount(Object::UseKind::LAYER) == 0)
    return {};
  for (size_t i = 0; i < scene.numberOfLayers(); ++i) {
    auto *layer = scene.layer(i);
    if (!layer)
      continue;
    for (auto node : findCameraNodes(*layer)) {
      if (cameraOf(node) == &camera)
        return node;
    }
  }
  return {};
}

} // namespace vsr::scene

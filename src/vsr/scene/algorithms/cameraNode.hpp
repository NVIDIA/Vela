// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "vsr/scene/LayerNodeData.hpp"
// std
#include <optional>

namespace vsr::scene {

struct Camera;
struct Scene;

/*
 * Camera Nodes: Layer object nodes that reference a Camera. The Camera's
 * position, direction and up are in the node's local frame; the transform
 * nodes above it place the camera in the world, the way they place a Light.
 *
 * Example:
 *   if (auto frame = resolveCameraFrame(node))
 *     viewCamera->setParameter("position", frame->position);
 */

// A world-space camera frame.
struct CameraFrame
{
  math::float3 position{0.f, 0.f, 0.f};
  math::float3 direction{0.f, 0.f, -1.f};
  math::float3 up{0.f, 1.f, 0.f};
};

// Whether 'node' is a valid Layer node that references a Camera.
bool isCameraNode(LayerNodeRef node);

// The Camera a Camera Node references; null if 'node' is not one.
Camera *cameraOf(LayerNodeRef node);

// Whether 'node' and all of its ancestors are enabled, as rendering requires.
bool isEnabledInLayer(LayerNodeRef node);

// The product of the transform nodes from the Layer root down to 'node',
// 'node' included. Transform array nodes are not single placements and are
// skipped.
math::mat4 worldTransformOf(LayerNodeRef node);

// The Camera's own frame placed by worldTransformOf(node). Direction and up
// are normalized, and up is made orthogonal to direction. Empty if 'node' is
// not a Camera Node or is disabled, itself or through an ancestor.
std::optional<CameraFrame> resolveCameraFrame(LayerNodeRef node);

// Every Camera Node in 'layer', in traversal order.
std::vector<LayerNodeRef> findCameraNodes(Layer &layer);

// The first Camera Node, over 'scene's layers in order, that references
// 'camera'; invalid if none does.
LayerNodeRef firstCameraNodeOf(Scene &scene, const Camera &camera);

} // namespace vsr::scene

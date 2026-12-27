// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "CameraView.h"
// vsr_scene
#include "vsr/scene/LayerNodeData.hpp"
#include "vsr/scene/objects/Camera.hpp"
// std
#include <optional>

namespace vsr::rendering {

/*
 * View-Through: a viewport rendering through a Camera Node renders with a
 * private view Camera, never the node's Camera, whose parameters are in the
 * node's local frame and may be shared by other nodes and viewports. This
 * copies what the node's Camera says about the projection into the view
 * Camera and places it at the node's world frame.
 *
 * Example:
 *   if (!syncViewCameraFromNode(*viewCamera, node))
 *     leaveViewThrough();
 */

enum class ViewThroughSync
{
  UPDATED, // 'view' now looks through the node
  NO_CAMERA, // the node is gone, disabled, or no longer a Camera Node
};

// Copy every non-object parameter of the node's Camera except position,
// direction and up into 'view', then set those three to the node's world
// frame. If 'view' has another subtype, it keeps its own projection: only
// parameters both have are copied, and only if they aren't defaults. Values
// that already match are left alone, so calling this every frame changes
// nothing until the node, its Camera or an ancestor transform does.
ViewThroughSync syncViewCameraFromNode(
    scene::Camera &view, scene::LayerNodeRef node);

// The projection 'c' renders with, read from its own position, direction, up
// and fovy or height, for a camera no manipulator drives (a view Camera
// looking through a Camera Node). Nothing for subtypes other than perspective
// and orthographic.
std::optional<CameraView> makeCameraViewFromParameters(const scene::Camera &c);

} // namespace vsr::rendering

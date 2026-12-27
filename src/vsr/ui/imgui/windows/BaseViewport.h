// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "RendererList.h"
#include "Window.h"
// vsr_rendering
#include "vsr/rendering/pipeline/ImagePipeline.h"
#include "vsr/rendering/view/CameraView.h"
// vsr_scene
#include "vsr/scene/LayerNodeData.hpp"
// imgui
#include <imgui.h>
// ImGuizmo
#include <ImGuizmo.h>
// imoguizmo
#include <imoguizmo.hpp>
// std
#include <optional>

namespace vsr::ui::imgui {

// Metadata key marking a viewport's private view-through Camera.
inline constexpr const char *VIEW_THROUGH_CAMERA_METADATA =
    "vsr.viewThroughCamera";

/*
 * This is a base class for viewports in the VSR UI. It provides common
 * functionality for managing default cameras, renderers, and an image pipeline,
 * as well as a common UI for interacting with these things. It is intended to
 * be subclassed for specific viewport types (eg. a viewport that shows the main
 * scene, a viewport that shows a render preview, etc.) that can customize the
 * UI and rendering as needed.
 */
struct BaseViewport : public Window
{
  BaseViewport(Application *app, const char *name);
  virtual ~BaseViewport() override;

  void buildUI() override;
  void setManipulator(vsr::rendering::Manipulator *m);

 protected:
  void saveSettings(vsr::core::DataNode &thisWindowRoot) override;
  void loadSettings(vsr::core::DataNode &thisWindowRoot) override;

  /////////////////////////////////////////////////////////////////////////////
  // The following represents the internal API for child classes to use common
  // functionality -- methods are organized by theme using a prefix.
  void viewport_setActive(bool active); // global toggle for display/input/etc.
  bool viewport_isActive() const;
  virtual void viewport_reshape(vsr::math::int2 newWindowSize);

  virtual void imagePipeline_populate(vsr::rendering::ImagePipeline &p) = 0;
  void imagePipeline_setup();
  bool imagePipeline_isSetup() const;
  void imagePipeline_setDimensions(uint32_t width, uint32_t height);
  void imagePipeline_render();
  void imagePipeline_teardown();
  const vsr::rendering::ImagePipeline &imagePipeline() const;

  void camera_update(bool force = false);
  void camera_setCurrent(vsr::scene::CameraAppRef c);
  virtual void camera_setUseImplicitAspectRatio(bool on);
  virtual void camera_resetView(bool resetAzEl = true) = 0;
  virtual void camera_centerView() = 0;

  // View-Through: render through a Camera Node with a private view Camera
  // that follows the node, its Camera and the transforms above it. If the
  // current camera isn't perspective, it follows the node instead, so that the
  // camera model stays. This
  // viewport's own camera input, picking another camera, or the node going
  // away or being disabled ends it. False if 'node' is not a Camera Node.
  bool camera_viewThrough(vsr::scene::LayerNodeRef node);
  // Stop viewing through, continuing as a free camera from the pose shown:
  // the manipulator adopts it, so the view does not jump.
  void camera_leaveViewThrough();
  bool camera_isViewingThrough() const;
  vsr::scene::LayerNodeRef camera_viewThroughNode() const;
  // The projection this viewport shows: the view Camera's own while viewing
  // through, the manipulator's otherwise.
  std::optional<vsr::rendering::CameraView> camera_view() const;

  // The renderer actions are optional and go together: a viewport that
  // implements all three returns true from renderer_hasActions(), and only
  // then does the Renderer menu offer them. The defaults do nothing.
  virtual bool renderer_hasActions() const;
  virtual void renderer_clone();
  virtual void renderer_resetParameterDefaults();
  // Replace every renderer object of the current device with the standard
  // set queried from the device, as a device with none gets on load.
  virtual void renderer_reloadDefaults();

  bool gizmo_canShow() const;

  void ui_handleInput();
  void ui_gizmo();
  bool ui_orientationWidget(); // returns true if widget consumed mouse input
  void ui_animationSlider();
  // The Renderer menu: the renderer subtypes to pick from, then the current
  // renderer's parameters. Pass false when the viewport does not own which
  // renderer is active -- a thin client whose server picks it, say -- and the
  // menu leaves out everything that changes that choice (the subtype list,
  // and the renderer actions), showing the current renderer's parameters
  // alone. The renderer actions (cloning, and the resets to the device's
  // defaults) also need renderer_hasActions().
  void ui_menubar_Renderer(bool selectableRenderers = true);
  void ui_menubar_Camera();
  // The Camera Nodes of every layer, to view through one in this viewport.
  void ui_menu_ViewThrough();
  void ui_menubar_TransformManipulator();
  /////////////////////////////////////////////////////////////////////////////

  struct CameraState
  {
    vsr::scene::CameraAppRef current;
    vsr::rendering::Manipulator localArcball;
    vsr::rendering::Manipulator *arcball{nullptr};
    vsr::rendering::UpdateToken arcballToken{0};
    bool useImplicitAspectRatio{false};
    // The Camera Node viewed through, and the private Camera that does it.
    vsr::scene::LayerNodeRef viewThrough;
    vsr::scene::CameraAppRef viewThroughCamera;
  } m_camera;

  struct ViewportState
  {
    bool active{false};
    vsr::math::int2 size{0, 0};
    vsr::math::int2 renderSize{0, 0};
    vsr::math::int2 pendingSize{
        0, 0}; // size requested last frame (resize debounce)
    float resolutionScale{1.f};
  } m_viewport;

  RendererList m_renderers;

  bool m_showOrientationWidget{true};
  bool m_showAnimationSlider{true};

 private:
  int windowFlags() const override;
  int pushStyle() override;
  void applyViewMatrixToArcball(const float *viewMat);
  // Take a Camera Node another window asked a viewport to look through.
  void camera_takeViewThroughRequest();
  // Follow the viewed-through node; false once view-through has ended.
  bool camera_updateViewThrough();
  // The eye, a point ahead and the up vector of the view this viewport shows.
  void camera_eyeAtUp(vsr::math::float3 &eye,
      vsr::math::float3 &at,
      vsr::math::float3 &up) const;

  vsr::rendering::ImagePipeline m_pipeline;

  struct InputState
  {
    vsr::math::float2 previousMouse{-1.f, -1.f};
    bool mouseRotating{false};
    bool manipulating{false};
    float speedScale{1.f};
  } m_input;

  struct GizmoState
  {
    bool active{true};
    ImGuizmo::OPERATION operation{ImGuizmo::OPERATION::TRANSLATE};
    ImGuizmo::MODE mode{ImGuizmo::MODE::WORLD};
  } m_gizmo;
};

} // namespace vsr::ui::imgui

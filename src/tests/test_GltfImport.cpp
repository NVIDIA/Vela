// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

// glTF cameras become Camera Nodes, glTF animations TransformBindings, and a
// viewport's view camera can look through a Camera Node.

// vsr_animation
#include "vsr/animation/AnimationManager.hpp"
// vsr_core
#include "vsr/core/DataTree.hpp"
// vsr_io
#include "vsr/io/archives/SceneArchive.hpp"
#include "vsr/io/importers.hpp"
// vsr_rendering
#include "vsr/rendering/view/ViewThroughCamera.hpp"
// vsr_scene
#include "vsr/scene/Scene.hpp"
#include "vsr/scene/algorithms/cameraNode.hpp"
// catch
#include "catch.hpp"
// std
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace vsr::scene;
using vsr::math::float3;

namespace {

namespace fs = std::filesystem;

constexpr float S = 0.70710678f; // sin(45 deg) = cos(45 deg)

// The binary buffer the glTF below points into, all little-endian floats:
//   [0]  translation key times  0, 1, 2
//   [12] translations           (0,0,0) (1,0,0) (2,0,0)
//   [48] rotation key times     0, 1
//   [56] rotations              identity, 90 degrees about +Y
std::vector<float> bufferFloats()
{
  return {0.f,
      1.f,
      2.f,
      0.f,
      0.f,
      0.f,
      1.f,
      0.f,
      0.f,
      2.f,
      0.f,
      0.f,
      0.f,
      1.f,
      0.f,
      0.f,
      0.f,
      1.f,
      0.f,
      S,
      0.f,
      S};
}

// node 0 "rig":      translation (10,0,0), 90 degrees about +Y, child 1
// node 1 "eye":      translation (0,2,0), perspective camera 0
// node 2 "top":      translation (0,0,5), orthographic camera 1
// node 3 "dolly":    perspective camera 0 again; its translation animates
//                    LINEAR over 0..2 s, its rotation STEP over 0..1 s
const char *GLTF = R"({
  "asset": {"version": "2.0"},
  "scene": 0,
  "scenes": [{"nodes": [0, 2, 3]}],
  "nodes": [
    {"name": "rig", "translation": [10, 0, 0],
     "rotation": [0, 0.70710678, 0, 0.70710678], "children": [1]},
    {"name": "eye", "translation": [0, 2, 0], "camera": 0},
    {"name": "top", "translation": [0, 0, 5], "camera": 1},
    {"name": "dolly", "camera": 0}
  ],
  "cameras": [
    {"name": "lens", "type": "perspective",
     "perspective": {"yfov": 0.5, "aspectRatio": 1.5, "znear": 0.1,
                     "zfar": 100}},
    {"name": "plan", "type": "orthographic",
     "orthographic": {"xmag": 4, "ymag": 2, "znear": 0, "zfar": 50}}
  ],
  "animations": [{
    "name": "move",
    "channels": [
      {"sampler": 0, "target": {"node": 3, "path": "translation"}},
      {"sampler": 1, "target": {"node": 3, "path": "rotation"}}
    ],
    "samplers": [
      {"input": 0, "output": 1, "interpolation": "LINEAR"},
      {"input": 2, "output": 3, "interpolation": "STEP"}
    ]
  }],
  "buffers": [{"uri": "camera_nodes.bin", "byteLength": 88}],
  "bufferViews": [{"buffer": 0, "byteLength": 88}],
  "accessors": [
    {"bufferView": 0, "byteOffset": 0, "componentType": 5126, "count": 3,
     "type": "SCALAR", "min": [0], "max": [2]},
    {"bufferView": 0, "byteOffset": 12, "componentType": 5126, "count": 3,
     "type": "VEC3"},
    {"bufferView": 0, "byteOffset": 48, "componentType": 5126, "count": 2,
     "type": "SCALAR", "min": [0], "max": [1]},
    {"bufferView": 0, "byteOffset": 56, "componentType": 5126, "count": 2,
     "type": "VEC4"}
  ]
})";

struct ImportedFile
{
  Scene scene;
  vsr::animation::AnimationManager animMgr{&scene};

  ImportedFile()
  {
    const auto dir = fs::temp_directory_path() / "vsr_test_gltf_camera_nodes";
    fs::create_directories(dir);
    const auto gltf = dir / "camera_nodes.gltf";
    std::ofstream(gltf) << GLTF;
    const auto floats = bufferFloats();
    std::ofstream(dir / "camera_nodes.bin", std::ios::binary)
        .write(reinterpret_cast<const char *>(floats.data()),
            floats.size() * sizeof(float));
    vsr::io::import_GLTF(scene, animMgr, gltf.string().c_str());
    fs::remove_all(dir);
  }

  // The Camera Node whose parent transform node has this name.
  LayerNodeRef cameraNodeUnder(const char *parentName)
  {
    for (auto n : findCameraNodes(*scene.defaultLayer())) {
      if ((*n->parent())->name() == parentName)
        return n;
    }
    return {};
  }
};

void requireNear(const float3 &a, const float3 &b)
{
  INFO("(" << a.x << ", " << a.y << ", " << a.z << ") vs (" << b.x << ", "
           << b.y << ", " << b.z << ")");
  REQUIRE(a.x == Approx(b.x).margin(1e-4));
  REQUIRE(a.y == Approx(b.y).margin(1e-4));
  REQUIRE(a.z == Approx(b.z).margin(1e-4));
}

} // namespace

TEST_CASE("glTF cameras import as shared Camera objects", "[GltfImport]")
{
  ImportedFile f;

  auto eye = f.cameraNodeUnder("eye");
  auto top = f.cameraNodeUnder("top");
  auto dolly = f.cameraNodeUnder("dolly");
  REQUIRE(eye);
  REQUIRE(top);
  REQUIRE(dolly);

  auto *lens = cameraOf(eye);
  REQUIRE(lens->subtype() == tokens::camera::perspective);
  REQUIRE(lens->name() == "lens");
  REQUIRE(*lens->parameterValueAs<float>("fovy") == Approx(0.5f));
  REQUIRE(*lens->parameterValueAs<float>("aspect") == Approx(1.5f));
  REQUIRE(*lens->parameterValueAs<float>("near") == Approx(0.1f));
  REQUIRE(*lens->parameterValueAs<float>("far") == Approx(100.f));
  // The Camera keeps the glTF camera frame; its node places it.
  requireNear(*lens->parameterValueAs<float3>("position"), float3(0.f));
  requireNear(
      *lens->parameterValueAs<float3>("direction"), float3(0.f, 0.f, -1.f));

  // glTF instancing: both nodes referencing camera 0 share one Camera.
  REQUIRE(cameraOf(dolly) == lens);
  REQUIRE(lens->useCount(Object::UseKind::LAYER) == 2);

  auto *plan = cameraOf(top);
  REQUIRE(plan->subtype() == tokens::camera::orthographic);
  REQUIRE(*plan->parameterValueAs<float>("height") == Approx(4.f));
  REQUIRE(*plan->parameterValueAs<float>("aspect") == Approx(2.f));
}

TEST_CASE(
    "a Camera Node's frame follows the transforms above it", "[GltfImport]")
{
  ImportedFile f;

  auto eye = f.cameraNodeUnder("eye");
  auto frame = resolveCameraFrame(eye);
  REQUIRE(frame);
  // rig: translate (10,0,0), rotate +90 about Y; eye: translate (0,2,0).
  requireNear(frame->position, float3(10.f, 2.f, 0.f));
  requireNear(frame->direction, float3(-1.f, 0.f, 0.f));
  requireNear(frame->up, float3(0.f, 1.f, 0.f));

  auto top = f.cameraNodeUnder("top");
  requireNear(resolveCameraFrame(top)->position, float3(0.f, 0.f, 5.f));

  SECTION("a disabled ancestor leaves no frame")
  {
    (*eye->parent()->parent())->setEnabled(false);
    REQUIRE_FALSE(resolveCameraFrame(eye));
  }
}

TEST_CASE(
    "glTF animations drive Camera Nodes through their parents", "[GltfImport]")
{
  ImportedFile f;

  auto &animations = f.animMgr.animations();
  REQUIRE(animations.size() == 1);
  REQUIRE(animations[0].name() == "move");
  REQUIRE(animations[0].transformBindings().size() == 1);
  // Key times 0, 1, 2 and 0, 1 merge, plus a key just before 1 that holds
  // the STEP rotation.
  REQUIRE(animations[0].transformBindings()[0].sampleCount() == 4);

  auto dolly = f.cameraNodeUnder("dolly");
  // Times are normalized over the file's 2 s.
  auto frameAt = [&](float seconds) {
    f.animMgr.setAnimationTime(seconds / 2.f);
    auto frame = resolveCameraFrame(dolly);
    REQUIRE(frame);
    return *frame;
  };

  auto start = frameAt(0.f);
  requireNear(start.position, float3(0.f));
  requireNear(start.direction, float3(0.f, 0.f, -1.f));

  // Translation interpolates linearly; the STEP rotation still holds.
  auto beforeStep = frameAt(0.9f);
  requireNear(beforeStep.position, float3(0.9f, 0.f, 0.f));
  requireNear(beforeStep.direction, float3(0.f, 0.f, -1.f));

  auto afterStep = frameAt(1.5f);
  requireNear(afterStep.position, float3(1.5f, 0.f, 0.f));
  requireNear(afterStep.direction, float3(-1.f, 0.f, 0.f));

  auto end = frameAt(2.f);
  requireNear(end.position, float3(2.f, 0.f, 0.f));
  requireNear(end.direction, float3(-1.f, 0.f, 0.f));
}

TEST_CASE("a view camera looks through a Camera Node without changing it",
    "[GltfImport]")
{
  ImportedFile f;
  auto eye = f.cameraNodeUnder("eye");
  auto view = f.scene.createObject<Camera>(tokens::camera::perspective);

  using vsr::rendering::ViewThroughSync;
  REQUIRE(vsr::rendering::syncViewCameraFromNode(*view, eye)
      == ViewThroughSync::UPDATED);
  REQUIRE(*view->parameterValueAs<float>("fovy") == Approx(0.5f));
  REQUIRE(*view->parameterValueAs<float>("aspect") == Approx(1.5f));
  requireNear(
      *view->parameterValueAs<float3>("position"), float3(10.f, 2.f, 0.f));
  requireNear(
      *view->parameterValueAs<float3>("direction"), float3(-1.f, 0.f, 0.f));
  // The node's own Camera stays in its local frame.
  requireNear(
      *cameraOf(eye)->parameterValueAs<float3>("position"), float3(0.f));

  SECTION("syncing again changes nothing")
  {
    const auto version = view->lastParameterChange();
    vsr::rendering::syncViewCameraFromNode(*view, eye);
    REQUIRE(view->lastParameterChange() == version);
  }

  SECTION("an animated node moves the view camera")
  {
    auto dolly = f.cameraNodeUnder("dolly");
    f.animMgr.setAnimationTime(0.75f);
    vsr::rendering::syncViewCameraFromNode(*view, dolly);
    requireNear(
        *view->parameterValueAs<float3>("position"), float3(1.5f, 0.f, 0.f));
  }

  SECTION("its view comes from its own parameters")
  {
    const auto cameraView = vsr::rendering::makeCameraViewFromParameters(*view);
    REQUIRE(cameraView);
    REQUIRE(cameraView->kind == vsr::rendering::CameraView::Kind::PERSPECTIVE);
    requireNear(cameraView->eye, float3(10.f, 2.f, 0.f));
    requireNear(cameraView->dir, float3(-1.f, 0.f, 0.f));
    REQUIRE(cameraView->fovy == Approx(0.5f));
    REQUIRE(cameraView->aspect == Approx(1.5f));
  }

  SECTION("a view camera with another subtype keeps its projection")
  {
    auto ortho = f.scene.createObject<Camera>(tokens::camera::orthographic);
    ortho->setParameter("height", 3.f);
    ortho->setParameter("focusDistance", 7.f);

    REQUIRE(vsr::rendering::syncViewCameraFromNode(*ortho, eye)
        == ViewThroughSync::UPDATED);
    requireNear(
        *ortho->parameterValueAs<float3>("position"), float3(10.f, 2.f, 0.f));
    REQUIRE(*ortho->parameterValueAs<float>("aspect") == Approx(1.5f));
    REQUIRE(*ortho->parameterValueAs<float>("far") == Approx(100.f));
    REQUIRE(*ortho->parameterValueAs<float>("height") == 3.f);
    REQUIRE(ortho->parameter("fovy") == nullptr);
    // The focus stays: the node's Camera doesn't set one.
    REQUIRE(*ortho->parameterValueAs<float>("focusDistance") == 7.f);

    const auto version = ortho->lastParameterChange();
    vsr::rendering::syncViewCameraFromNode(*ortho, eye);
    REQUIRE(ortho->lastParameterChange() == version);

    cameraOf(eye)->setParameter("focusDistance", 5.f);
    vsr::rendering::syncViewCameraFromNode(*ortho, eye);
    REQUIRE(*ortho->parameterValueAs<float>("focusDistance") == 5.f);
  }

  SECTION("a missing node is reported")
  {
    REQUIRE(vsr::rendering::syncViewCameraFromNode(*view, LayerNodeRef{})
        == ViewThroughSync::NO_CAMERA);
  }
}

TEST_CASE("Scene Archives keep Camera Nodes", "[GltfImport]")
{
  ImportedFile f;
  vsr::core::DataTree tree;
  REQUIRE(vsr::io::serialize_SceneArchive(f.scene, tree.root()));

  Scene restored;
  REQUIRE(vsr::io::deserialize_SceneArchive(restored, tree.root()));
  const auto nodes = findCameraNodes(*restored.defaultLayer());
  REQUIRE(nodes.size() == 3);
  auto eye = std::find_if(nodes.begin(), nodes.end(), [](LayerNodeRef n) {
    return (*n->parent())->name() == "eye";
  });
  REQUIRE(eye != nodes.end());
  REQUIRE(cameraOf(*eye)->name() == "lens");
  requireNear(resolveCameraFrame(*eye)->position, float3(10.f, 2.f, 0.f));
}

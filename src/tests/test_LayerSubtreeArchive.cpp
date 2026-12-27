// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

// vsr_core
#include "vsr/core/DataTree.hpp"
// vsr_io
#include "vsr/io/archives/LayerSubtreeArchive.hpp"
// vsr_scene
#include "vsr/scene/Scene.hpp"
#include "vsr/scene/algorithms/cameraNode.hpp"
// catch
#include "catch.hpp"
// std
#include <cstdio>
#include <filesystem>

SCENARIO("Layer Subtree Archives require a destination and add atomically",
    "[LayerSubtreeArchive]")
{
  vsr::scene::Scene source;
  auto geometry = source.createObject<vsr::scene::Geometry>("sphere");
  auto material = source.createObject<vsr::scene::Material>("matte");
  auto surface = source.createSurface("surface", geometry, material);
  auto subtree =
      source.insertChildNode(source.defaultLayer()->root(), "subtree");
  source.insertChildObjectNode(subtree, surface, "instance");

  vsr::core::DataTree tree;
  REQUIRE(vsr::io::serialize_LayerSubtreeArchive(subtree, tree.root()));
  REQUIRE(tree.root().child("animations") == nullptr);
  // The camera pool is only written when it holds a Camera, so archives
  // without Camera Nodes stay as older readers know them.
  REQUIRE(tree.root()["objectDB"].child("camera") == nullptr);

  vsr::scene::Scene target;
  const auto surfacesBefore = target.numberOfObjects(ANARI_SURFACE);
  REQUIRE_FALSE(vsr::io::deserialize_LayerSubtreeArchive({}, tree.root()));
  REQUIRE(target.numberOfObjects(ANARI_SURFACE) == surfacesBefore);

  auto restored = vsr::io::deserialize_LayerSubtreeArchive(
      target.defaultLayer()->root(), tree.root());
  REQUIRE(restored);
  REQUIRE((*restored)->name() == "subtree");
  REQUIRE(target.numberOfObjects(ANARI_SURFACE) == surfacesBefore + 1);

  vsr::core::DataTree invalidTree;
  invalidTree.root() = tree.root();
  invalidTree.root()["subtree"]["value"] =
      vsr::core::Any(ANARI_SURFACE, size_t(99));
  const auto objectsBeforeFailure = target.numberOfObjects(ANARI_SURFACE);
  REQUIRE_FALSE(vsr::io::deserialize_LayerSubtreeArchive(
      target.defaultLayer()->root(), invalidTree.root()));
  REQUIRE(target.numberOfObjects(ANARI_SURFACE) == objectsBeforeFailure);

  const auto filename =
      (std::filesystem::temp_directory_path() / "vsr_layer_subtree_archive.vsr")
          .string();
  REQUIRE(vsr::io::save_LayerSubtreeArchive(subtree, filename.c_str()));
  vsr::scene::Scene fileTarget;
  REQUIRE(vsr::io::load_LayerSubtreeArchive(
      fileTarget.defaultLayer()->root(), filename.c_str()));
  std::remove(filename.c_str());

  vsr::core::DataTree legacyTree;
  legacyTree.root() = tree.root();
  legacyTree.root().remove("__vsr_metadata");
  vsr::scene::Scene legacyTarget;
  REQUIRE(vsr::io::deserialize_LayerSubtreeArchive(
      legacyTarget.defaultLayer()->root(), legacyTree.root()));
}

SCENARIO("Layer Subtree Archives keep Camera Nodes and their placement",
    "[LayerSubtreeArchive]")
{
  vsr::scene::Scene source;
  auto camera = source.createObject<vsr::scene::Camera>(
      vsr::scene::tokens::camera::perspective);
  camera->setName("lens");
  camera->setParameter("fovy", 0.5f);
  auto rig = source.insertChildTransformNode(source.defaultLayer()->root(),
      vsr::math::translation_matrix(vsr::math::float3(1.f, 2.f, 3.f)),
      "rig");
  source.insertChildObjectNode(rig, camera, "lens");

  vsr::core::DataTree tree;
  REQUIRE(vsr::io::serialize_LayerSubtreeArchive(rig, tree.root()));

  vsr::scene::Scene target;
  auto restored = vsr::io::deserialize_LayerSubtreeArchive(
      target.defaultLayer()->root(), tree.root());
  REQUIRE(restored);

  const auto nodes = vsr::scene::findCameraNodes(*target.defaultLayer());
  REQUIRE(nodes.size() == 1);
  auto *restoredCamera = vsr::scene::cameraOf(nodes[0]);
  REQUIRE(restoredCamera->name() == "lens");
  REQUIRE(*restoredCamera->parameterValueAs<float>("fovy") == Approx(0.5f));
  REQUIRE(restoredCamera->useCount(vsr::scene::Object::UseKind::LAYER) == 1);

  const auto frame = vsr::scene::resolveCameraFrame(nodes[0]);
  REQUIRE(frame);
  REQUIRE(frame->position.x == Approx(1.f));
  REQUIRE(frame->position.y == Approx(2.f));
  REQUIRE(frame->position.z == Approx(3.f));
}

SCENARIO("Layer Subtree Archives hold any number of Camera Nodes",
    "[LayerSubtreeArchive]")
{
  constexpr int COUNT = 1000;
  vsr::scene::Scene source;
  auto rig = source.insertChildNode(source.defaultLayer()->root(), "rig");
  for (int i = 0; i < COUNT; ++i) {
    auto camera = source.createObject<vsr::scene::Camera>(
        vsr::scene::tokens::camera::perspective);
    auto placement = source.insertChildTransformNode(rig,
        vsr::math::translation_matrix(vsr::math::float3(float(i), 0.f, 0.f)));
    source.insertChildObjectNode(placement, camera);
  }

  vsr::core::DataTree tree;
  REQUIRE(vsr::io::serialize_LayerSubtreeArchive(rig, tree.root()));
  REQUIRE(tree.root()["objectDB"]["camera"].numChildren() == COUNT);

  vsr::scene::Scene target;
  REQUIRE(vsr::io::deserialize_LayerSubtreeArchive(
      target.defaultLayer()->root(), tree.root()));
  const auto nodes = vsr::scene::findCameraNodes(*target.defaultLayer());
  REQUIRE(nodes.size() == COUNT);
  REQUIRE(vsr::scene::resolveCameraFrame(nodes.back())->position.x
      == Approx(float(COUNT - 1)));
}

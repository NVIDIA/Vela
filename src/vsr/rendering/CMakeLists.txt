## SPDX-FileCopyrightText: Copyright (c) 2024-2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
## SPDX-License-Identifier: Apache-2.0

project(vsr_rendering)

project_add_library(STATIC)

project_sources(
PRIVATE
  index/RenderIndex.cpp
  index/RenderIndexFlatRegistry.cpp
  index/RenderIndexAllLayers.cpp
  pipeline/passes/AnariAxesRenderPass.cpp
  pipeline/passes/AnariSceneRenderPass.cpp
  pipeline/passes/AutoExposurePass.cpp
  pipeline/passes/BoxOutlineRenderPass.cpp
  pipeline/passes/CopyFromColorBufferPass.cpp
  pipeline/passes/CopyToSDLTexturePass.cpp
  pipeline/passes/ExternalFrameSource.cpp
  pipeline/passes/MultiDeviceSceneRenderPass.cpp
  pipeline/passes/OutlineRenderPass.cpp
  pipeline/passes/PrimitiveOutlineRenderPass.cpp
  pipeline/passes/OutputTransformPass.cpp
  pipeline/passes/ImagePass.cpp
  pipeline/passes/ToneMapPass.cpp
  pipeline/passes/VisualizeAOVPass.cpp
  overlay/WorldBoundsOverlay.cpp
  pick/PickRequest.cpp
  pipeline/ImagePipeline.cpp
  pipeline/saveImage.cpp
  view/CameraView.cpp
  view/Manipulator.cpp
  view/ManipulatorToAnari.cpp
  view/ManipulatorToVSR.cpp
  view/ViewThroughCamera.cpp
)

project_include_directories(
PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/../..>
)

project_link_libraries(
PUBLIC
  vsr_scene vsr_algorithms
PRIVATE
  $<BUILD_INTERFACE:vela_ext_stb_image>
)

if (VSR_USE_CUDA)
  find_package(thrust REQUIRED HINTS ${CUDAToolkit_LIBRARY_DIR}/cmake)
  project_link_libraries(PRIVATE CUDA::cudart Thrust::Thrust)
  set_source_files_properties(
    pipeline/passes/AnariAxesRenderPass.cpp
    pipeline/passes/AnariSceneRenderPass.cpp
    pipeline/passes/AutoExposurePass.cpp
    pipeline/passes/BoxOutlineRenderPass.cpp
    pipeline/passes/ImagePass.cpp
    pipeline/passes/OutlineRenderPass.cpp
    pipeline/passes/PrimitiveOutlineRenderPass.cpp
    pipeline/passes/OutputTransformPass.cpp
    pipeline/passes/ToneMapPass.cpp
    pipeline/passes/VisualizeAOVPass.cpp
    PROPERTIES
      COMPILE_OPTIONS "--extended-lambda;--expt-relaxed-constexpr;-Xcudafe=--diag_suppress=20012;-Wno-deprecated-gpu-targets"
      LANGUAGE CUDA
  )
  project_compile_definitions(PRIVATE ENABLE_CUDA)
elseif(VSR_USE_TBB)
  find_package(TBB REQUIRED)
  project_link_libraries(PRIVATE TBB::tbb)
  project_compile_definitions(PRIVATE ENABLE_TBB)
endif()

if (VSR_USE_SDL3)
  if (NOT TARGET SDL3::SDL3)
    find_package(SDL3 REQUIRED)
  endif()
  project_link_libraries(PUBLIC SDL3::SDL3)
  project_compile_definitions(PUBLIC ENABLE_SDL)
endif()

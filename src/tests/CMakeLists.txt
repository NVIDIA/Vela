## SPDX-FileCopyrightText: Copyright (c) 2024-2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
## SPDX-License-Identifier: Apache-2.0

if (NOT BUILD_TESTING)
  return()
endif()

# Most suites skip at runtime when no ANARI device loads, but the offline
# render and render CLI suites assert on real pixels and cannot. They are
# registered only with VSR_TEST_WITH_HELIDE (see the top-level CMakeLists,
# which validates that helide exists), so a run's test list is a property of
# the build, not of the host.
project(vsrTests LANGUAGES CXX)
project_add_executable(
  test_App.cpp
  test_OfflineRender.cpp
  test_AnimationManager.cpp
  test_AnimationArchive.cpp
  test_AnimationManagerArchive.cpp
  test_ArchiveCompatibility.cpp
  test_CameraRendererArchive.cpp
  test_Algorithms.cpp
  test_AnariCaptureImport.cpp
  test_AutoExposure.cpp
  test_Any.cpp
  test_AnyArray.cpp
  test_Array.cpp
  test_ComponentSerialization.cpp
  test_DataPath.cpp
  test_DataTree.cpp
  test_Downsample.cpp
  test_FlatMap.cpp
  test_Forest.cpp
  test_GltfImport.cpp
  test_Geometry.cpp
  test_ImageImport.cpp
  test_ImagePipeline.cpp
  test_Importers.cpp
  test_LayerSubtreeArchive.cpp
  test_Manipulator.cpp
  test_NormalMapImport.cpp
  test_ObjectPool.cpp
  test_Material.cpp
  test_Math.cpp
  test_MiniSceneExport.cpp
  test_MiniSceneImport.cpp
  test_Object.cpp
  test_ObjectArchive.cpp
  test_ObjectUsePtr.cpp
  test_Parameter.cpp
  test_PickRequest.cpp
  test_Procedural.cpp
  test_RenderIndex.cpp
  test_Scene.cpp
  test_SceneArchive.cpp
  test_Token.cpp
  test_UserConfig.cpp
  test_WorldBoundsOverlay.cpp
  test_UsdExport.cpp
  test_UsdImport.cpp
  test_UsdImport_animation.cpp
  test_UsdImport_geometry.cpp
  test_UsdImport_instancing.cpp
  test_UsdImport_lights.cpp
  test_UsdImport_materials.cpp
  test_UsdImport_materials_portable.cpp
  test_UsdImport_subsets.cpp
  test_UsdImport_variants.cpp
  test_UsdImport_volumes.cpp
)
if (TARGET vsr_scivis_studio_model)
  target_sources(${PROJECT_NAME} PRIVATE
    test_ProjectAssetTransaction.cpp
    test_SciVisStudio.cpp
    test_SciVisStudio_usdVariants.cpp
  )
endif()
if (TARGET vsr_network)
  target_sources(${PROJECT_NAME} PRIVATE test_NetworkChannel.cpp)
endif()
if (TARGET vsr_lua)
  target_sources(${PROJECT_NAME} PRIVATE test_LuaRenderer.cpp)
  target_link_libraries(${PROJECT_NAME} PRIVATE vsr_lua)
  if (VSR_TEST_WITH_HELIDE)
    add_test(NAME vsr::LuaRenderer COMMAND ${PROJECT_NAME} "[LuaRenderer]")
  endif()
endif()
if (TARGET vsr_scivis_studio_client_core)
  target_sources(${PROJECT_NAME} PRIVATE
    test_StudioClientConnection.cpp
    test_StudioClientProjectOps.cpp
  )
endif()
if (TARGET vsr_scivis_studio_server_core)
  target_sources(${PROJECT_NAME} PRIVATE
    test_StudioServer.cpp
    test_StudioServerPlayback.cpp
    test_StudioServerProjectOps.cpp
    test_StudioServerRenderShot.cpp
    test_StudioServerViewport.cpp
  )
endif()
if (TARGET vsr_scivis_studio_client_core AND TARGET vsr_scivis_studio_server_core)
  target_sources(${PROJECT_NAME} PRIVATE test_StudioRemoteE2E.cpp)
endif()
if (TARGET vsr_scivis_studio_test_client_core AND TARGET vsr_scivis_studio_server_core)
  target_sources(${PROJECT_NAME} PRIVATE
    test_StudioTestClientConnection.cpp
    test_StudioTestClientProjectOps.cpp
    test_StudioTestClientScript.cpp
    test_StudioTestClientServer.cpp
  )
endif()
if (TARGET vsr_scivis_studio_protocol)
  target_sources(${PROJECT_NAME} PRIVATE
    test_StudioProtocol.cpp
    test_StudioProtocol_FrameCodec.cpp
    test_StudioProtocol_Frames.cpp
    test_StudioProtocol_ProjectRequests.cpp
    test_StudioProtocol_Scene.cpp
    test_StudioProtocol_ShotRigRequests.cpp
    test_StudioProtocol_Tasks.cpp
    test_StudioProtocol_Viewport.cpp
  )
endif()
project_link_libraries(
PRIVATE
  vsr_algorithms
  vsr_animation
  vsr_app
  vsr_io
  vsr_rendering
  vsr_scene
  vela_ext_catch2
  vela_ext_stb_image
)
if (TARGET vsr_scivis_studio_model)
  target_link_libraries(${PROJECT_NAME} PRIVATE vsr_scivis_studio_model)
endif()
if (TARGET vela_ext_miniscene)
  target_link_libraries(${PROJECT_NAME} PRIVATE vela_ext_miniscene)
endif()
if (TARGET vsr_network)
  target_link_libraries(${PROJECT_NAME} PRIVATE vsr_network)
endif()
if (TARGET vsr_scivis_studio_protocol)
  target_link_libraries(${PROJECT_NAME} PRIVATE vsr_scivis_studio_protocol)
endif()
if (TARGET vsr_scivis_studio_client_core)
  target_link_libraries(${PROJECT_NAME} PRIVATE vsr_scivis_studio_client_core)
endif()
if (TARGET vsr_scivis_studio_server_core)
  target_link_libraries(${PROJECT_NAME} PRIVATE vsr_scivis_studio_server_core)
endif()
if (TARGET vsr_scivis_studio_test_client_core)
  target_link_libraries(${PROJECT_NAME} PRIVATE vsr_scivis_studio_test_client_core)
endif()

add_test(NAME vsr::AnimationManager COMMAND ${PROJECT_NAME} "[AnimationManager]")
add_test(NAME vsr::AutoExposure   COMMAND ${PROJECT_NAME} "[AutoExposure]" )
if (TARGET vsr_ui_imgui)
  target_link_libraries(${PROJECT_NAME} PRIVATE vsr_ui_imgui)
  target_compile_definitions(${PROJECT_NAME} PRIVATE VSR_TEST_UI)
  target_sources(${PROJECT_NAME} PRIVATE test_RendererList.cpp)
  add_test(NAME vsr::RendererList COMMAND ${PROJECT_NAME} "[RendererList]")
  if (VSR_TEST_WITH_HELIDE)
    add_test(NAME vsr::OfflineRenderUI
      COMMAND ${PROJECT_NAME} "[OfflineRenderUI]")
  endif()
endif()
if (TARGET vsrRender AND UNIX)
  target_sources(${PROJECT_NAME} PRIVATE test_RenderCLI.cpp)
  target_compile_definitions(${PROJECT_NAME} PRIVATE
    VSR_RENDER_EXECUTABLE="$<TARGET_FILE:vsrRender>")
  add_dependencies(${PROJECT_NAME} vsrRender)
  if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_library(vsr_test_render_exception SHARED RenderExceptionInjection.cpp)
    target_link_libraries(vsr_test_render_exception PRIVATE
      anari::anari ${CMAKE_DL_LIBS})
    target_compile_definitions(${PROJECT_NAME} PRIVATE
      VSR_RENDER_EXCEPTION_LIBRARY="$<TARGET_FILE:vsr_test_render_exception>")
    add_dependencies(${PROJECT_NAME} vsr_test_render_exception)
  endif()
  add_test(NAME vsr::RenderTools
    COMMAND ${CMAKE_COMMAND}
      -DBUILD_DIR=${CMAKE_BINARY_DIR}
      -DCONFIG=$<CONFIG>
      -DEXECUTABLE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/test_RenderTools.cmake)
  set_tests_properties(vsr::RenderTools PROPERTIES RUN_SERIAL TRUE TIMEOUT 60)
  if(VSR_USE_MPI AND MPIEXEC_EXECUTABLE)
    string(JOIN " " VSR_MPI_PREFLAGS ${MPIEXEC_PREFLAGS})
    string(JOIN " " VSR_MPI_POSTFLAGS ${MPIEXEC_POSTFLAGS})
    target_compile_definitions(${PROJECT_NAME} PRIVATE
      VSR_MPI_EXECUTABLE="${MPIEXEC_EXECUTABLE}"
      VSR_MPI_NUMPROC_FLAG="${MPIEXEC_NUMPROC_FLAG}"
      VSR_MPI_PREFLAGS="${VSR_MPI_PREFLAGS}"
      VSR_MPI_POSTFLAGS="${VSR_MPI_POSTFLAGS}")
  endif()
  if (VSR_TEST_WITH_HELIDE)
    add_test(NAME vsr::RenderCLI COMMAND ${PROJECT_NAME} "[RenderCLI]")
    set_tests_properties(vsr::RenderCLI PROPERTIES TIMEOUT 180)
    if(VSR_USE_MPI AND MPIEXEC_EXECUTABLE)
      # The serial suite starts hundreds of singleton MPI runtimes. Keep each
      # subprocess's 20s bound while allowing aggregate initialization
      # overhead.
      set_tests_properties(vsr::RenderCLI PROPERTIES TIMEOUT 600)
      add_test(NAME vsr::RenderMPI COMMAND ${PROJECT_NAME} "[RenderMPI]")
      set_tests_properties(vsr::RenderMPI PROPERTIES
        TIMEOUT 180 RUN_SERIAL TRUE)
    endif()
  endif()
endif()
if (VSR_TEST_WITH_HELIDE)
  add_test(NAME vsr::App COMMAND ${PROJECT_NAME} "[App]")
  add_test(NAME vsr::OfflineRender COMMAND ${PROJECT_NAME} "[OfflineRender]")
else()
  # The non-render App cases still run; the offline render ones need a device.
  add_test(NAME vsr::App COMMAND ${PROJECT_NAME} "[App]~[OfflineRender]")
endif()
add_test(NAME vsr::AnimationArchive COMMAND ${PROJECT_NAME} "[AnimationArchive]")
add_test(NAME vsr::AnimationManagerArchive
  COMMAND ${PROJECT_NAME} "[AnimationManagerArchive]")
add_test(NAME vsr::ArchiveCompatibility
  COMMAND ${PROJECT_NAME} "[ArchiveCompatibility]")
add_test(NAME vsr::CameraArchive COMMAND ${PROJECT_NAME} "[CameraArchive]")
add_test(NAME vsr::RendererArchive COMMAND ${PROJECT_NAME} "[RendererArchive]")
add_test(NAME vsr::Algorithms    COMMAND ${PROJECT_NAME} "[Algorithms]"   )
add_test(NAME vsr::Any           COMMAND ${PROJECT_NAME} "[Any]"          )
add_test(NAME vsr::AnyArray      COMMAND ${PROJECT_NAME} "[AnyArray]"     )
add_test(NAME vsr::Array         COMMAND ${PROJECT_NAME} "[Array]"        )
add_test(NAME vsr::ComponentSerialization
  COMMAND ${PROJECT_NAME} "[ComponentSerialization]")
add_test(NAME vsr::AnariCaptureImport
  COMMAND ${PROJECT_NAME} "[AnariCaptureImport]")
add_test(NAME vsr::DataPath      COMMAND ${PROJECT_NAME} "[DataPath]"     )
add_test(NAME vsr::DataTree      COMMAND ${PROJECT_NAME} "[DataTree]"     )
add_test(NAME vsr::FlatMap       COMMAND ${PROJECT_NAME} "[FlatMap]"      )
add_test(NAME vsr::Forest        COMMAND ${PROJECT_NAME} "[Forest]"       )
add_test(NAME vsr::GltfImport    COMMAND ${PROJECT_NAME} "[GltfImport]"   )
add_test(NAME vsr::Geometry      COMMAND ${PROJECT_NAME} "[Geometry]"     )
add_test(NAME vsr::ImageImport   COMMAND ${PROJECT_NAME} "[ImageImport]"  )
add_test(NAME vsr::ImagePipeline COMMAND ${PROJECT_NAME} "[ImagePipeline]")
add_test(NAME vsr::Importers     COMMAND ${PROJECT_NAME} "[Importers]"    )
add_test(NAME vsr::LayerSubtreeArchive
  COMMAND ${PROJECT_NAME} "[LayerSubtreeArchive]")
add_test(NAME vsr::Manipulator   COMMAND ${PROJECT_NAME} "[Manipulator]"  )
add_test(NAME vsr::ObjectPool    COMMAND ${PROJECT_NAME} "[ObjectPool]"   )
add_test(NAME vsr::Material      COMMAND ${PROJECT_NAME} "[Material]"     )
add_test(NAME vsr::Math          COMMAND ${PROJECT_NAME} "[Math]"         )
add_test(NAME vsr::MiniSceneExport
  COMMAND ${PROJECT_NAME} "[MiniSceneExport]")
add_test(NAME vsr::MiniSceneImport
  COMMAND ${PROJECT_NAME} "[MiniSceneImport]")
add_test(NAME vsr::Object        COMMAND ${PROJECT_NAME} "[Object]"       )
add_test(NAME vsr::ObjectArchive COMMAND ${PROJECT_NAME} "[ObjectArchive]")
add_test(NAME vsr::ObjectUsePtr  COMMAND ${PROJECT_NAME} "[ObjectUsePtr]" )
add_test(NAME vsr::Downsample    COMMAND ${PROJECT_NAME} "[Downsample]"   )
add_test(NAME vsr::PickRequest   COMMAND ${PROJECT_NAME} "[PickRequest]"  )
add_test(NAME vsr::Parameter     COMMAND ${PROJECT_NAME} "[Parameter]"    )
add_test(NAME vsr::RenderIndex   COMMAND ${PROJECT_NAME} "[RenderIndex]"  )
add_test(NAME vsr::Scene         COMMAND ${PROJECT_NAME} "[Scene]"        )
add_test(NAME vsr::SceneArchive  COMMAND ${PROJECT_NAME} "[SceneArchive]" )
add_test(NAME vsr::Token         COMMAND ${PROJECT_NAME} "[Token]"        )
add_test(NAME vsr::UserConfig    COMMAND ${PROJECT_NAME} "[UserConfig]"   )
add_test(NAME vsr::WorldBoundsOverlay
  COMMAND ${PROJECT_NAME} "[WorldBoundsOverlay]")
add_test(NAME vsr::UsdImport     COMMAND ${PROJECT_NAME} "[UsdImport]"    )
add_test(NAME vsr::UsdExport     COMMAND ${PROJECT_NAME} "[UsdExport]"    )
if (TARGET vsr_scivis_studio_model)
  add_test(NAME vsr::SciVisStudio COMMAND ${PROJECT_NAME} "[SciVisStudio]")
endif()
if (TARGET vsr_network)
  add_test(NAME vsr::Network COMMAND ${PROJECT_NAME} "[Network]")
endif()
if (TARGET vsr_scivis_studio_protocol)
  add_test(NAME vsr::StudioProtocol COMMAND ${PROJECT_NAME} "[StudioProtocol]")
endif()
if (TARGET vsr_scivis_studio_client_core)
  add_test(NAME vsr::StudioClient COMMAND ${PROJECT_NAME} "[StudioClient]")
endif()
if (TARGET vsr_scivis_studio_server_core)
  add_test(NAME vsr::StudioServer COMMAND ${PROJECT_NAME} "[StudioServer]")
endif()
if (TARGET vsr_scivis_studio_client_core AND TARGET vsr_scivis_studio_server_core)
  add_test(NAME vsr::StudioRemote COMMAND ${PROJECT_NAME} "[StudioRemote]")
endif()
if (TARGET vsr_scivis_studio_test_client_core AND TARGET vsr_scivis_studio_server_core)
  add_test(NAME vsr::StudioTestClient COMMAND ${PROJECT_NAME} "[StudioTestClient]")
endif()

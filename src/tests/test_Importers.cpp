// SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

// vsr_animation
#include "vsr/animation/AnimationManager.hpp"
// vsr_core
#include "vsr/core/VSRMath.hpp"
// vsr_io
#include "vsr/io/exporters.hpp"
#include "vsr/io/importers.hpp"
#include "vsr/io/importers/detail/importer_common.hpp"
// vsr_scene
#include "vsr/scene/Scene.hpp"
#include "vsr/scene/objects/Array.hpp"
// vsr_tests
#include "TestDirectories.h"
// catch
#include "catch.hpp"
// std
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <system_error>

SCENARIO("Splitting a path names its file and its directory", "[Importers]")
{
  // Callers concatenate the two back together to reach a file's sibling, so
  // whatever else the split does, it has to be reversible. On Windows that
  // rules out answering with the platform's own separator: these paths carry
  // '/', which Windows accepts, and handing back '/a/b\\volume.raw' would not
  // be the path that was passed in.
  auto rejoins = [](const char *path) {
    return vsr::io::pathOf(path) + vsr::io::fileOf(path) == path;
  };

  GIVEN("A path with a directory component")
  {
    THEN("The two halves rejoin into the original")
    {
      REQUIRE(vsr::io::fileOf("/a/b/volume.raw") == "volume.raw");
      REQUIRE(vsr::io::pathOf("/a/b/volume.raw") == "/a/b/");
      REQUIRE(rejoins("/a/b/volume.raw"));
      REQUIRE(vsr::io::fileOf("b/volume.raw") == "volume.raw");
      REQUIRE(vsr::io::pathOf("b/volume.raw") == "b/");
      REQUIRE(rejoins("b/volume.raw"));
    }
  }

  GIVEN("A path written with the separator the host prefers")
  {
    THEN("The two halves still rejoin")
    {
      REQUIRE(rejoins((std::filesystem::temp_directory_path() / "volume.raw")
              .string()
              .c_str()));
    }
  }

  GIVEN("A bare filename, as typed relative to the working directory")
  {
    THEN("It is the file, and there is no directory")
    {
      // Importers guard on fileOf() being non-empty before doing any work, so
      // answering "no file" here made every one of them a silent no-op.
      REQUIRE(vsr::io::fileOf("volume.raw") == "volume.raw");
      REQUIRE(vsr::io::pathOf("volume.raw").empty());
      REQUIRE(rejoins("volume.raw"));
    }
  }

  GIVEN("A path that names a directory rather than a file")
  {
    THEN("There is no file")
    {
      REQUIRE(vsr::io::fileOf("/a/b/").empty());
      REQUIRE(vsr::io::pathOf("/a/b/") == "/a/b/");
      REQUIRE(vsr::io::fileOf("").empty());
      REQUIRE(vsr::io::pathOf("").empty());
    }
  }

  GIVEN("A file directly under the root")
  {
    THEN("The directory is the root, and is not doubled")
    {
      REQUIRE(vsr::io::fileOf("/volume.raw") == "volume.raw");
      REQUIRE(vsr::io::pathOf("/volume.raw") == "/");
      REQUIRE(rejoins("/volume.raw"));
    }
  }
}

SCENARIO("A volume imports under a name relative to the working directory",
    "[Importers]")
{
  // The dimensions and voxel type come out of the filename, so an importer
  // needs the file half of the path whether or not a directory was given.
  const auto directory = std::filesystem::temp_directory_path();
  const char *name = "vsr_test_relative_2x2x2_uint8.raw";
  {
    std::ofstream file(directory / name, std::ios::binary);
    const unsigned char voxels[8] = {0, 32, 64, 96, 128, 160, 192, 255};
    file.write(reinterpret_cast<const char *>(voxels), sizeof(voxels));
  }

  vsr::scene::Scene scene;

  WHEN("The file is named without any directory")
  {
    const auto previous = std::filesystem::current_path();
    std::filesystem::current_path(directory);
    auto field = vsr::io::import_spatial_field(scene, name);
    std::filesystem::current_path(previous);

    THEN("It reads, and carries the name it was asked for")
    {
      REQUIRE(field);
      REQUIRE(field->name() == name);
    }
  }

  std::filesystem::remove(directory / name);
}

namespace {

template <typename T>
void requireSingleVoxelImport(vsr::scene::Scene &scene,
    const std::filesystem::path &file,
    T voxel,
    anari::DataType expectedType)
{
  std::ofstream(file, std::ios::binary)
      .write(reinterpret_cast<const char *>(&voxel), sizeof(voxel));

  auto field = vsr::io::import_spatial_field(scene, file.string().c_str());
  REQUIRE(field);
  const auto *data = field->parameterValueAsObject<vsr::scene::Array>("data");
  REQUIRE(data != nullptr);
  REQUIRE(data->elementType() == expectedType);
  REQUIRE(*data->dataAs<T>() == voxel);
}

} // namespace

SCENARIO("A RAW volume takes its voxel type from its name", "[Importers]")
{
  // Read as unsigned, an int16 -1 is 0xFFFF: the top of the range instead of
  // just below zero.
  ScopedFixtureDirectory scratch("vsr_importers_raw_");
  vsr::scene::Scene scene;

  GIVEN("A signed integer token")
  {
    THEN("The voxels are signed fixed point and keep their sign")
    {
      requireSingleVoxelImport<int8_t>(
          scene, scratch.path / "v_1x1x1_int8.raw", -1, ANARI_FIXED8);
      requireSingleVoxelImport<int16_t>(
          scene, scratch.path / "v_1x1x1_int16.raw", -1, ANARI_FIXED16);
    }
  }

  GIVEN("An unsigned integer token")
  {
    THEN("The voxels are unsigned fixed point")
    {
      requireSingleVoxelImport<uint8_t>(
          scene, scratch.path / "v_1x1x1_uint8.raw", 255, ANARI_UFIXED8);
      requireSingleVoxelImport<uint16_t>(
          scene, scratch.path / "v_1x1x1_uint16.raw", 65535, ANARI_UFIXED16);
    }
  }

  GIVEN("A float token")
  {
    THEN("The voxels are floats")
    {
      requireSingleVoxelImport<float>(
          scene, scratch.path / "v_1x1x1_float32.raw", -1.5f, ANARI_FLOAT32);
    }
  }
}

SCENARIO("An MHD volume of MET_SHORT voxels keeps their sign", "[Importers]")
{
  ScopedFixtureDirectory scratch("vsr_importers_mhd_");
  vsr::scene::Scene scene;

  const int16_t voxel = -1;
  std::ofstream(scratch.path / "v.raw", std::ios::binary)
      .write(reinterpret_cast<const char *>(&voxel), sizeof(voxel));
  std::ofstream(scratch.path / "v.mhd") << "DimSize = 1 1 1\n"
                                           "ElementType = MET_SHORT\n"
                                           "ElementDataFile = v.raw\n";

  auto field = vsr::io::import_spatial_field(
      scene, (scratch.path / "v.mhd").string().c_str());
  REQUIRE(field);
  const auto *data = field->parameterValueAsObject<vsr::scene::Array>("data");
  REQUIRE(data != nullptr);
  REQUIRE(data->elementType() == ANARI_FIXED16);
  REQUIRE(*data->dataAs<int16_t>() == voxel);
}

SCENARIO(
    "Volume transfer functions reject missing control points", "[Importers]")
{
  vsr::scene::Scene scene;
  auto volume = scene.createObject<vsr::scene::Volume>(
      vsr::scene::tokens::volume::transferFunction1D);
  vsr::core::TransferFunction transferFunction;

  WHEN("An empty transfer function is applied")
  {
    vsr::io::applyTransferFunction(scene, volume, transferFunction);

    THEN("The volume keeps its default scalar color")
    {
      REQUIRE(volume->parameterValueAsObject<vsr::scene::Array>("color")
          == nullptr);
    }
  }
}

SCENARIO(
    "Single volume file import uses a default transfer function", "[Importers]")
{
  const auto path =
      std::filesystem::temp_directory_path() / "vsr_test_1x1x1_uint8.raw";
  {
    std::ofstream file(path, std::ios::binary);
    const unsigned char voxel = 255;
    file.write(reinterpret_cast<const char *>(&voxel), sizeof(voxel));
  }

  vsr::scene::Scene scene;
  vsr::animation::AnimationManager animMgr(&scene);

  WHEN("A volume is imported through the single-file dispatcher")
  {
    vsr::io::import_file(
        scene, animMgr, {vsr::io::ImporterType::VOLUME, path.string()});

    THEN("The imported volume has a sampled color array")
    {
      REQUIRE(scene.numberOfObjects(ANARI_VOLUME) == 1);
      auto volume = scene.getObject<vsr::scene::Volume>(0);
      REQUIRE(volume);
      auto *color = volume->parameterValueAsObject<vsr::scene::Array>("color");
      REQUIRE(color != nullptr);
      REQUIRE(color->size() == 256);
    }
  }

  std::filesystem::remove(path);
}

SCENARIO("The spatial field dispatcher reads NanoVDB under both of its names",
    "[Importers]")
{
  // vsrVolumeToNanoVDB documents its output as '.vdb', so a NanoVDB grid
  // reaches VSR under that name as often as under '.nvdb', and both have to
  // find the same reader.
  const auto rawPath =
      std::filesystem::temp_directory_path() / "vsr_test_2x2x2_uint8.raw";
  {
    std::ofstream file(rawPath, std::ios::binary);
    const unsigned char voxels[8] = {0, 32, 64, 96, 128, 160, 192, 255};
    file.write(reinterpret_cast<const char *>(voxels), sizeof(voxels));
  }

  const auto vdbPath =
      std::filesystem::temp_directory_path() / "vsr_test_roundtrip.vdb";

  vsr::scene::Scene scene;

  GIVEN("A NanoVDB grid written out under a '.vdb' name")
  {
    auto source =
        vsr::io::import_spatial_field(scene, rawPath.string().c_str());
    REQUIRE(source);
    vsr::io::export_StructuredVolumeToNanoVDB(source.data(), vdbPath.string());
    REQUIRE(std::filesystem::exists(vdbPath));

    WHEN("The '.vdb' file is dispatched")
    {
      auto field =
          vsr::io::import_spatial_field(scene, vdbPath.string().c_str());

      THEN("The NanoVDB reader loads it")
      {
        REQUIRE(field);
        REQUIRE(field->subtype() == vsr::scene::tokens::spatial_field::nanovdb);
      }
    }
  }

  std::filesystem::remove(rawPath);
  std::filesystem::remove(vdbPath);
}

SCENARIO("The NanoVDB reader rejects a file it cannot be holding a grid",
    "[Importers]")
{
  // nanovdb::io::readGrid never returns on a file too short to hold a header,
  // so a stray '.vdb' -- an interrupted download, an empty placeholder, an
  // actual OpenVDB grid -- would hang whatever asked for it. If this scenario
  // ever times out rather than failing, that guard is gone.
  const auto path =
      std::filesystem::temp_directory_path() / "vsr_test_not_a_grid.vdb";

  auto writeBytes = [&](const void *bytes, size_t numBytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(static_cast<const char *>(bytes), numBytes);
  };

  vsr::scene::Scene scene;

  GIVEN("An empty file under a '.vdb' name")
  {
    writeBytes(nullptr, 0);

    THEN("No field arrives")
    {
      REQUIRE(!vsr::io::import_spatial_field(scene, path.string().c_str()));
    }
  }

  GIVEN("A file too short to hold a header")
  {
    const unsigned char bytes[4] = {'N', 'a', 'n', 'o'};
    writeBytes(bytes, sizeof(bytes));

    THEN("No field arrives")
    {
      REQUIRE(!vsr::io::import_spatial_field(scene, path.string().c_str()));
    }
  }

  GIVEN("An OpenVDB grid under a '.vdb' name")
  {
    // The magic OpenVDB writes, then nothing that follows it.
    const unsigned char bytes[8] = {0x20, 0x42, 0x44, 0x56, 0, 0, 0, 0};
    writeBytes(bytes, sizeof(bytes));

    THEN("No field arrives")
    {
      REQUIRE(!vsr::io::import_spatial_field(scene, path.string().c_str()));
    }
  }

  std::filesystem::remove(path);
}

namespace {

// A 1x1 uncompressed grey+alpha 8-bit TIFF. Two channels is the case where
// stb's rule -- an even channel count ends in alpha, an odd one is all colour
// -- diverges from "the first three channels are colour", so it is the only
// shape that catches alpha being gamma-corrected.
struct GreyAlphaTiffFixture
{
  explicit GreyAlphaTiffFixture(const char *name)
      : m_path(std::filesystem::temp_directory_path() / name)
  {
    const unsigned char tiff[] = {
        // clang-format off
        'I', 'I', 0x2a, 0x00, 0x08, 0x00, 0x00, 0x00, // header, IFD at 8
        0x0a, 0x00, // 10 IFD entries
        0x00, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x01, 0x00, 0, 0, // width = 1
        0x01, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x01, 0x00, 0, 0, // height = 1
        0x02, 0x01, 0x03, 0x00, 0x02, 0, 0, 0, 0x08, 0x00, 0x08, 0x00, // bits
        0x03, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x01, 0x00, 0, 0, // no compress
        0x06, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x01, 0x00, 0, 0, // black-is-0
        0x11, 0x01, 0x04, 0x00, 0x01, 0, 0, 0, 0x86, 0x00, 0, 0, // strip @ 134
        0x15, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x02, 0x00, 0, 0, // 2 samples
        0x16, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x01, 0x00, 0, 0, // 1 row/strip
        0x17, 0x01, 0x04, 0x00, 0x01, 0, 0, 0, 0x02, 0x00, 0, 0, // 2 bytes
        0x52, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x02, 0x00, 0, 0, // unassoc a
        0x00, 0x00, 0x00, 0x00, // no next IFD
        0x60, 0x40 // one grey + alpha texel
        // clang-format on
    };
    std::ofstream file(m_path, std::ios::binary);
    file.write(reinterpret_cast<const char *>(tiff), sizeof(tiff));
  }

  ~GreyAlphaTiffFixture()
  {
    std::error_code ec;
    std::filesystem::remove(m_path, ec);
  }

  std::string path() const
  {
    return m_path.string();
  }

 private:
  std::filesystem::path m_path;
};

// A 1x1 uncompressed RGB8 TIFF, little-endian, written by hand: stb has no
// TIFF decoder, so the fixture has to be a genuinely decodable file for the
// OpenImageIO branch to be exercised at all. Layout is header(8) + a 9-entry
// IFD(114) + the BitsPerSample triple(6) + one contiguous RGB texel(3).
struct TiffFixture
{
  explicit TiffFixture(const char *name)
      : m_path(std::filesystem::temp_directory_path() / name)
  {
    const unsigned char tiff[] = {
        // clang-format off
        'I', 'I', 0x2a, 0x00, 0x08, 0x00, 0x00, 0x00, // header, IFD at 8
        0x09, 0x00, // 9 IFD entries
        0x00, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x01, 0x00, 0, 0, // width = 1
        0x01, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x01, 0x00, 0, 0, // height = 1
        0x02, 0x01, 0x03, 0x00, 0x03, 0, 0, 0, 0x7a, 0x00, 0, 0, // bits @ 122
        0x03, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x01, 0x00, 0, 0, // no compress
        0x06, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x02, 0x00, 0, 0, // RGB
        0x11, 0x01, 0x04, 0x00, 0x01, 0, 0, 0, 0x80, 0x00, 0, 0, // strip @ 128
        0x15, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x03, 0x00, 0, 0, // 3 samples
        0x16, 0x01, 0x03, 0x00, 0x01, 0, 0, 0, 0x01, 0x00, 0, 0, // 1 row/strip
        0x17, 0x01, 0x04, 0x00, 0x01, 0, 0, 0, 0x03, 0x00, 0, 0, // 3 bytes
        0x00, 0x00, 0x00, 0x00, // no next IFD
        0x08, 0x00, 0x08, 0x00, 0x08, 0x00, // BitsPerSample = [8, 8, 8]
        0x60, 0x40, 0x20 // one RGB texel
        // clang-format on
    };
    std::ofstream file(m_path, std::ios::binary);
    file.write(reinterpret_cast<const char *>(tiff), sizeof(tiff));
  }

  ~TiffFixture()
  {
    std::error_code ec;
    std::filesystem::remove(m_path, ec);
  }

  std::string path() const
  {
    return m_path.string();
  }

 private:
  std::filesystem::path m_path;
};

} // namespace

SCENARIO("TIFF textures decode at the file's own bit depth", "[Importers]")
{
  GIVEN("A 1x1 RGB8 TIFF file")
  {
    TiffFixture tiff("vsr_test_1x1_rgb8.tif");

    vsr::scene::Scene scene;
    vsr::io::ImageCache cache(&scene);

    WHEN("It is imported as a linear texture")
    {
      auto sampler =
          vsr::io::importTexture(cache, tiff.path(), /*isLinear=*/true);

#if VSR_USE_OIIO
      THEN("The sampler carries the file's 8-bit texels untransformed")
      {
        REQUIRE(sampler);
        auto *image =
            sampler->parameterValueAsObject<vsr::scene::Array>("image");
        REQUIRE(image != nullptr);
        REQUIRE(image->elementType() == ANARI_UFIXED8_VEC3);
        REQUIRE(image->size() == 1);
        const auto *texels = static_cast<const std::uint8_t *>(image->data());
        REQUIRE(texels[0] == 0x60);
        REQUIRE(texels[1] == 0x40);
        REQUIRE(texels[2] == 0x20);
      }
#else
      THEN("No sampler is produced, because no decoder is available")
      {
        REQUIRE(!sampler);
      }
#endif
    }

#if VSR_USE_OIIO
    WHEN("It is imported as an sRGB texture")
    {
      auto sampler =
          vsr::io::importTexture(cache, tiff.path(), /*isLinear=*/false);

      THEN("The texels keep their bytes and an sRGB format, as stb's do")
      {
        REQUIRE(sampler);
        auto *image =
            sampler->parameterValueAsObject<vsr::scene::Array>("image");
        REQUIRE(image != nullptr);
        REQUIRE(image->elementType() == ANARI_UFIXED8_RGB_SRGB);
        const auto *texels = static_cast<const std::uint8_t *>(image->data());
        REQUIRE(texels[0] == 0x60);
        REQUIRE(texels[1] == 0x40);
        REQUIRE(texels[2] == 0x20);
      }
    }
#endif
  }

#if VSR_USE_OIIO
  GIVEN("A 1x1 grey+alpha TIFF file")
  {
    GreyAlphaTiffFixture tiff("vsr_test_1x1_greyalpha.tif");

    vsr::scene::Scene scene;
    vsr::io::ImageCache cache(&scene);

    WHEN("It is imported as an sRGB texture")
    {
      auto sampler =
          vsr::io::importTexture(cache, tiff.path(), /*isLinear=*/false);

      THEN("The format decodes only the grey channel, leaving alpha linear")
      {
        REQUIRE(sampler);
        auto *image =
            sampler->parameterValueAsObject<vsr::scene::Array>("image");
        REQUIRE(image != nullptr);
        REQUIRE(image->elementType() == ANARI_UFIXED8_RA_SRGB);
        const auto *texels = static_cast<const std::uint8_t *>(image->data());
        REQUIRE(texels[0] == 0x60);
        REQUIRE(texels[1] == 0x40);
      }
    }
  }
#endif
}

SCENARIO("Transfer-function volumes always carry a color Array", "[Importers]")
{
  vsr::scene::Scene scene;

  GIVEN("A freshly created transferFunction1D volume")
  {
    auto volume = scene.createObject<vsr::scene::Volume>(
        vsr::scene::tokens::volume::transferFunction1D);

    WHEN("Its color Array is ensured")
    {
      volume->ensureColorArray();

      THEN("Color holds a 256-sample RGBA Array")
      {
        auto *colorArray =
            volume->parameterValueAsObject<vsr::scene::Array>("color");
        REQUIRE(colorArray != nullptr);
        REQUIRE(colorArray->elementType() == ANARI_FLOAT32_VEC4);
        REQUIRE(colorArray->size() == 256);
      }

      THEN("Ensuring again binds the same Array")
      {
        auto *first =
            volume->parameterValueAsObject<vsr::scene::Array>("color");
        volume->ensureColorArray();
        REQUIRE(volume->parameterValueAsObject<vsr::scene::Array>("color")
            == first);
      }
    }
  }

  GIVEN("A volume of another subtype")
  {
    auto volume = scene.createObject<vsr::scene::Volume>(
        vsr::scene::tokens::volume::structuredRegular);

    WHEN("Its color Array is ensured")
    {
      volume->ensureColorArray();

      THEN("Nothing is bound")
      {
        REQUIRE(volume->parameterValueAsObject<vsr::scene::Array>("color")
            == nullptr);
      }
    }
  }

  GIVEN("A volume with a transfer function applied")
  {
    auto volume = scene.createObject<vsr::scene::Volume>(
        vsr::scene::tokens::volume::transferFunction1D);
    volume->ensureColorArray();
    auto *before = volume->parameterValueAsObject<vsr::scene::Array>("color");

    vsr::core::TransferFunction transferFunction =
        vsr::core::makeDefaultTransferFunction();

    WHEN("The transfer function is applied")
    {
      vsr::io::applyTransferFunction(scene, volume, transferFunction);

      THEN("The samples land in the Array the volume already owned")
      {
        REQUIRE(volume->parameterValueAsObject<vsr::scene::Array>("color")
            == before);
      }
    }
  }
}

SCENARIO(
    "A PDB file with hybrid-36 atom serials imports every atom", "[Importers]")
{
  // Writers that run out of columns spell the atom serial and the residue
  // number in hybrid-36 ("A0000" follows 99999, "A000" follows 9999).
  ScopedFixtureDirectory scratch("vsr_importers_pdb_");
  const auto path = scratch.path / "large.pdb";
  std::ofstream(path)
      << "HETATM99999  O   HOH W9999       1.000   2.000   3.000  1.00 20.00"
         "           O  \n"
         "HETATMA0000  O   HOH WA000       4.000   5.000   6.000  1.00 20.00"
         "           O  \n";

  vsr::scene::Scene scene;
  vsr::animation::AnimationManager animMgr(&scene);
  vsr::io::import_PDB(scene, animMgr, path.string().c_str());

  REQUIRE(scene.numberOfObjects(ANARI_SURFACE) == 1);
  REQUIRE(scene.numberOfObjects(ANARI_GEOMETRY) == 1);
  auto spheres = scene.getObject<vsr::scene::Geometry>(0);
  const auto *positions =
      spheres->parameterValueAsObject<vsr::scene::Array>("vertex.position");
  REQUIRE(positions != nullptr);
  REQUIRE(positions->size() == 2);
  REQUIRE(positions->dataAs<vsr::math::float3>()[1]
      == vsr::math::float3(4.f, 5.f, 6.f));
}

SCENARIO("glTF spot light cones become ANARI cones", "[Importers]")
{
  GIVEN("Spot lights with explicit and with default cone angles")
  {
    const ScopedFixtureDirectory scratch("vsr_gltf_spot_");
    const auto file = scratch.path / "spots.gltf";
    std::ofstream(file) << R"({
  "asset": {"version": "2.0"},
  "extensionsUsed": ["KHR_lights_punctual"],
  "extensions": {"KHR_lights_punctual": {"lights": [
    {"type": "spot", "spot": {"innerConeAngle": 0.2, "outerConeAngle": 0.5}},
    {"type": "spot", "spot": {}}
  ]}},
  "nodes": [
    {"extensions": {"KHR_lights_punctual": {"light": 0}}},
    {"extensions": {"KHR_lights_punctual": {"light": 1}}}
  ],
  "scenes": [{"nodes": [0, 1]}],
  "scene": 0
})";

    vsr::scene::Scene scene;
    vsr::animation::AnimationManager animMgr(&scene);
    vsr::io::import_GLTF(scene, animMgr, file.string().c_str());

    REQUIRE(scene.numberOfObjects(ANARI_LIGHT) == 2);
    auto angle = [&](size_t light, const char *name) {
      return *scene.getObject<vsr::scene::Light>(light)
                  ->parameterValueAs<float>(name);
    };

    THEN("The opening angle is the full angle, twice glTF's outer angle")
    {
      REQUIRE(angle(0, "openingAngle") == Approx(1.f));
      // full intensity up to openingAngle / 2 - falloffAngle, the inner angle
      REQUIRE(angle(0, "falloffAngle") == Approx(0.3f));
    }

    THEN("Missing angles use glTF's defaults, 0 and 45 degrees")
    {
      REQUIRE(angle(1, "openingAngle") == Approx(float(M_PI) / 2.f));
      REQUIRE(angle(1, "falloffAngle") == Approx(float(M_PI) / 4.f));
    }
  }
}

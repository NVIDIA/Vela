// SPDX-FileCopyrightText: Copyright (c) 2025-2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
// SPDX-License-Identifier: Apache-2.0

#include "vsr/animation/AnimationManager.hpp"
#include "vsr/core/Logging.hpp"
#include "vsr/io/importers.hpp"
#include "vsr/io/importers/detail/importer_common.hpp"

#include <anari/anari_cpp/ext/linalg.h>
#include <anari/frontend/anari_enums.h>

#include <tiny_gltf.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace std::string_literals;

namespace vsr::io {

using namespace vsr::core;
using namespace vsr::math;

template <typename T>
static T GetValueOrDefault(
    const tinygltf::Value &value, const T &defaultValue, const char *name)
{
  if (value.IsObject() && value.Has(name)) {
    auto subValue = value.Get(name);
    if constexpr (std::is_floating_point_v<T>) {
      if (subValue.IsNumber())
        return subValue.GetNumberAsDouble();
    } else if constexpr (std::is_integral_v<T>) {
      if (subValue.IsNumber())
        return subValue.GetNumberAsInt();
    } else if constexpr (std::is_same_v<T, float3>) {
      if (subValue.IsArray() && subValue.ArrayLen() >= 3)
        return float3(subValue.Get(0).GetNumberAsDouble(),
            subValue.Get(1).GetNumberAsDouble(),
            subValue.Get(2).GetNumberAsDouble());
    } else if constexpr (std::is_same_v<T, float4>) {
      if (subValue.IsArray() && subValue.ArrayLen() >= 4)
        return float4(subValue.Get(0).GetNumberAsDouble(),
            subValue.Get(1).GetNumberAsDouble(),
            subValue.Get(2).GetNumberAsDouble(),
            subValue.Get(3).GetNumberAsDouble());
    } else {
      // Note: If the type below fails to build for some types, specific
      // constexpr entries need to be added to handle those.
      static auto REF_VALUE = tinygltf::Value(T{});
      if (subValue.Type() == REF_VALUE.Type())
        return subValue.template Get<T>();
    }
  }

  return defaultValue;
}

template <typename T, typename... NAMES>
static T GetValueOrDefault(const tinygltf::Value &value,
    const T &defaultValue,
    const char *name,
    const NAMES &...names)
{
  static_assert(
      (std::is_same_v<std::remove_cv_t<std::decay_t<NAMES>>, char *> && ...),
      "All names must be C strings");
  if (value.IsObject() && value.Has(name)) {
    auto subValue = value.Get(name);
    return GetValueOrDefault<T>(
        subValue, defaultValue, std::forward<const NAMES &>(names)...);
  }

  return defaultValue;
}

static int supportedTexCoordSet(int texCoord, const char *samplerName = nullptr)
{
  if (texCoord >= 0 && texCoord < 4)
    return texCoord;

  if (samplerName && samplerName[0] != '\0') {
    logWarning(
        "[import_GLTF] texture '%s' uses unsupported TEXCOORD_%d; using TEXCOORD_0",
        samplerName,
        texCoord);
  } else {
    logWarning(
        "[import_GLTF] texture uses unsupported TEXCOORD_%d; using TEXCOORD_0",
        texCoord);
  }
  return 0;
}

static std::string attributeNameForTexCoord(int texCoord)
{
  return "attribute"s + std::to_string(texCoord);
}

// The ANARI element type that keeps a glTF image's own component type and
// channel count. tinygltf hands back decoded texels, so unlike the shared
// decode path nothing here expands to float or applies a gamma curve in
// software -- the *_SRGB formats let the device apply the true sRGB EOTF.
static anari::DataType gltfTexelType(
    const tinygltf::Image &image, bool isLinear)
{
  const int channels = image.component - 1;
  switch (image.pixel_type) {
  case TINYGLTF_COMPONENT_TYPE_BYTE:
    if (!isLinear)
      logWarning("[import_GLTF] signed byte textures not supported in sRGB");
    return ANARI_FIXED8 + channels;
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
    return isLinear ? ANARI_UFIXED8 + channels
                    : ANARI_UFIXED8_R_SRGB + channels;
  case TINYGLTF_COMPONENT_TYPE_SHORT:
    if (!isLinear)
      logWarning("[import_GLTF] signed short textures not supported in sRGB");
    return ANARI_FIXED16 + channels;
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
    if (!isLinear)
      logWarning("[import_GLTF] unsigned short textures not supported in sRGB");
    return ANARI_UFIXED16 + channels;
  case TINYGLTF_COMPONENT_TYPE_INT:
    if (!isLinear)
      logWarning("[import_GLTF] signed int textures not supported in sRGB");
    return ANARI_FIXED32 + channels;
  case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
    if (!isLinear)
      logWarning("[import_GLTF] unsigned int textures not supported in sRGB");
    return ANARI_UFIXED32 + channels;
  case TINYGLTF_COMPONENT_TYPE_FLOAT:
    if (!isLinear)
      logWarning("[import_GLTF] float textures not supported in sRGB");
    return ANARI_FLOAT32 + channels;
  case TINYGLTF_COMPONENT_TYPE_DOUBLE:
    if (!isLinear)
      logWarning("[import_GLTF] double textures not supported in sRGB");
    return ANARI_FLOAT64 + channels;
  default:
    logWarning("[import_GLTF] unsupported image component type texture: %d",
        image.pixel_type);
    return ANARI_UNKNOWN;
  }
}

static SamplerSettings gltfSamplerSettings(
    const tinygltf::Model &model, const tinygltf::Texture &texture)
{
  SamplerSettings settings;
  if (texture.sampler < 0 || texture.sampler >= model.samplers.size())
    return settings;

  const auto &gltfSampler = model.samplers[texture.sampler];

  auto wrapMode = [](int mode) -> const char * {
    switch (mode) {
    case TINYGLTF_TEXTURE_WRAP_CLAMP_TO_EDGE:
      return "clampToEdge";
    case TINYGLTF_TEXTURE_WRAP_MIRRORED_REPEAT:
      return "mirror";
    default:
      return "repeat";
    }
  };

  settings.wrapMode1 = wrapMode(gltfSampler.wrapS);
  settings.wrapMode2 = wrapMode(gltfSampler.wrapT);
  settings.filter =
      (gltfSampler.magFilter == TINYGLTF_TEXTURE_FILTER_NEAREST
          || gltfSampler.minFilter == TINYGLTF_TEXTURE_FILTER_NEAREST)
      ? "nearest"
      : "linear";
  return settings;
}

static SamplerRef importGLTFTexture(ImageCache &cache,
    const tinygltf::Model &model,
    int textureIndex,
    // Scopes the cache id to this glTF: image names are local to a file, so
    // two assets each naming an image "diffuse" are different images.
    const std::string &sourcePrefix,
    bool isLinear = false,
    const char *samplerName = nullptr,
    int texCoord = 0)
{
  if (textureIndex < 0 || textureIndex >= model.textures.size())
    return {};

  const auto &texture = model.textures[textureIndex];
  if (texture.source < 0 || texture.source >= model.images.size())
    return {};

  const auto &image = model.images[texture.source];
  const std::string imageId = image.name.empty()
      ? "texture_"s + std::to_string(texture.source)
      : image.name;

  if (image.image.empty()) {
    logWarning("[import_GLTF] empty image data for texture %d", textureIndex);
    return {};
  }

  const auto elementType = gltfTexelType(image, isLinear);
  if (elementType == ANARI_UNKNOWN)
    return {};

  const ImageSource source{
      sourcePrefix + imageId, isLinear ? ColorSpace::LINEAR : ColorSpace::SRGB};
  // tinygltf decodes through stb, which hands back the picture's first row
  // first whatever the container stored.
  auto decoded = cache.acquireDecoded(source,
      elementType,
      size_t(image.width),
      size_t(image.height),
      RowOrder::TOP_DOWN,
      image.image.data());
  if (!decoded)
    return {};

  auto settings = gltfSamplerSettings(model, texture);
  const auto inAttribute =
      attributeNameForTexCoord(supportedTexCoordSet(texCoord, samplerName));
  settings.inAttribute = inAttribute.c_str();

  const std::string displayName = samplerName && samplerName[0] != '\0'
      ? std::string(samplerName) + ":" + imageId
      : imageId;

  return makeImageSampler(cache, decoded, displayName, settings);
}

static std::vector<MaterialRef> importGLTFMaterials(
    Scene &scene, const tinygltf::Model &model, const std::string &filename)
{
  // This function supports the following glTF material extensions:
  // - KHR_materials_transmission: transmission factor and texture
  // - KHR_materials_ior: index of refraction
  // - KHR_materials_volume: thickness, attenuation distance and color
  // - KHR_materials_clearcoat: clearcoat factor, texture, roughness
  // - KHR_materials_specular: specular factor, texture, color
  // - KHR_materials_sheen: sheen color and roughness
  // - KHR_materials_iridescence: iridescence factor, IOR, thickness

  std::vector<MaterialRef> materials;
  ImageCache cache(&scene);
  const auto sourcePrefix = "gltf:"s + filename + ":";

  for (const auto &gltfMaterial : model.materials) {
    MaterialRef material;

    // Create PBR material by default
    material = scene.createObject<Material>(tokens::material::physicallyBased);

    // Base color
    const auto &pbr = gltfMaterial.pbrMetallicRoughness;
    float4 baseColorFactor(pbr.baseColorFactor[0],
        pbr.baseColorFactor[1],
        pbr.baseColorFactor[2],
        pbr.baseColorFactor[3]);

    if (auto sampler = importGLTFTexture(cache,
            model,
            pbr.baseColorTexture.index,
            sourcePrefix,
            false,
            "baseColor",
            pbr.baseColorTexture.texCoord)) {
      // Make this an opaque color. Opacity is handled below.
      sampler->setParameter("outTransform",
          mat4({baseColorFactor.x, 0, 0, 0},
              {0, baseColorFactor.y, 0, 0},
              {0, 0, baseColorFactor.z, 0},
              {0, 0, 0, 0}));
      sampler->setParameter("outOffset", float4(0, 0, 0, 1));
      material->setParameterObject("baseColor", *sampler);
    } else {
      material->setParameter("baseColor",
          float3(baseColorFactor[0], baseColorFactor[1], baseColorFactor[2]));
    }

    if (auto sampler = importGLTFTexture(cache,
            model,
            pbr.baseColorTexture.index,
            sourcePrefix,
            true,
            "opacity",
            pbr.baseColorTexture.texCoord)) {
      sampler->setParameter("outTransform",
          mat4({0, 0, 0, 0},
              {0, 0, 0, 0},
              {0, 0, 0, 0},
              {baseColorFactor.w, 0, 0, 1}));
      material->setParameterObject("opacity", *sampler);
    } else {
      material->setParameter("opacity", baseColorFactor.w);
    }

    // Metallic factor
    float metallicFactor = pbr.metallicFactor;
    if (auto sampler = importGLTFTexture(cache,
            model,
            pbr.metallicRoughnessTexture.index,
            sourcePrefix,
            true,
            "metallic",
            pbr.metallicRoughnessTexture.texCoord)) {
      // Metallic is in the blue channel for glTF
      sampler->setParameter("outTransform",
          mat4({0, 0, 0, 0},
              {0, 0, 0, 0},
              {metallicFactor, 0, 0, 0},
              {0, 0, 0, 1}));
      material->setParameterObject("metallic", *sampler);
    } else {
      material->setParameter("metallic", metallicFactor);
    }

    // Roughness factor
    float roughnessFactor = pbr.roughnessFactor;
    if (auto sampler = importGLTFTexture(cache,
            model,
            pbr.metallicRoughnessTexture.index,
            sourcePrefix,
            true,
            "roughness",
            pbr.metallicRoughnessTexture.texCoord)) {
      // Roughness is in the green channel for glTF
      sampler->setParameter("outTransform",
          mat4({0, 0, 0, 0},
              {roughnessFactor, 0, 0, 0},
              {0, 0, 0, 0},
              {0, 0, 0, 1}));
      material->setParameterObject("roughness", *sampler);
    } else {
      material->setParameter("roughness", roughnessFactor);
    }

    // Normal map
    if (auto sampler = importGLTFTexture(cache,
            model,
            gltfMaterial.normalTexture.index,
            sourcePrefix,
            true,
            "normal",
            gltfMaterial.normalTexture.texCoord)) {
      setOutputTransform(
          *sampler, normalMapDecode(float(gltfMaterial.normalTexture.scale)));
      material->setParameterObject("normal", *sampler);
    }

    // Occlusion map
    if (auto sampler = importGLTFTexture(cache,
            model,
            gltfMaterial.occlusionTexture.index,
            sourcePrefix,
            true,
            "occlusion",
            gltfMaterial.occlusionTexture.texCoord)) {
      material->setParameterObject("occlusion", *sampler);
    }

    // Emissive
    float3 emissiveFactor(gltfMaterial.emissiveFactor[0],
        gltfMaterial.emissiveFactor[1],
        gltfMaterial.emissiveFactor[2]);
    // KHR_materials_emissive_strength
    if (auto emissiveStrengthIt =
            gltfMaterial.extensions.find("KHR_materials_emissive_strength");
        emissiveStrengthIt != gltfMaterial.extensions.end()) {
      const auto &emissiveStrengthExt = emissiveStrengthIt->second;

      emissiveFactor *=
          GetValueOrDefault(emissiveStrengthExt, 1.0f, "emissiveStrength");
    }

    if (auto sampler = importGLTFTexture(cache,
            model,
            gltfMaterial.emissiveTexture.index,
            sourcePrefix,
            false,
            "emissive",
            gltfMaterial.emissiveTexture.texCoord)) {
      sampler->setParameter("outTransform",
          mat4({emissiveFactor.x, 0, 0, 0},
              {0, emissiveFactor.y, 0, 0},
              {0, 0, emissiveFactor.z, 0},
              {0, 0, 0, 1}));
      material->setParameterObject("emissive", *sampler);

    } else {
      material->setParameter("emissive", ANARI_FLOAT32_VEC3, &emissiveFactor);
    }

    // Alpha mode and alpha cutoff
    if (gltfMaterial.alphaMode == "OPAQUE") {
      material->setParameter("alphaMode", "opaque");
    } else if (gltfMaterial.alphaMode == "MASK") {
      material->setParameter("alphaMode", "mask");
    } else if (gltfMaterial.alphaMode == "BLEND") {
      material->setParameter("alphaMode", "blend");
    } else {
      logWarning("[import_GLTF] unknown alpha mode: %s",
          gltfMaterial.alphaMode.c_str());
    }
    material->setParameter("alphaCutoff", float(gltfMaterial.alphaCutoff));

    // KHR_materials_transmission extension
    if (auto transmissionIt =
            gltfMaterial.extensions.find("KHR_materials_transmission");
        transmissionIt != gltfMaterial.extensions.end()) {
      const auto &transmissionExt = transmissionIt->second;

      // Transmission factor
      float transmissionFactor =
          GetValueOrDefault(transmissionExt, 0.0f, "transmissionFactor");

      // Transmission texture
      auto transmissionTextureIndex = GetValueOrDefault(
          transmissionExt, -1, "transmissionTexture", "index");
      auto transmissionTexCoord = GetValueOrDefault(
          transmissionExt, 0, "transmissionTexture", "texCoord");
      if (auto sampler = importGLTFTexture(cache,
              model,
              transmissionTextureIndex,
              sourcePrefix,
              true,
              "transmission",
              transmissionTexCoord)) {
        sampler->setParameter("outTransform",
            mat4({transmissionFactor, 0, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 1}));
        material->setParameterObject("transmission", *sampler);
      } else {
        material->setParameter("transmission", transmissionFactor);
      }
    } else {
      // Default values
      material->setParameter("transmission", 0.0f);
    }

    // KHR_materials_ior extension
    if (auto iorIt = gltfMaterial.extensions.find("KHR_materials_ior");
        iorIt != gltfMaterial.extensions.end()) {
      const auto &iorExt = iorIt->second;
      float ior = GetValueOrDefault(iorExt, 1.5f, "ior");
      material->setParameter("ior", ior);
    } else {
      // Default values
      material->setParameter("ior", 1.5f);
    }

    // KHR_materials_volume extension
    if (auto volumeIt = gltfMaterial.extensions.find("KHR_materials_volume");
        volumeIt != gltfMaterial.extensions.end()) {
      const auto &volumeExt = volumeIt->second;

      // Thickness factor
      float thicknessFactor =
          GetValueOrDefault(volumeExt, 0.0f, "thicknessFactor");

      // Thickness texture
      auto thicknessTextureIndex =
          GetValueOrDefault(volumeExt, -1, "thicknessTexture", "index");
      auto thicknessTexCoord =
          GetValueOrDefault(volumeExt, 0, "thicknessTexture", "texCoord");
      if (auto sampler = importGLTFTexture(cache,
              model,
              thicknessTextureIndex,
              sourcePrefix,
              true,
              "thickness",
              thicknessTexCoord)) {
        sampler->setParameter("outTransform",
            mat4({0, thicknessFactor, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 1}));
        material->setParameterObject("thickness", *sampler);
      } else {
        material->setParameter("thickness", thicknessFactor);
      }

      // Attenuation distance
      float attenuationDistance =
          GetValueOrDefault(volumeExt, 0.0f, "attenuationDistance");
      material->setParameter("attenuationDistance", attenuationDistance);

      // Attenuation color
      float3 attenuationColor = GetValueOrDefault(
          volumeExt, float3(1.0f, 1.0f, 1.0f), "attenuationColor");
      material->setParameter("attenuationColor", attenuationColor);
    } else {
      // Default values
      material->setParameter("thickness", 0.0f);
      material->setParameter(
          "attenuationDistance", std::numeric_limits<float>::max());
      material->setParameter("attenuationColor", float3(1.0f, 1.0f, 1.0f));
    }

    // KHR_materials_clearcoat extension
    if (auto clearcoatIt =
            gltfMaterial.extensions.find("KHR_materials_clearcoat");
        clearcoatIt != gltfMaterial.extensions.end()) {
      const auto &clearcoatExt = clearcoatIt->second;

      // Clearcoat factor
      float clearcoatFactor =
          GetValueOrDefault(clearcoatExt, 0.0f, "clearcoatFactor");

      // Clearcoat texture
      auto clearcoatTextureIndex =
          GetValueOrDefault(clearcoatExt, -1, "clearcoatTexture", "index");
      auto clearcoatTexCoord =
          GetValueOrDefault(clearcoatExt, 0, "clearcoatTexture", "texCoord");
      if (auto sampler = importGLTFTexture(cache,
              model,
              clearcoatTextureIndex,
              sourcePrefix,
              true,
              "clearcoat",
              clearcoatTexCoord)) {
        sampler->setParameter("outTransform",
            mat4({clearcoatFactor, 0, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 1}));
        material->setParameterObject("clearcoat", *sampler);
      } else {
        material->setParameter("clearcoat", clearcoatFactor);
      }

      // Clearcoat roughness factor
      float clearcoatRoughnessFactor =
          GetValueOrDefault(clearcoatExt, 0.0f, "clearcoatRoughnessFactor");

      // Clearcoat roughness texture
      auto clearcoatRoughnessTextureIndex = GetValueOrDefault(
          clearcoatExt, -1, "clearcoatRoughnessTexture", "index");
      auto clearcoatRoughnessTexCoord = GetValueOrDefault(
          clearcoatExt, 0, "clearcoatRoughnessTexture", "texCoord");
      if (auto sampler = importGLTFTexture(cache,
              model,
              clearcoatRoughnessTextureIndex,
              sourcePrefix,
              true,
              "clearcoatRoughness",
              clearcoatRoughnessTexCoord)) {
        sampler->setParameter("outTransform",
            mat4({0, 0, 0, 0},
                {clearcoatRoughnessFactor, 0, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 1}));
        material->setParameterObject("clearcoatRoughness", *sampler);
      } else {
        material->setParameter("clearcoatRoughness", clearcoatRoughnessFactor);
      }

      // Clearcoat normal texture
      auto clearcoatNormalTextureIndex = GetValueOrDefault(
          clearcoatExt, -1, "clearcoatNormalTexture", "index");
      float clearcoatNormalScale = GetValueOrDefault(
          clearcoatExt, 1.0f, "clearcoatNormalTexture", "scale");
      auto clearcoatNormalTexCoord = GetValueOrDefault(
          clearcoatExt, 0, "clearcoatNormalTexture", "texCoord");
      if (auto sampler = importGLTFTexture(cache,
              model,
              clearcoatNormalTextureIndex,
              sourcePrefix,
              true,
              "clearcoatNormal",
              clearcoatNormalTexCoord)) {
        setOutputTransform(*sampler, normalMapDecode(clearcoatNormalScale));
        material->setParameterObject("clearcoatNormal", *sampler);
      }
    } else {
      // Default values
      material->setParameter("clearcoat", 0.0f);
      material->setParameter("clearcoatRoughness", 0.0f);
      material->removeParameter("clearcoatNormal");
    }

    // KHR_materials_specular extension
    if (auto specularIt =
            gltfMaterial.extensions.find("KHR_materials_specular");
        specularIt != gltfMaterial.extensions.end()) {
      const auto &specularExt = specularIt->second;

      float specularFactor =
          GetValueOrDefault(specularExt, 1.0f, "specularFactor");

      auto specularTextureIndex =
          GetValueOrDefault(specularExt, -1, "specularTexture", "index");
      auto specularTexCoord =
          GetValueOrDefault(specularExt, 0, "specularTexture", "texCoord");
      if (auto sampler = importGLTFTexture(cache,
              model,
              specularTextureIndex,
              sourcePrefix,
              true,
              "specular",
              specularTexCoord)) {
        sampler->setParameter("outTransform",
            mat4({0, 0, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 0},
                {specularFactor, 0, 0, 0}));

        material->setParameterObject("specular", *sampler);
      } else {
        material->setParameter("specular", specularFactor);
      }

      // Handle specular color (factor and texture)
      float3 specularColorFactor = GetValueOrDefault(
          specularExt, float3(1.0f, 1.0f, 1.0f), "specularColorFactor");

      auto specularColorTextureIndex =
          GetValueOrDefault(specularExt, -1, "specularColorTexture", "index");
      auto specularColorTexCoord =
          GetValueOrDefault(specularExt, 0, "specularColorTexture", "texCoord");
      if (auto sampler = importGLTFTexture(cache,
              model,
              specularColorTextureIndex,
              sourcePrefix,
              false,
              "specularColor",
              specularColorTexCoord)) {
        sampler->setParameter("outTransform",
            mat4({specularColorFactor.x, 0, 0, 0},
                {0, specularColorFactor.y, 0, 0},
                {0, 0, specularColorFactor.z, 0},
                {0, 0, 0, 1}));

        material->setParameterObject("specularColor", *sampler);
      } else {
        material->setParameter("specularColor", specularColorFactor);
      }
    } else {
      // Default values
      material->setParameter("specular", 1.0f);
      material->setParameter("specularColor", float3(1.0f, 1.0f, 1.0f));
    }

    // KHR_materials_sheen extension
    if (auto sheenIt = gltfMaterial.extensions.find("KHR_materials_sheen");
        sheenIt != gltfMaterial.extensions.end()) {
      const auto &sheenExt = sheenIt->second;

      // Sheen color factor
      float3 sheenColorFactor = GetValueOrDefault(
          sheenExt, float3(0.0f, 0.0f, 0.0f), "sheenColorFactor");

      // Sheen color texture
      auto sheenColorTextureIndex =
          GetValueOrDefault(sheenExt, -1, "sheenColorTexture", "index");
      auto sheenColorTexCoord =
          GetValueOrDefault(sheenExt, 0, "sheenColorTexture", "texCoord");
      if (auto sampler = importGLTFTexture(cache,
              model,
              sheenColorTextureIndex,
              sourcePrefix,
              false,
              "sheenColor",
              sheenColorTexCoord)) {
        sampler->setParameter("outTransform",
            mat4({sheenColorFactor.x, 0, 0, 0},
                {0, sheenColorFactor.y, 0, 0},
                {0, 0, sheenColorFactor.z, 0},
                {0, 0, 0, 1}));
        material->setParameterObject("sheenColor", *sampler);
      } else {
        material->setParameter("sheenColor", sheenColorFactor);
      }

      // Sheen roughness factor
      float sheenRoughnessFactor =
          GetValueOrDefault(sheenExt, 0.f, "sheenRoughnessFactor");

      // Sheen roughness texture
      auto sheenRoughnessTextureIndex =
          GetValueOrDefault(sheenExt, -1, "sheenRoughnessTexture", "index");
      auto sheenRoughnessTexCoord =
          GetValueOrDefault(sheenExt, 0, "sheenRoughnessTexture", "texCoord");
      if (auto sampler = importGLTFTexture(cache,
              model,
              sheenRoughnessTextureIndex,
              sourcePrefix,
              true,
              "sheenRoughness",
              sheenRoughnessTexCoord)) {
        sampler->setParameter("outTransform",
            mat4({0, 0, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 0},
                {sheenRoughnessFactor, 0, 0, 1}));
        material->setParameterObject("sheenRoughness", *sampler);
      } else {
        material->setParameter("sheenRoughness", sheenRoughnessFactor);
      }
    } else {
      // Default values
      material->setParameter("sheenColor", float3(0.0f, 0.0f, 0.0f));
      material->setParameter("sheenRoughness", 0.0f);
    }

    // KHR_materials_iridescence extension
    if (auto iridescenceIt =
            gltfMaterial.extensions.find("KHR_materials_iridescence");
        iridescenceIt != gltfMaterial.extensions.end()) {
      const auto &iridescenceExt = iridescenceIt->second;

      // Iridescence factor
      float iridescenceFactor =
          GetValueOrDefault(iridescenceExt, 0.0f, "iridescenceFactor");

      // Iridescence texture
      auto iridescenceTextureIndex =
          GetValueOrDefault(iridescenceExt, -1, "iridescenceTexture", "index");
      auto iridescenceTexCoord = GetValueOrDefault(
          iridescenceExt, 0, "iridescenceTexture", "texCoord");
      if (auto sampler = importGLTFTexture(cache,
              model,
              iridescenceTextureIndex,
              sourcePrefix,
              true,
              "iridescence",
              iridescenceTexCoord)) {
        sampler->setParameter("outTransform",
            mat4({iridescenceFactor, 0, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 1}));
        material->setParameterObject("iridescence", *sampler);
      } else {
        material->setParameter("iridescence", iridescenceFactor);
      }

      // Iridescence IOR
      float iridescenceIor =
          GetValueOrDefault(iridescenceExt, 1.3f, "iridescenceIor");
      material->setParameter("iridescenceIor", iridescenceIor);

      // Iridescence thickness minimum
      float iridescenceThicknessMinimum = GetValueOrDefault(
          iridescenceExt, 100.0f, "iridescenceThicknessMinimum");

      // Iridescence thickness maximum
      float iridescenceThicknessMaximum = GetValueOrDefault(
          iridescenceExt, 400.0f, "iridescenceThicknessMaximum");

      // Iridescence thickness texture
      auto iridescenceThicknessTextureIndex = GetValueOrDefault(
          iridescenceExt, -1, "iridescenceThicknessTexture", "index");
      auto iridescenceThicknessTexCoord = GetValueOrDefault(
          iridescenceExt, 0, "iridescenceThicknessTexture", "texCoord");
      if (auto sampler = importGLTFTexture(cache,
              model,
              iridescenceThicknessTextureIndex,
              sourcePrefix,
              true,
              "iridescenceThickness",
              iridescenceThicknessTexCoord)) {
        sampler->setParameter("outTransform",
            mat4({iridescenceThicknessMaximum - iridescenceThicknessMinimum,
                     0,
                     0,
                     0},
                {0, 0, 0, 0},
                {0, 0, 0, 0},
                {0, 0, 0, 1}));
        sampler->setParameter(
            "outOffset", float4(iridescenceThicknessMinimum, 0.0f, 0.0f, 0.0f));
        material->setParameterObject("iridescenceThickness", *sampler);
      } else {
        material->setParameter("iridescenceThickness",
            iridescenceThicknessMaximum - iridescenceThicknessMinimum);
      }
    } else {
      // Default values
      material->setParameter("iridescence", 0.0f);
      material->setParameter("iridescenceIor", 1.3f);
      material->setParameter("iridescenceThickness", 0.0f);
    }

    material->setName(gltfMaterial.name.c_str());
    materials.push_back(material);
  }

  return materials;
}

template <typename T>
static bool copyStridedData(
    const tinygltf::Model &model, int accessorIndex, T *outData)
{
  if (accessorIndex < 0 || accessorIndex >= model.accessors.size())
    return false;

  const auto &accessor = model.accessors[accessorIndex];

  // Refuse to copy when the accessor's element layout does not match the
  // template type.
  const size_t numComponents = tinygltf::GetNumComponentsInType(accessor.type);
  const size_t componentSize =
      tinygltf::GetComponentSizeInBytes(accessor.componentType);
  const size_t bytesPerElement = numComponents * componentSize;
  if (bytesPerElement != sizeof(T)) {
    logWarning(
        "[import_GLTF] accessor %d element size (%zu) does not match "
        "destination size (%zu); skipping copy",
        accessorIndex,
        bytesPerElement,
        sizeof(T));
    return false;
  }

  const auto &bufferView = model.bufferViews[accessor.bufferView];
  const auto &buffer = model.buffers[bufferView.buffer];

  const uint8_t *sourceData =
      buffer.data.data() + bufferView.byteOffset + accessor.byteOffset;

  if (bufferView.byteStride > 0) {
    for (size_t i = 0; i < accessor.count; ++i) {
      std::memcpy(reinterpret_cast<uint8_t *>(outData) + i * bytesPerElement,
          sourceData + i * bufferView.byteStride,
          bytesPerElement);
    }
  } else {
    std::memcpy(outData, sourceData, accessor.count * bytesPerElement);
  }
  return true;
}

template <typename T>
static std::vector<T> copyAccessorData(
    const tinygltf::Model &model, int accessorIndex)
{
  if (accessorIndex < 0 || accessorIndex >= model.accessors.size())
    return {};

  const auto &accessor = model.accessors[accessorIndex];
  std::vector<T> data(accessor.count);
  if (!copyStridedData(model, accessorIndex, data.data()))
    return {};
  return data;
}

template <typename INDEX_T>
static void copyIndexTriplets(
    const tinygltf::Model &model, int accessorIndex, uint3 *outIndices)
{
  auto indexData = copyAccessorData<INDEX_T>(model, accessorIndex);

  // Drive the loop from the actual returned size so a validation failure
  // (empty vector) doesn't OOB-index.
  for (size_t i = 0; i < indexData.size() / 3; ++i) {
    outIndices[i] =
        uint3(indexData[i * 3], indexData[i * 3 + 1], indexData[i * 3 + 2]);
  }
}

template <typename INDEX_T>
static void appendIndexTriplets(const tinygltf::Model &model,
    int accessorIndex,
    std::vector<uint3> &indices)
{
  auto indexData = copyAccessorData<INDEX_T>(model, accessorIndex);
  const size_t triplets = indexData.size() / 3;
  indices.reserve(indices.size() + triplets);

  for (size_t i = 0; i < triplets; ++i) {
    indices.push_back(
        uint3(indexData[i * 3], indexData[i * 3 + 1], indexData[i * 3 + 2]));
  }
}

static int tangentTexCoordSetForPrimitive(
    const tinygltf::Model &model, const tinygltf::Primitive &primitive)
{
  if (primitive.material < 0 || primitive.material >= model.materials.size())
    return 0;

  const auto &material = model.materials[primitive.material];
  if (material.normalTexture.index >= 0)
    return supportedTexCoordSet(material.normalTexture.texCoord, "normal");

  const auto clearcoatIt = material.extensions.find("KHR_materials_clearcoat");
  if (clearcoatIt == material.extensions.end())
    return 0;

  const auto &clearcoatExt = clearcoatIt->second;
  const auto clearcoatNormalTextureIndex =
      GetValueOrDefault(clearcoatExt, -1, "clearcoatNormalTexture", "index");
  if (clearcoatNormalTextureIndex < 0)
    return 0;

  const auto clearcoatNormalTexCoord =
      GetValueOrDefault(clearcoatExt, 0, "clearcoatNormalTexture", "texCoord");
  return supportedTexCoordSet(clearcoatNormalTexCoord, "clearcoatNormal");
}

static std::vector<SurfaceRef> importGLTFMeshes(Scene &scene,
    const tinygltf::Model &model,
    const std::vector<MaterialRef> &materials)
{
  std::vector<SurfaceRef> surfaces;

  for (const auto &mesh : model.meshes) {
    for (const auto &primitive : mesh.primitives) {
      auto skipPrimitive = [&]() { surfaces.push_back({}); };

      if (primitive.mode != TINYGLTF_MODE_TRIANGLES) {
        logWarning("[import_GLTF] only triangle primitives are supported");
        skipPrimitive();
        continue;
      }

      auto geometry = scene.createObject<Geometry>(tokens::geometry::triangle);

      // Position data
      auto posIt = primitive.attributes.find("POSITION");
      if (posIt == primitive.attributes.end()) {
        logWarning("[import_GLTF] primitive missing POSITION attribute");
        skipPrimitive();
        continue;
      }

      const auto &posAccessor = model.accessors[posIt->second];
      if (posAccessor.type != TINYGLTF_TYPE_VEC3
          || posAccessor.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT) {
        logWarning("[import_GLTF] unsupported position data format");
        skipPrimitive();
        continue;
      }

      auto vertexPositionArray =
          scene.createArray(ANARI_FLOAT32_VEC3, posAccessor.count);
      auto *posDataOut = vertexPositionArray->mapAs<float3>();
      copyStridedData(model, posIt->second, posDataOut);
      vertexPositionArray->unmap();
      geometry->setParameterObject("vertex.position", *vertexPositionArray);

      // Normal data
      auto normalIt = primitive.attributes.find("NORMAL");
      if (normalIt != primitive.attributes.end()) {
        const auto &normalAccessor = model.accessors[normalIt->second];
        if (normalAccessor.type == TINYGLTF_TYPE_VEC3
            && normalAccessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
          auto vertexNormalArray =
              scene.createArray(ANARI_FLOAT32_VEC3, normalAccessor.count);
          auto *normalDataOut = vertexNormalArray->mapAs<float3>();
          copyStridedData(model, normalIt->second, normalDataOut);
          vertexNormalArray->unmap();
          geometry->setParameterObject("vertex.normal", *vertexNormalArray);
        }
      }

      // Texture coordinate data
      for (int texCoordSet = 0; texCoordSet < 4; ++texCoordSet) {
        const std::string gltfAttributeName =
            "TEXCOORD_"s + std::to_string(texCoordSet);
        auto texCoordIt = primitive.attributes.find(gltfAttributeName);
        if (texCoordIt == primitive.attributes.end())
          continue;

        const auto &texCoordAccessor = model.accessors[texCoordIt->second];
        if (texCoordAccessor.type == TINYGLTF_TYPE_VEC2
            && texCoordAccessor.componentType
                == TINYGLTF_COMPONENT_TYPE_FLOAT) {
          auto vertexTexCoordArray =
              scene.createArray(ANARI_FLOAT32_VEC2, texCoordAccessor.count);
          auto *texCoordDataOut = vertexTexCoordArray->mapAs<float2>();
          copyStridedData(model, texCoordIt->second, texCoordDataOut);
          // glTF's `v` runs down the image, which is ANARI's convention too,
          // so it goes through as authored.
          vertexTexCoordArray->unmap();

          const std::string attributeName =
              "vertex."s + attributeNameForTexCoord(texCoordSet);
          geometry->setParameterObject(
              attributeName.c_str(), *vertexTexCoordArray);
        }
      }

      // Tangent data
      auto tangentIt = primitive.attributes.find("TANGENT");
      if (tangentIt != primitive.attributes.end()) {
        const auto &tangentAccessor = model.accessors[tangentIt->second];
        if (tangentAccessor.type == TINYGLTF_TYPE_VEC4
            && tangentAccessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
          auto vertexTangentArray =
              scene.createArray(ANARI_FLOAT32_VEC4, tangentAccessor.count);
          auto *tangentDataOut = vertexTangentArray->mapAs<float4>();
          copyStridedData(model, tangentIt->second, tangentDataOut);
          vertexTangentArray->unmap();
          geometry->setParameterObject("vertex.tangent", *vertexTangentArray);
        }
      }

      // Color data
      auto colorIt = primitive.attributes.find("COLOR_0");
      if (colorIt != primitive.attributes.end()) {
        const auto &colorAccessor = model.accessors[colorIt->second];
        if (colorAccessor.type == TINYGLTF_TYPE_VEC3
            || colorAccessor.type == TINYGLTF_TYPE_VEC4) {
          if (colorAccessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
            auto vertexColorArray = scene.createArray(
                colorAccessor.type == TINYGLTF_TYPE_VEC4 ? ANARI_FLOAT32_VEC4
                                                         : ANARI_FLOAT32_VEC3,
                colorAccessor.count);
            if (colorAccessor.type == TINYGLTF_TYPE_VEC4) {
              auto *colorDataOut = vertexColorArray->mapAs<float4>();
              copyStridedData(model, colorIt->second, colorDataOut);
            } else {
              auto *colorDataOut = vertexColorArray->mapAs<float3>();
              copyStridedData(model, colorIt->second, colorDataOut);
            }
            vertexColorArray->unmap();
            geometry->setParameterObject("vertex.color", *vertexColorArray);
          }
        }
      }

      // Index data
      if (primitive.indices >= 0) {
        const auto &indexAccessor = model.accessors[primitive.indices];

        if (indexAccessor.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE
            && indexAccessor.componentType
                != TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT
            && indexAccessor.componentType
                != TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
          logWarning("[import_GLTF] unsupported index data type");
          skipPrimitive();
          continue;
        }

        auto indexArray =
            scene.createArray(ANARI_UINT32_VEC3, indexAccessor.count / 3);
        auto *outIndices = indexArray->mapAs<uint3>();

        if (indexAccessor.componentType
            == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
          copyIndexTriplets<uint8_t>(model, primitive.indices, outIndices);
        else if (indexAccessor.componentType
            == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
          copyIndexTriplets<uint16_t>(model, primitive.indices, outIndices);
        else
          copyIndexTriplets<uint32_t>(model, primitive.indices, outIndices);

        indexArray->unmap();
        geometry->setParameterObject("primitive.index", *indexArray);
      }

      std::string geometryName = mesh.name + "_primitive_"
          + std::to_string(&primitive - &mesh.primitives[0]);
      geometry->setName(geometryName.c_str());

      // Calculate tangents if they weren't provided and we have the necessary
      // data
      if (tangentIt == primitive.attributes.end()) {
        // Check if we have all the required data for tangent calculation
        auto posIt = primitive.attributes.find("POSITION");
        auto normalIt = primitive.attributes.find("NORMAL");
        const int tangentTexCoordSet =
            tangentTexCoordSetForPrimitive(model, primitive);
        const std::string tangentTexCoordAttribute =
            "TEXCOORD_"s + std::to_string(tangentTexCoordSet);
        auto texCoordIt = primitive.attributes.find(tangentTexCoordAttribute);

        if (posIt != primitive.attributes.end()
            && texCoordIt != primitive.attributes.end()) {
          // Get the accessors
          const auto &posAccessor = model.accessors[posIt->second];
          const auto &texCoordAccessor = model.accessors[texCoordIt->second];
          const bool hasUsableNormals = normalIt != primitive.attributes.end()
              && model.accessors[normalIt->second].type == TINYGLTF_TYPE_VEC3
              && model.accessors[normalIt->second].componentType
                  == TINYGLTF_COMPONENT_TYPE_FLOAT;

          // Verify we have the right data types
          if (posAccessor.type == TINYGLTF_TYPE_VEC3
              && posAccessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT
              && texCoordAccessor.type == TINYGLTF_TYPE_VEC2
              && texCoordAccessor.componentType
                  == TINYGLTF_COMPONENT_TYPE_FLOAT) {
            // Get stride-aware attribute data for tangent reconstruction.
            auto positions = copyAccessorData<float3>(model, posIt->second);
            auto normals = hasUsableNormals
                ? copyAccessorData<float3>(model, normalIt->second)
                : std::vector<float3>{};
            auto texCoords =
                copyAccessorData<float2>(model, texCoordIt->second);

            // Get or generate indices
            std::vector<uint3> indices;
            if (primitive.indices >= 0) {
              // Indexed geometry
              const auto &indexAccessor = model.accessors[primitive.indices];
              if (indexAccessor.componentType
                  == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
                appendIndexTriplets<uint8_t>(model, primitive.indices, indices);
              } else if (indexAccessor.componentType
                  == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
                appendIndexTriplets<uint16_t>(
                    model, primitive.indices, indices);
              } else if (indexAccessor.componentType
                  == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
                appendIndexTriplets<uint32_t>(
                    model, primitive.indices, indices);
              }
            } else {
              // Non-indexed geometry (triangle soup) - generate sequential
              // indices. calcTangentsForTriangleMesh should be adapted to not
              // need that. Let's save that change for later.
              size_t numTriangles = posAccessor.count / 3;
              indices.reserve(numTriangles);
              for (size_t i = 0; i < numTriangles; ++i) {
                indices.push_back(uint3(i * 3, i * 3 + 1, i * 3 + 2));
              }
            }

            if (!indices.empty()) {
              // Create tangent array and compute tangents
              const bool outputFaceVaryingTangents = primitive.indices >= 0;
              const size_t tangentCount = outputFaceVaryingTangents
                  ? indices.size() * 3
                  : posAccessor.count;
              auto vertexTangentArray =
                  scene.createArray(ANARI_FLOAT32_VEC4, tangentCount);
              auto *tangents = vertexTangentArray->mapAs<float4>();

              bool success = calcTangentsForTriangleMesh(indices.data(),
                  positions.data(),
                  normals.empty() ? nullptr : normals.data(),
                  texCoords.data(),
                  tangents,
                  indices.size(),
                  posAccessor.count,
                  true,
                  outputFaceVaryingTangents);

              vertexTangentArray->unmap();

              if (success) {
                geometry->setParameterObject(outputFaceVaryingTangents
                        ? "faceVarying.tangent"
                        : "vertex.tangent",
                    *vertexTangentArray);
                logInfo(
                    "[import_GLTF] Computed tangents for geometry '%s' with %zu vertices and %zu triangles",
                    geometryName.c_str(),
                    posAccessor.count,
                    indices.size());
              } else {
                logWarning(
                    "[import_GLTF] Failed to compute tangents for geometry '%s'",
                    geometryName.c_str());
              }
            }
          } else {
            logDebug(
                "[import_GLTF] Skipping tangent computation for geometry '%s': incompatible data types",
                geometryName.c_str());
          }
        } else {
          logDebug(
              "[import_GLTF] Skipping tangent computation for geometry '%s': missing required attributes (position=%s, texcoord=%s)",
              geometryName.c_str(),
              (posIt != primitive.attributes.end()) ? "yes" : "no",
              (texCoordIt != primitive.attributes.end()) ? "yes" : "no");
        }
      }

      // Create surface with material
      MaterialRef material;
      if (primitive.material >= 0 && primitive.material < materials.size()) {
        material = materials[primitive.material];
      } else {
        material = scene.defaultMaterial();
      }

      auto surface =
          scene.createSurface(geometryName.c_str(), geometry, material);
      surfaces.push_back(surface);
    }
  }

  return surfaces;
}

static std::vector<LightRef> importGLTFLights(
    Scene &scene, const tinygltf::Model &model)
{
  std::vector<LightRef> lights;

  // Check for KHR_lights_punctual extension
  auto extensionIt = model.extensions.find("KHR_lights_punctual");
  if (extensionIt == model.extensions.end())
    return lights;

  const auto &lightExtension = extensionIt->second;
  if (!lightExtension.Has("lights"))
    return lights;

  const auto &lightsArray = lightExtension.Get("lights");
  if (!lightsArray.IsArray())
    return lights;

  for (size_t i = 0; i < lightsArray.ArrayLen(); ++i) {
    const auto &lightValue = lightsArray.Get(i);

    std::string type = lightValue.Get("type").Get<std::string>();

    LightRef light;

    if (type == "directional") {
      light = scene.createObject<Light>(tokens::light::directional);
      light->setParameter("direction", float3(0, 0, -1)); // Default direction
    } else if (type == "point") {
      light = scene.createObject<Light>(tokens::light::point);
    } else if (type == "spot") {
      light = scene.createObject<Light>(tokens::light::spot);
      light->setParameter("direction", float3(0, 0, -1)); // Default direction

      if (lightValue.Has("spot")) {
        const auto &spot = lightValue.Get("spot");
        if (spot.Has("outerConeAngle")) {
          double outerCone = spot.Get("outerConeAngle").GetNumberAsDouble();
          light->setParameter("openingAngle", float(outerCone));
        }
        if (spot.Has("innerConeAngle")) {
          double innerCone = spot.Get("innerConeAngle").GetNumberAsDouble();
          double outerCone = spot.Has("outerConeAngle")
              ? spot.Get("outerConeAngle").GetNumberAsDouble()
              : M_PI / 4.0;
          light->setParameter(
              "falloffAngle", float((outerCone - innerCone) / 2.0));
        }
      }
    }

    if (light) {
      // Set color
      if (lightValue.Has("color")) {
        const auto &color = lightValue.Get("color");
        float3 lightColor(color.Get(0).GetNumberAsDouble(),
            color.Get(1).GetNumberAsDouble(),
            color.Get(2).GetNumberAsDouble());
        light->setParameter("color", lightColor);
      } else {
        light->setParameter("color", float3(1, 1, 1));
      }

      // Set intensity
      if (lightValue.Has("intensity")) {
        double intensity = lightValue.Get("intensity").GetNumberAsDouble();
        light->setParameter("intensity", float(intensity));
      } else {
        light->setParameter("intensity", 1.0f);
      }

      // Set name
      if (lightValue.Has("name")) {
        std::string name = lightValue.Get("name").Get<std::string>();
        light->setName(name.c_str());
      }

      lights.push_back(light);
    }
  }

  return lights;
}

// Cameras //////////////////////////////////////////////////////////////////

// One Camera per glTF camera. Its position, direction and up keep their
// defaults -- the origin, -Z and +Y -- which is the glTF camera frame: the
// Camera Nodes that reference it are placed by the transform nodes above them.
static std::vector<CameraRef> importGLTFCameras(
    Scene &scene, const tinygltf::Model &model)
{
  std::vector<CameraRef> cameras;
  cameras.reserve(model.cameras.size());

  for (size_t i = 0; i < model.cameras.size(); ++i) {
    const auto &c = model.cameras[i];
    CameraRef camera;

    if (c.type == "perspective") {
      const auto &p = c.perspective;
      camera = scene.createObject<Camera>(tokens::camera::perspective);
      if (p.yfov > 0.0)
        camera->setParameter("fovy", float(p.yfov));
      if (p.aspectRatio > 0.0)
        camera->setParameter("aspect", float(p.aspectRatio));
      if (p.znear > 0.0)
        camera->setParameter("near", float(p.znear));
      // A zero zfar is glTF's infinite projection: keep the device's default.
      if (p.zfar > p.znear)
        camera->setParameter("far", float(p.zfar));
    } else if (c.type == "orthographic") {
      const auto &o = c.orthographic;
      camera = scene.createObject<Camera>(tokens::camera::orthographic);
      // xmag and ymag are half extents; ANARI's height is the full one.
      const double xmag = std::abs(o.xmag);
      const double ymag = std::abs(o.ymag);
      if (ymag > 0.0) {
        camera->setParameter("height", float(2.0 * ymag));
        if (xmag > 0.0)
          camera->setParameter("aspect", float(xmag / ymag));
      }
      if (o.znear >= 0.0)
        camera->setParameter("near", float(o.znear));
      if (o.zfar > o.znear)
        camera->setParameter("far", float(o.zfar));
    } else {
      logWarning("[import_GLTF] camera %zu has unknown type '%s', skipping",
          i,
          c.type.c_str());
      cameras.emplace_back();
      continue;
    }

    const std::string name =
        c.name.empty() ? "camera_" + std::to_string(i) : c.name;
    camera->setName(name.c_str());
    cameras.push_back(camera);
  }

  return cameras;
}

// Animation ////////////////////////////////////////////////////////////////

// glTF animations carry no frame rate; widen the animation clock at this one.
constexpr float GLTF_ANIMATION_FPS = 30.f;
// Keys inserted between two cubic spline keys, which TransformBinding then
// interpolates linearly.
constexpr int GLTF_CUBIC_SUBDIVISIONS = 8;

enum class GLTFPath
{
  TRANSLATION,
  ROTATION,
  SCALE,
};

enum class GLTFInterpolation
{
  STEP,
  LINEAR,
  CUBICSPLINE,
};

// One sampler driving one path of one node. 'values' holds 3 or 4 floats per
// element; for CUBICSPLINE each key has three elements: in-tangent, value,
// out-tangent.
struct GLTFTrack
{
  GLTFPath path{GLTFPath::TRANSLATION};
  GLTFInterpolation interpolation{GLTFInterpolation::LINEAR};
  std::vector<float> times;
  std::vector<float> values;
  int width{3};
};

// Read a float accessor of 'width' components per element; empty unless the
// accessor is a plain (non-sparse) float one of that width.
static std::vector<float> readFloatAccessor(
    const tinygltf::Model &model, int accessorIndex, int width)
{
  if (accessorIndex < 0 || accessorIndex >= int(model.accessors.size()))
    return {};
  const auto &accessor = model.accessors[accessorIndex];
  if (accessor.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT
      || tinygltf::GetNumComponentsInType(accessor.type) != width
      || accessor.bufferView < 0
      || accessor.bufferView >= int(model.bufferViews.size())
      || accessor.sparse.isSparse)
    return {};

  const auto &view = model.bufferViews[accessor.bufferView];
  if (view.buffer < 0 || view.buffer >= int(model.buffers.size()))
    return {};
  const auto &buffer = model.buffers[view.buffer];

  const size_t elementSize = sizeof(float) * width;
  const size_t stride = view.byteStride > 0 ? view.byteStride : elementSize;
  const size_t begin = view.byteOffset + accessor.byteOffset;
  if (accessor.count == 0
      || begin + (accessor.count - 1) * stride + elementSize
          > buffer.data.size())
    return {};

  std::vector<float> out(accessor.count * width);
  for (size_t i = 0; i < accessor.count; ++i) {
    std::memcpy(out.data() + i * width,
        buffer.data.data() + begin + i * stride,
        elementSize);
  }
  return out;
}

static float4 trackElement(const GLTFTrack &track, size_t element)
{
  const float *v = track.values.data() + element * track.width;
  return track.width == 4 ? float4(v[0], v[1], v[2], v[3])
                          : float4(v[0], v[1], v[2], 0.f);
}

// The track's value at time 't', held constant outside its keys.
static float4 sampleTrack(const GLTFTrack &track, float t)
{
  const bool cubic = track.interpolation == GLTFInterpolation::CUBICSPLINE;
  // The value element of key k.
  auto value = [&](size_t k) {
    return trackElement(track, cubic ? 3 * k + 1 : k);
  };

  const auto &times = track.times;
  const size_t n = times.size();
  if (t <= times.front())
    return value(0);
  if (t >= times.back())
    return value(n - 1);

  const size_t hi =
      size_t(std::upper_bound(times.begin(), times.end(), t) - times.begin());
  const size_t lo = hi - 1;
  const float dt = times[hi] - times[lo];
  const float s = dt > 0.f ? (t - times[lo]) / dt : 0.f;

  float4 result;
  switch (track.interpolation) {
  case GLTFInterpolation::STEP:
    return value(lo);
  case GLTFInterpolation::LINEAR:
    if (track.path == GLTFPath::ROTATION)
      return normalize(qslerp(value(lo), value(hi), s));
    return lerp(value(lo), value(hi), s);
  case GLTFInterpolation::CUBICSPLINE: {
    const float4 p0 = value(lo);
    const float4 m0 = trackElement(track, 3 * lo + 2) * dt; // out-tangent
    const float4 p1 = value(hi);
    const float4 m1 = trackElement(track, 3 * hi) * dt; // in-tangent
    const float s2 = s * s;
    const float s3 = s2 * s;
    result = (2.f * s3 - 3.f * s2 + 1.f) * p0 + (s3 - 2.f * s2 + s) * m0
        + (-2.f * s3 + 3.f * s2) * p1 + (s3 - s2) * m1;
    if (track.path == GLTFPath::ROTATION)
      result = normalize(result);
    return result;
  }
  }
  return value(lo);
}

// The rest translation, rotation and scale of a node, which unanimated paths
// keep. A node given as a matrix is decomposed; glTF forbids animating one.
static void restTRS(const tinygltf::Node &node,
    float3 &translation,
    float4 &rotation,
    float3 &scale)
{
  translation = float3(0.f);
  rotation = float4(0.f, 0.f, 0.f, 1.f);
  scale = float3(1.f);
  if (node.translation.size() == 3)
    translation =
        float3(node.translation[0], node.translation[1], node.translation[2]);
  if (node.rotation.size() == 4)
    rotation = float4(
        node.rotation[0], node.rotation[1], node.rotation[2], node.rotation[3]);
  if (node.scale.size() == 3)
    scale = float3(node.scale[0], node.scale[1], node.scale[2]);
}

// Every key time the binding needs for 'tracks' to play back as glTF says,
// given that TransformBinding interpolates linearly between its keys: the
// union of all key times, a key just before each step so it holds, and
// subdivisions of cubic spline intervals.
static std::vector<float> mergedKeyTimes(const std::vector<GLTFTrack> &tracks)
{
  std::vector<float> times;
  for (const auto &track : tracks) {
    const auto &k = track.times;
    for (size_t i = 0; i < k.size(); ++i) {
      times.push_back(k[i]);
      if (i == 0)
        continue;
      const float dt = k[i] - k[i - 1];
      if (track.interpolation == GLTFInterpolation::STEP && dt > 0.f)
        times.push_back(k[i] - std::min(1e-4f, 0.01f * dt));
      if (track.interpolation == GLTFInterpolation::CUBICSPLINE) {
        for (int j = 1; j < GLTF_CUBIC_SUBDIVISIONS; ++j)
          times.push_back(k[i - 1] + dt * float(j) / GLTF_CUBIC_SUBDIVISIONS);
      }
    }
  }
  std::sort(times.begin(), times.end());
  times.erase(std::unique(times.begin(), times.end()), times.end());
  return times;
}

static std::optional<GLTFTrack> readTrack(const tinygltf::Model &model,
    const tinygltf::Animation &animation,
    const tinygltf::AnimationChannel &channel)
{
  GLTFTrack track;
  if (channel.target_path == "translation") {
    track.path = GLTFPath::TRANSLATION;
    track.width = 3;
  } else if (channel.target_path == "rotation") {
    track.path = GLTFPath::ROTATION;
    track.width = 4;
  } else if (channel.target_path == "scale") {
    track.path = GLTFPath::SCALE;
    track.width = 3;
  } else {
    logWarning("[import_GLTF] animation '%s': '%s' channels are not supported",
        animation.name.c_str(),
        channel.target_path.c_str());
    return std::nullopt;
  }

  if (channel.sampler < 0 || channel.sampler >= int(animation.samplers.size()))
    return std::nullopt;
  const auto &sampler = animation.samplers[channel.sampler];
  if (sampler.interpolation == "STEP")
    track.interpolation = GLTFInterpolation::STEP;
  else if (sampler.interpolation == "CUBICSPLINE")
    track.interpolation = GLTFInterpolation::CUBICSPLINE;
  else
    track.interpolation = GLTFInterpolation::LINEAR;

  track.times = readFloatAccessor(model, sampler.input, 1);
  track.values = readFloatAccessor(model, sampler.output, track.width);
  const size_t perKey =
      track.interpolation == GLTFInterpolation::CUBICSPLINE ? 3 : 1;
  if (track.times.empty()
      || track.values.size() != track.times.size() * perKey * track.width
      || !std::is_sorted(track.times.begin(), track.times.end())) {
    logWarning(
        "[import_GLTF] animation '%s': skipping a %s channel whose sampler is"
        " not float keys and values of matching counts",
        animation.name.c_str(),
        channel.target_path.c_str());
    return std::nullopt;
  }
  return track;
}

// One Animation per glTF animation, with one TransformBinding per animated
// node. Times are normalized over [0, the file's last key], so clips keep
// their relative timing, and the clock is widened to hold them.
static void importGLTFAnimations(vsr::animation::AnimationManager &animMgr,
    const tinygltf::Model &model,
    const std::vector<LayerNodeRef> &nodeRefs,
    const std::string &fileName)
{
  struct NodeTracks
  {
    int node{-1};
    std::vector<GLTFTrack> tracks;
  };
  struct Clip
  {
    std::string name;
    std::vector<NodeTracks> nodes;
  };

  std::vector<Clip> clips;
  float end = 0.f;

  for (size_t a = 0; a < model.animations.size(); ++a) {
    const auto &animation = model.animations[a];
    Clip clip;
    clip.name = animation.name.empty()
        ? fileName + "_animation_" + std::to_string(a)
        : animation.name;

    for (const auto &channel : animation.channels) {
      const int node = channel.target_node;
      if (node < 0 || node >= int(nodeRefs.size()) || !nodeRefs[node])
        continue; // not in the imported scene
      auto track = readTrack(model, animation, channel);
      if (!track)
        continue;
      end = std::max(end, track->times.back());

      auto it = std::find_if(clip.nodes.begin(),
          clip.nodes.end(),
          [&](const NodeTracks &n) { return n.node == node; });
      if (it == clip.nodes.end()) {
        clip.nodes.push_back({node, {}});
        it = clip.nodes.end() - 1;
      }
      it->tracks.push_back(std::move(*track));
    }

    if (!clip.nodes.empty())
      clips.push_back(std::move(clip));
  }

  if (clips.empty())
    return;

  for (const auto &clip : clips) {
    auto &anim = animMgr.addAnimation(clip.name);
    for (const auto &nodeTracks : clip.nodes) {
      const auto times = mergedKeyTimes(nodeTracks.tracks);

      float3 restT;
      float4 restR;
      float3 restS;
      restTRS(model.nodes[nodeTracks.node], restT, restR, restS);

      std::vector<float> timeBase(times.size());
      std::vector<float4> rotation(times.size(), restR);
      std::vector<float3> translation(times.size(), restT);
      std::vector<float3> scale(times.size(), restS);

      for (size_t i = 0; i < times.size(); ++i) {
        timeBase[i] = end > 0.f ? times[i] / end : 0.f;
        for (const auto &track : nodeTracks.tracks) {
          const float4 v = sampleTrack(track, times[i]);
          switch (track.path) {
          case GLTFPath::TRANSLATION:
            translation[i] = float3(v.x, v.y, v.z);
            break;
          case GLTFPath::ROTATION:
            rotation[i] = v;
            break;
          case GLTFPath::SCALE:
            scale[i] = float3(v.x, v.y, v.z);
            break;
          }
        }
      }

      anim.addTransformBinding(nodeRefs[nodeTracks.node],
          timeBase.data(),
          rotation.data(),
          translation.data(),
          scale.data(),
          timeBase.size());
    }
  }

  const int frames = std::max(2, int(std::ceil(end * GLTF_ANIMATION_FPS)) + 1);
  if (!animMgr.widenClock(frames, GLTF_ANIMATION_FPS)) {
    logStatus(
        "[import_GLTF] animations want %i frames at %g fps but the animation"
        " clock is already %i frames at %g fps; keeping the longer and faster"
        " of the two",
        frames,
        double(GLTF_ANIMATION_FPS),
        animMgr.getAnimationTotalFrames(),
        double(animMgr.getAnimationFPS()));
  }
}

static void populateGLTFLayer(Scene &scene,
    LayerNodeRef parentNode,
    const tinygltf::Model &model,
    const std::vector<SurfaceRef> &surfaces,
    const std::vector<LightRef> &lights,
    const std::vector<CameraRef> &cameras,
    std::vector<LayerNodeRef> &nodeRefs,
    int nodeIndex)
{
  if (nodeIndex < 0 || nodeIndex >= model.nodes.size())
    return;

  const auto &node = model.nodes[nodeIndex];

  // Calculate transformation matrix
  mat4 transform = IDENTITY_MAT4;

  if (node.matrix.size() == 16) {
    // Matrix is provided directly
    transform = mat4(
        float4(node.matrix[0], node.matrix[1], node.matrix[2], node.matrix[3]),
        float4(node.matrix[4], node.matrix[5], node.matrix[6], node.matrix[7]),
        float4(
            node.matrix[8], node.matrix[9], node.matrix[10], node.matrix[11]),
        float4(node.matrix[12],
            node.matrix[13],
            node.matrix[14],
            node.matrix[15]));
  } else {
    // Compose from T * R * S
    mat4 translation = IDENTITY_MAT4;
    mat4 rotation = IDENTITY_MAT4;
    mat4 scale = IDENTITY_MAT4;

    if (node.translation.size() == 3) {
      translation = translation_matrix(float3(
          node.translation[0], node.translation[1], node.translation[2]));
    }

    if (node.rotation.size() == 4) {
      // Quaternion to matrix conversion
      rotation = rotation_matrix(float4(node.rotation[0],
          node.rotation[1],
          node.rotation[2],
          node.rotation[3]));
    }

    if (node.scale.size() == 3) {
      scale =
          scaling_matrix(float3(node.scale[0], node.scale[1], node.scale[2]));
    }

    transform = mul(translation, mul(rotation, scale));
  }

  // Create node in the hierarchy
  auto nodeRef =
      scene.insertChildTransformNode(parentNode, transform, node.name.c_str());
  if (!nodeRefs[nodeIndex])
    nodeRefs[nodeIndex] = nodeRef;

  // Add mesh if present
  if (node.mesh >= 0 && node.mesh < model.meshes.size()) {
    const auto &mesh = model.meshes[node.mesh];
    for (size_t i = 0; i < mesh.primitives.size(); ++i) {
      // Find corresponding surface (each primitive becomes a surface)
      size_t surfaceIndex = 0;
      for (size_t meshIdx = 0; meshIdx < node.mesh; ++meshIdx) {
        surfaceIndex += model.meshes[meshIdx].primitives.size();
      }
      surfaceIndex += i;

      if (surfaceIndex < surfaces.size() && surfaces[surfaceIndex]) {
        auto surface = surfaces[surfaceIndex];
        scene.insertChildObjectNode(nodeRef, surface, surface->name().c_str());
      }
    }
  }

  // Add light if present (KHR_lights_punctual extension)
  if (node.light >= 0 && node.light < lights.size()) {
    scene.insertChildObjectNode(
        nodeRef, lights[node.light], lights[node.light]->name().c_str());
  }

  // Add a Camera Node if present; glTF instancing shares one Camera.
  if (node.camera >= 0 && node.camera < int(cameras.size())
      && cameras[node.camera]) {
    scene.insertChildObjectNode(
        nodeRef, cameras[node.camera], cameras[node.camera]->name().c_str());
  }

  // Process children
  for (int childIndex : node.children) {
    populateGLTFLayer(
        scene, nodeRef, model, surfaces, lights, cameras, nodeRefs, childIndex);
  }
}

void import_GLTF(Scene &scene,
    vsr::animation::AnimationManager &animMgr,
    const char *filename,
    LayerNodeRef location)
{
  tinygltf::Model model;
  tinygltf::TinyGLTF loader;
  std::string err;
  std::string warn;

  bool success = false;
  std::string ext = extensionOf(filename);

  if (ext == ".gltf") {
    success = loader.LoadASCIIFromFile(&model, &err, &warn, filename);
  } else if (ext == ".glb") {
    success = loader.LoadBinaryFromFile(&model, &err, &warn, filename);
  } else {
    logError("[import_GLTF] unsupported file extension: %s", ext.c_str());
    return;
  }

  if (!warn.empty()) {
    logWarning("[import_GLTF] %s", warn.c_str());
  }

  if (!success) {
    logError("[import_GLTF] failed to load %s: %s", filename, err.c_str());
    return;
  }

  scene.beginLayerEditBatch();

  // Import materials
  auto materials = importGLTFMaterials(scene, model, filename);

  // Import meshes
  auto surfaces = importGLTFMeshes(scene, model, materials);

  // Import lights
  auto lights = importGLTFLights(scene, model);

  // Import cameras
  auto cameras = importGLTFCameras(scene, model);

  // Build scene hierarchy
  LayerNodeRef targetLocation =
      location ? location : scene.defaultLayer()->root();
  auto *layer = (*targetLocation)->layer();

  // Create a root node for the entire glTF file
  std::string fileName = fileOf(filename);
  // Remove extension to get just the basename
  size_t dotPos = fileName.find_last_of('.');
  if (dotPos != std::string::npos) {
    fileName = fileName.substr(0, dotPos);
  }

  // Create root transformation node
  auto rootNode = scene.insertChildTransformNode(
      targetLocation, IDENTITY_MAT4, fileName.c_str());

  // The transform node each glTF node became, for animation targets.
  std::vector<LayerNodeRef> nodeRefs(model.nodes.size());

  if (model.defaultScene >= 0 && model.defaultScene < model.scenes.size()) {
    const auto &gltfScene = model.scenes[model.defaultScene];
    for (int nodeIndex : gltfScene.nodes) {
      populateGLTFLayer(scene,
          rootNode,
          model,
          surfaces,
          lights,
          cameras,
          nodeRefs,
          nodeIndex);
    }
  } else if (!model.scenes.empty()) {
    // Use first scene if no default is specified
    const auto &gltfScene = model.scenes[0];
    for (int nodeIndex : gltfScene.nodes) {
      populateGLTFLayer(scene,
          rootNode,
          model,
          surfaces,
          lights,
          cameras,
          nodeRefs,
          nodeIndex);
    }
  } else {
    logWarning("[import_GLTF] no scenes found in glTF file");
  }

  importGLTFAnimations(animMgr, model, nodeRefs, fileName);

  scene.endLayerEditBatch();
}

} // namespace vsr::io

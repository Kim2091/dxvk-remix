/*
* Copyright (c) 2026, NVIDIA CORPORATION. All rights reserved.
*
* Permission is hereby granted, free of charge, to any person obtaining a
* copy of this software and associated documentation files (the "Software"),
* to deal in the Software without restriction, including without limitation
* the rights to use, copy, modify, merge, publish, distribute, sublicense,
* and/or sell copies of the Software, and to permit persons to whom the
* Software is furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included in
* all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/
// The history pass of a render origin shift (rtx_render_origin.h). It runs once on a shift frame, before the first
// pass that reads history (the particle simulation in SceneManager::prepareSceneData), and moves every resource that
// keeps a render-space position from the last frame: the previous primary world position, the ReSTIR GI reservoirs,
// the runtime particles, the dust and the raster particles. Last frame's light buffer moves on the CPU
// (LightManager::shiftOrigin), the world caches are keyed in cache space, and the froxel and volumetric history
// reproject through the camera history, which moves with the shift.

#include "rtx_context.h"
#include "rtx_dust_particles.h"
#include "rtx_particle_system.h"
#include "rtx_raster_particles.h"
#include "rtx_restir_gi_rayquery.h"
#include "rtx_scene_manager.h"
#include "dxvk_scoped_annotation.h"
#include "rtx_render/rtx_shader_manager.h"

#include "rtx/pass/origin_shift/origin_shift_history.h"
#include "rtx/pass/particles/raster_particles_common.h"

#include <rtx_shaders/origin_shift_history.h>
#include <rtx_shaders/origin_shift_history_particles.h>
#include <rtx_shaders/origin_shift_history_reservoirs.h>

namespace dxvk {
  namespace {
    class OriginShiftHistoryShader : public ManagedShader {
      SHADER_SOURCE(OriginShiftHistoryShader, VK_SHADER_STAGE_COMPUTE_BIT, origin_shift_history)

      PUSH_CONSTANTS(OriginShiftHistoryArgs)

      BEGIN_PARAMETER()
        RW_TEXTURE2D(ORIGIN_SHIFT_HISTORY_BINDING_POSITIONS)
      END_PARAMETER()
    };

    class OriginShiftHistoryReservoirsShader : public ManagedShader {
      SHADER_SOURCE(OriginShiftHistoryReservoirsShader, VK_SHADER_STAGE_COMPUTE_BIT, origin_shift_history_reservoirs)

      PUSH_CONSTANTS(OriginShiftHistoryArgs)

      BEGIN_PARAMETER()
        { ORIGIN_SHIFT_HISTORY_BINDING_POSITIONS, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT },
      END_PARAMETER()
    };

    class OriginShiftHistoryParticlesShader : public ManagedShader {
      SHADER_SOURCE(OriginShiftHistoryParticlesShader, VK_SHADER_STAGE_COMPUTE_BIT, origin_shift_history_particles)

      PUSH_CONSTANTS(OriginShiftHistoryArgs)

      BEGIN_PARAMETER()
        { ORIGIN_SHIFT_HISTORY_BINDING_POSITIONS, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_IMAGE_VIEW_TYPE_MAX_ENUM, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT },
      END_PARAMETER()
    };

    PREWARM_SHADER_PIPELINE(OriginShiftHistoryShader);
    PREWARM_SHADER_PIPELINE(OriginShiftHistoryReservoirsShader);
    PREWARM_SHADER_PIPELINE(OriginShiftHistoryParticlesShader);

    constexpr uint32_t kTileWidth = 16;
    constexpr uint32_t kTileHeight = 8;
    constexpr VkDeviceSize kReservoirSize = 32;  // ReSTIRGI_PackedReservoir

    static_assert(offsetof(GpuParticle, position) == 0 && offsetof(GpuDustParticle, position) == 0 &&
                  offsetof(RasterParticle, positionAge) == 0,
                  "origin_shift_history_particles.comp.slang moves the position at the start of a particle.");
    static_assert(sizeof(GpuParticle) % 16 == 0 && sizeof(GpuDustParticle) % 16 == 0 && sizeof(RasterParticle) % 16 == 0,
                  "origin_shift_history_particles.comp.slang steps in units of 16 bytes.");
  }

  void RtxContext::dispatchOriginShiftHistory(const Resources::RaytracingOutput& rtOutput) {
    Vector3d delta;
    if (!getSceneManager().takeOriginShiftHistory(delta)) {
      return;
    }
    ScopedGpuProfileZone(this, "Origin Shift History");

    OriginShiftHistoryArgs args {};
    args.delta = Vector3(delta);
    // The bank of the game's own draws keeps its values.
    setPushConstantBank(DxvkPushConstantBank::RTX);
    const uint32_t frameIdx = m_device->getCurrentFrameId();

    // The previous page is read with its write frame kept, so the passes after this one still take it as last frame's.
    const Resources::AliasedResource& previousPositions = rtOutput.getPreviousPrimaryWorldPositionWorldTriangleNormal();
    if (!previousPositions.empty() && previousPositions.matchesWriteFrameIdx(frameIdx - 1)) {
      const VkExtent3D extent = previousPositions.imageInfo().extent;
      args.count = extent.width;
      args.rows = extent.height;
      bindResourceView(ORIGIN_SHIFT_HISTORY_BINDING_POSITIONS, previousPositions.view(Resources::AccessType::Read), nullptr);
      bindShader(VK_SHADER_STAGE_COMPUTE_BIT, OriginShiftHistoryShader::getShader());
      pushConstants(0, sizeof(args), &args);
      dispatch((extent.width + kTileWidth - 1) / kTileWidth, (extent.height + kTileHeight - 1) / kTileHeight, 1);
    }

    // Runs the bound buffer shader over args.count elements, in rows that stay below the group limit of a dispatch.
    const auto dispatchElements = [&]() {
      pushConstants(0, sizeof(args), &args);
      const uint32_t groups = (args.count + ORIGIN_SHIFT_HISTORY_GROUP_SIZE - 1) / ORIGIN_SHIFT_HISTORY_GROUP_SIZE;
      const uint32_t groupRows = (groups + ORIGIN_SHIFT_HISTORY_GROUPS_PER_ROW - 1) / ORIGIN_SHIFT_HISTORY_GROUPS_PER_ROW;
      dispatch(std::min<uint32_t>(groups, ORIGIN_SHIFT_HISTORY_GROUPS_PER_ROW), groupRows, 1);
    };

    const Rc<DxvkBuffer>& reservoirs = m_common->metaReSTIRGIRayQuery().getReservoirBuffer();
    if (reservoirs != nullptr) {
      args.count = uint32_t(reservoirs->info().size / kReservoirSize);
      args.rows = 1;
      bindResourceBuffer(ORIGIN_SHIFT_HISTORY_BINDING_POSITIONS, DxvkBufferSlice(reservoirs, 0, reservoirs->info().size));
      bindShader(VK_SHADER_STAGE_COMPUTE_BIT, OriginShiftHistoryReservoirsShader::getShader());
      dispatchElements();
    }

    const auto shiftParticles = [&](const Rc<DxvkBuffer>& particles, size_t particleSize) {
      if (particles == nullptr) {
        return;
      }
      args.count = uint32_t(particles->info().size / particleSize);
      args.rows = 1;
      args.stride = uint32_t(particleSize / 16);
      bindResourceBuffer(ORIGIN_SHIFT_HISTORY_BINDING_POSITIONS, DxvkBufferSlice(particles, 0, particles->info().size));
      bindShader(VK_SHADER_STAGE_COMPUTE_BIT, OriginShiftHistoryParticlesShader::getShader());
      dispatchElements();
    };
    m_common->metaParticleSystem().forEachParticleBuffer([&](const Rc<DxvkBuffer>& particles) {
      shiftParticles(particles, sizeof(GpuParticle));
    });
    shiftParticles(m_common->metaDustParticles().getParticleBuffer(), sizeof(GpuDustParticle));
    shiftParticles(m_common->metaRasterParticles().shiftOrigin(delta), sizeof(RasterParticle));
  }
} // namespace dxvk

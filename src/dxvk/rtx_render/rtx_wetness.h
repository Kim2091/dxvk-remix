#pragma once

#include <cstdint>

#include "../dxvk_include.h"
#include "rtx_common_object.h"
#include "rtx_option.h"
#include "rtx_resources.h"
#include "rtx/pass/material_args.h"

struct RaytraceArgs;

namespace dxvk {

  class RtxContext;

  // Surface wetness: rain darkens porous surfaces and makes them glossy where the sky reaches them.
  // documentation/Wetness.md describes how it works.
  class RtxWetness : public CommonDeviceObject {
  public:
    RTX_OPTION("rtx.wetness", bool, enable, false,
               "Surfaces exposed to the sky get wet while it rains: porous surfaces darken and every surface turns "
               "glossy, as a film of water. Surfaces under cover stay dry. The amount follows the weather.");
    RTX_OPTION_ARGS("rtx.wetness", float, amount, 0.0f,
                    "Wetness (0..1) added to the weather's own, for testing and for games without weather.",
                    args.minValue = 0.0f, args.maxValue = 1.0f);
    RTX_OPTION_ARGS("rtx.wetness", float, wetSeconds, 60.0f,
                    "Seconds the surfaces take to get fully wet once it rains hard.", args.minValue = 0.0f, args.maxValue = 3600.0f);
    RTX_OPTION_ARGS("rtx.wetness", float, drySeconds, 240.0f,
                    "Seconds the surfaces take to dry fully once the rain stops.", args.minValue = 0.0f, args.maxValue = 36000.0f);
    RTX_OPTION_ARGS("rtx.wetness", float, darkening, 0.65f,
                    "Albedo multiplier of a fully porous surface when fully wet (lower is darker). Smooth surfaces "
                    "darken less, metals not at all.", args.minValue = 0.0f, args.maxValue = 1.0f);
    RTX_OPTION_ARGS("rtx.wetness", float, roughness, 0.1f,
                    "Perceptual roughness a fully wet surface tends to (the water film).", args.minValue = 0.0f, args.maxValue = 1.0f);
    RTX_OPTION_ARGS("rtx.wetness", float, verticalShare, 0.35f,
                    "Wetness of a vertical surface relative to an upward one. Downward-facing surfaces stay dry.",
                    args.minValue = 0.0f, args.maxValue = 1.0f);
    RTX_OPTION_ARGS("rtx.wetness", float, coverCellMeters, 0.5f,
                    "Cell size of the cover map, in metres. The map covers 256 cells across, centred on the camera.",
                    args.minValue = 0.05f, args.maxValue = 8.0f);
    RTX_OPTION_ARGS("rtx.wetness", float, coverBiasMeters, 0.25f,
                    "How far below the highest surface of a cover-map cell a surface still counts as open to the sky, "
                    "in metres.", args.minValue = 0.0f, args.maxValue = 10.0f);
    RTX_OPTION_ARGS("rtx.wetness", int, coverRaysPerFrame, 8192,
                    "Cover-map cells refreshed per frame, one ray each. The map has 65536 cells.",
                    args.minValue = 256, args.maxValue = 65536);
    RTX_OPTION("rtx.wetness", bool, asCoat, false,
               "Surfaces the energy-conserving BSDF shades (rtx.opaqueMaterial.energyConservingBsdf.mode) get wet as a "
               "clear water coat over the material instead of by lowering its roughness: the coat reflects with water's "
               "IOR, the material keeps its own roughness under it, and porous surfaces darken through the coat. Other "
               "surfaces keep the plain wetness. The first wet frame with it on compiles the kernels with the OpenPBR "
               "layer code if no layered material did yet (prewarmed while this option is on), and they stay bound until "
               "restart. Off, or in the Legacy mode, every surface gets the plain wetness.");
    RTX_OPTION_ARGS("rtx.wetness", float, coatWeight, 1.0f,
                    "Weight of the water coat of a fully wet surface (0..1), with rtx.wetness.asCoat. "
                    "rtx.wetness.roughness sets the coat's roughness and rtx.wetness.darkening how much porous surfaces "
                    "darken under it (the default 0.65 gives the full darkening of a water coat, 1 none).",
                    args.minValue = 0.0f, args.maxValue = 1.0f);

    explicit RtxWetness(DxvkDevice* device);
    ~RtxWetness() = default;

    void showImguiSettings();

    // Once per frame, before the constants are written: advances the wetness toward the weather's.
    void update(RtxContext& ctx);
    void fillConstants(RaytraceArgs& constants) const;
    // Binds the cover map at BINDING_WETNESS_MAP (common ray tracing bindings).
    void bind(RtxContext& ctx);
    // Refreshes a share of the cover map against this frame's TLAS. Its result is read from the next frame.
    void dispatchCoverMap(RtxContext& ctx, const Resources::RaytracingOutput& rtOutput);

    // Sticky: the water coat has been active on a frame since startup, so the kernels with the OpenPBR layer code stay
    // bound (RtFrameFeatures::layers).
    bool coatSeen() const { return m_coatSeen; }
    // True when the water coat could become active with the current options and scene, for the prewarm of the
    // kernels with the layer code: rtx.wetness.enable and asCoat, and a mode that shades some material with the
    // energy-conserving BSDF.
    static bool coatPossible(bool wetnessEnabled, bool coatOption, EnergyConservingBsdfMode mode, bool openPbrMaterialCreated);
    // RaytraceArgs::wetnessCoat for this frame (WETNESS_COAT_*).
    static uint32_t coatConstantWord(bool active, float coatWeight);

  private:
    friend class ImGUI;

    void createMap(RtxContext& ctx);

    Rc<DxvkImage> m_map;
    Rc<DxvkImageView> m_mapView;
    float m_wetness = 0.0f;
    float m_target = 0.0f;
    float m_applied = 0.0f;
    uint32_t m_refreshRow = 0;
    bool m_coatSeen = false;
    bool m_coatActive = false;
  };

}

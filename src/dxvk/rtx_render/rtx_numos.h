#pragma once

#include <string>

// Fork: the NUMOS sky provider (submodules/numos) in Remix, while rtx.skyMode is Numos.
//
// Frame flow (rtx_context.cpp):
//   updateRaytraceArgsConstantBuffer  -> beginFrame: settings, camera and scene inputs, NUMOS's
//                                        pre-scene GPU work, the args CB, the sun/moon/lightning
//                                        lights, and the sky fields of RaytraceArgs.
//   bindCommonRayTracingResources     -> bindCommonResources: NUMOS's outputs at slots 200-213.
//   right after dispatchPathTracing   -> dispatchPostDepth: the screen-space clouds, which read this
//                                        frame's primary linear view Z.
//   composite                         -> outputs() / gpu() / argsBuffer() for the cloud composite and
//                                        the aerial perspective.
//
// NUMOS's AtmosphereArgs reach the shaders in their own constant buffer (skyArgs), never inside
// RaytraceArgs. Radiance NUMOS produces carries its pre-exposure (FrameOutputs::radianceScale); the
// lights get it divided out here and the shaders through RaytraceArgs::skyRadianceUnscale.

#include <memory>
#include <optional>

#include "rtx_common_object.h"
#include "../../util/util_vector.h"
#include "rtx_option.h"
#include "rtx_resources.h"

namespace numos {
  struct AtmosphereArgs;
  struct FrameInputs;
  struct FrameOutputs;
  struct Settings;
  struct WeatherSnapshot;
  class Renderer;
  enum class PassId : uint32_t;
}

struct RaytraceArgs;  // shared C++/Slang struct, global namespace
struct SkyPaletteArgs;  // the same

namespace dxvk {

  class RtxContext;
  class NumosGpu;
  namespace numos_features {
    enum class CompositeHaze : uint32_t;
  }

  // How much of the v3 haze's fog the indirect rays that reach the sky see (rtx.skyProvider.indirectHaze).
  enum class IndirectHaze : int {
    Off = 0,
    Automatic,
    Full,
  };

  // Which pixels tell the upscaler to take this frame's colour because sky, clouds or air fill them
  // (rtx.numos.upscalerSkyMask). The values are CompositeArgs::skyWriteBiasMask.
  enum class UpscalerSkyMask : int {
    Off = 0,
    Everywhere,
    OpenSky,
  };

  class RtxNumos : public CommonDeviceObject {
  public:
    RTX_OPTION_FLAG("rtx.skyProvider", bool, argsProbe, false, RtxOptionFlags::NoSave,
      "Diagnostic: paint every sky miss green when the ray tracing passes read this frame's NUMOS AtmosphereArgs "
      "from their constant buffer (skyArgs), red when they read anything else (a stale or unbound buffer).");
    RTX_OPTION_FLAG("rtx.skyProvider", uint32_t, worldChangeCount, 0, RtxOptionFlags::NoSave,
      "Host signal: bump this (any new value) when the world under the camera may be a different one (a save "
      "loaded, an interior or another worldspace entered), through the remix API's SetConfigVariable. The sky "
      "provider then discards what it measured about the old world (NUMOS's automatic ground level), and the VRAM "
      "budget releases GPU memory the old world held (see rtx.vramBudget.enable). A teleport "
      "that moves the camera far (rtx.atmosphere.cloudAnchorCutKm) is detected without it.");
    RTX_OPTION_ARGS("rtx.skyProvider", float, sunReflectionFogPower, 1.0f,
      "How strongly haze v3's fog hides the sun's and moon's reflection on glossy surfaces, as a power of the share of "
      "the light the fog lets through. 1 dims the reflection as much as the diffuse light, which in thin ground fog "
      "leaves wet or polished surfaces sparkling white. Higher values fade the reflection sooner. The diffuse light, "
      "the clouds' shadow and surfaces outside the fog do not change.",
      args.minValue = 1.0f, args.maxValue = 16.0f);
    RTX_OPTION("rtx.skyProvider", float, waterLight, 1.0f,
      "How much sky light the colour inside water gets (the in-scatter colour of a translucent material). That colour is an "
      "artist's choice for one weather; under closed clouds nearly all light comes from the sky, and the same water glows. A game "
      "plugin can lower it then without sending the water again. Works with every sky, also a dome light. Range 0 to 16, 1 = as it is.");
    RTX_OPTION("rtx.skyProvider", float, waterShade, 1.0f,
      "How much the shade of a roof, a bridge or trees dims the colour inside water. The colour is lit by the sky, and without this "
      "water under a dock glows as if it lay in the open. Costs one or two rays for each pixel of water that has such a colour. "
      "Range 0 to 1, 0 = the open sky everywhere, no rays.");

    RTX_OPTION_ARGS("rtx.skyProvider", float, belowHorizonLight, 1.0f,
      "How much of the sky's light comes from below the horizon. The sky continues the horizon downward there, which "
      "stands for the light of the ground outdoors. In a room nothing is down there: the light comes in through gaps "
      "between the floor and the walls and lights the foot of the walls. 0 takes it away, light through windows and "
      "openings above the horizon stays. A game plugin can set it for interiors.",
      args.minValue = 0.0f, args.maxValue = 1.0f);
    RTX_OPTION("rtx.skyProvider", bool, visibleToCamera, true,
      "Shows the sky where the camera looks past all geometry, directly or in a mirror, glass or water. Off: black, or "
      "the backdrop's colours (rtx.skyProvider.backdropZenith), while the sky still lights the scene. Many games draw no "
      "sky in rooms, and small gaps between their walls would show it as bright lines. A game plugin can set it.");
    RTX_OPTION("rtx.skyProvider", float, displayLimit, 0.0f,
      "About the brightest the sky gets in the exposed picture, before tone mapping: the sky the camera sees, its clouds, the "
      "haze, and their reflection in water and mirrors. A real sky at dusk is many times brighter than the land under it, "
      "so an exposure for the land shows it white. Many games paint both at the same brightness; a game plugin can set this "
      "by the hour. What is brighter still stands out a little, so clouds keep their shading. The strongest of red, green and blue counts, so "
      "white clouds stay white beside a deep blue sky. The sun, the moons and the light "
      "on the scene stay as they are. Range 0 to 16, 0 = no limit.");
    RTX_OPTION_ARGS("rtx.skyProvider", float, displayLimitContrast, 0.25f,
      "How much of its light and shade a sky far above rtx.skyProvider.displayLimit keeps, as a power, 0.25 to 0.9. At 0.25 a "
      "closed ceiling of cloud comes out nearly even. Higher values show its darker and brighter parts; a sky four times over "
      "the limit stays as bright as it was, a darker one gets darker. A game plugin can raise it under closed clouds.",
      args.minValue = 0.25f, args.maxValue = 0.9f);
    RTX_OPTION("rtx.skyProvider", float, displayLimitThinHaze, 0.0f,
      "How much thin haze over surfaces follows rtx.skyProvider.displayLimit, 0 to 1. At 0 only haze that is itself brighter "
      "than the limit gets darker: with a low limit, thin haze near the camera then looks too bright beside the darker sky. At "
      "1 it gets darker by as much as a sky of its brightness. It also dims the glow of lamps in haze while a limit is set, so "
      "a game plugin should use it by day only.");
    RTX_OPTION("rtx.skyProvider", Vector3, displayGain, Vector3(1.0f, 1.0f, 1.0f),
      "Multiplies the red, green and blue light of the sky the camera sees, its clouds, the haze, and their reflection in water "
      "and mirrors, before rtx.skyProvider.displayLimit. The light on the scene, the sun and the moons stay as they are. A real "
      "sky is a deeper violet blue than the ones many games paint; a game plugin can set the difference by the weather. Range 0 "
      "to 16, 1 = as it is.");
    RTX_OPTION("rtx.skyProvider", Vector3, displayFloor, Vector3(0.0f, 0.0f, 0.0f),
      "The least the sky gets in the exposed picture, before tone mapping, as red, green and blue: the sky the camera sees, its "
      "clouds, the veil over land far away, and their reflection in water and mirrors. A real sky long before dawn is black "
      "beside a land bright enough to play in; many games paint it a dark blue. The sky never gets darker than about 70 % of "
      "this colour, and clouds, stars and glows still stand out. The sun, the moons, the haze over the land and the light on the "
      "scene stay as they are. A game plugin can set it by the hour and the weather. Range 0 to 16, 0 = off.");
    RTX_OPTION("rtx.skyProvider", float, paletteAmount, 0.0f,
      "How much the visible sky, its clouds and the haze take the colours of a game (rtx.skyProvider.palette*), 0 to 1. Their "
      "shapes and their brightness stay the sky's own, only the hue changes, also in reflections. Many games give each weather "
      "and hour one colour for the sky and another for its clouds, which one factor for all of it "
      "(rtx.skyProvider.displayGain) cannot follow: a dusk may have dark grey clouds before an orange sky. The light on the "
      "scene, the sun and the moons stay as they are. For a game plugin that reads the running weather. 0 = off.");
    RTX_OPTION("rtx.skyProvider", Vector3, paletteZenith, Vector3(1.0f, 1.0f, 1.0f),
      "The palette's display color (0 to 1) of the sky straight up. Only its hue counts, as in all colours of the palette.");
    RTX_OPTION("rtx.skyProvider", Vector3, paletteMiddle, Vector3(1.0f, 1.0f, 1.0f),
      "The palette's display color (0 to 1) of the sky 18 degrees above the horizon.");
    RTX_OPTION("rtx.skyProvider", Vector3, paletteHorizon, Vector3(1.0f, 1.0f, 1.0f),
      "The palette's display color (0 to 1) of the sky at the horizon.");
    RTX_OPTION("rtx.skyProvider", Vector3, paletteClouds, Vector3(1.0f, 1.0f, 1.0f),
      "The palette's display color (0 to 1) of the clouds.");
    RTX_OPTION("rtx.skyProvider", Vector3, paletteHaze, Vector3(1.0f, 1.0f, 1.0f),
      "The palette's display color (0 to 1) of the haze in front of the land. A negative value = the haze keeps its own colors, "
      "for nights whose haze has the glow of lamps in it.");
    RTX_OPTION("rtx.skyProvider", float, paletteCloudLimit, 1.0f,
      "While the palette is on: the limit of closed clouds next to that of the sky beside them "
      "(rtx.skyProvider.displayLimit). Below 1 the clouds are darker than the gaps between them, as many games paint them at "
      "dusk. Range 0.01 to 16.");
    RTX_OPTION("rtx.skyProvider", float, paletteCloudCover, 0.0f,
      "How much of the sky the clouds cover, 0 to 1. Water and mirrors reflect the sky and its clouds as one, and take the "
      "palette's colours in these shares.");
    RTX_OPTION("rtx.skyProvider", Vector3, backdropZenith, Vector3(0.0f, 0.0f, 0.0f),
      "While rtx.skyProvider.visibleToCamera is off: the display color (0 to 1) seen straight up in place of the sky. "
      "For worlds whose sky is not an earthly one, set by a game plugin. Black by default. The exposure ignores it.");
    RTX_OPTION("rtx.skyProvider", Vector3, backdropMiddle, Vector3(0.0f, 0.0f, 0.0f),
      "While rtx.skyProvider.visibleToCamera is off: the display color (0 to 1) seen 18 degrees above the horizon.");
    RTX_OPTION("rtx.skyProvider", Vector3, backdropHorizon, Vector3(0.0f, 0.0f, 0.0f),
      "While rtx.skyProvider.visibleToCamera is off: the display color (0 to 1) seen at the horizon and below it.");
    RTX_OPTION("rtx.skyProvider", float, backdropDisplayLevel, 1.0f,
      "How bright a white backdrop is in the exposed picture, before tone mapping. Range 0 to 16.");
    RTX_OPTION("rtx.skyProvider", float, backdropLayerDistanceMeters, 0.0f,
      "While rtx.skyProvider.visibleToCamera is off: blended surfaces that glow (clouds, auroras) farther from the camera "
      "than this belong to the backdrop. They show in their display colors at rtx.skyProvider.backdropDisplayLevel, whatever "
      "the exposure, and neither the sun nor the sky lights them. For a game plugin that draws the game's own sky on a "
      "shell around the camera. 0 = off.");
    RTX_OPTION("rtx.skyProvider", float, farVeilMax, 0.0f,
      "How much of the land far away a veil in the colour of the air hides at most, 0 to 1. Real air shows mountains a few "
      "kilometres away nearly unveiled, and rtx.atmosphere.hazeWorldScale cannot veil them: it makes the air thicker, but lower "
      "by as much, and the summits stand above it. The veil depends on the distance alone. Needs the v3 haze. 0 = off.");
    RTX_OPTION("rtx.skyProvider", float, farVeilMeters, 2500.0f,
      "The distance in metres at which rtx.skyProvider.farVeilMax has reached 63 % of its strength. A tenth of that distance is "
      "nearly free of it (3 %).");
    RTX_OPTION("rtx.skyProvider", Vector3, farVeilNearColor, Vector3(1.0f, 1.0f, 1.0f),
      "The colour of the thin part of the veil over far land (rtx.skyProvider.farVeilMax), as red, green and blue next to the air "
      "at the horizon. Many games start their fog dark and let it grow brighter with the distance: below 1 land a few hundred "
      "metres away keeps its outlines in front of a bright sky. Range 0 to 4, 1 = the colour of the air.");
    RTX_OPTION("rtx.skyProvider", Vector3, farVeilFarColor, Vector3(1.0f, 1.0f, 1.0f),
      "The same for the thick part of the veil, on land kilometres away. Between the two the colour follows the strength of the "
      "veil. Range 0 to 4, 1 = the colour of the air.");
    RTX_OPTION("rtx.skyProvider", Vector3, farVeilAirColor, Vector3(0.0f, 0.0f, 0.0f),
      "The colour of the air at the horizon in the game's own picture, linear, which the two colours of the veil stand next "
      "to. Our own air has another colour than a game's, usually whiter, and a veil next to it lost the hue the game gives "
      "its far land: blue mountains came out brown. With this the veil takes only its brightness from our air. Its strongest "
      "channel says how much: 1 = wholly this colour, 0 = the colour our air has.");
    RTX_OPTION("rtx.skyProvider", float, glowFogMax, 0.0f,
      "A fog that shines by itself, over everything but the sky: the largest share of the picture it takes, 0 to 1. For places "
      "whose air glows in the game with no light to make it do so, such as a cave with glowing mist. The haze's own fog needs "
      "light. A game plugin sets it. The exposure ignores it. 0 = off.");
    RTX_OPTION("rtx.skyProvider", Vector3, glowFogColor, Vector3(0.0f, 0.0f, 0.0f),
      "The display color (0 to 1) of the fog that shines by itself.");
    RTX_OPTION("rtx.skyProvider", Vector3, glowFogNearColor, Vector3(-1.0f, -1.0f, -1.0f),
      "The display color (0 to 1) of that fog where it is thin, near the camera. It turns into rtx.skyProvider.glowFogColor as "
      "the fog gets thicker. A negative value = the same color everywhere.");
    RTX_OPTION("rtx.skyProvider", bool, glowFogCutAtMax, false,
      "How rtx.skyProvider.glowFogMax holds the fog back. Off, it makes the fog thinner at every distance. On, the fog grows "
      "as if there was no maximum and stops growing where it reaches it, as games do that cut their fog off.");
    RTX_OPTION("rtx.skyProvider", float, glowFogDisplayLevel, 1.0f,
      "How bright a white fog of rtx.skyProvider.glowFogColor is in the exposed picture, before tone mapping. Range 0 to 16.");
    RTX_OPTION("rtx.skyProvider", float, glowFogStartMeters, 0.0f,
      "How far from the camera the fog that shines by itself begins, in meters.");
    RTX_OPTION("rtx.skyProvider", float, glowFogEndMeters, 1000.0f,
      "Where the fog that shines by itself reaches rtx.skyProvider.glowFogMax, in meters.");
    RTX_OPTION("rtx.skyProvider", float, glowFogPower, 1.0f,
      "How the fog that shines by itself grows between its start and its end: 1 evenly, below 1 sooner. Range 0.05 to 8.");
    RTX_OPTION("rtx.skyProvider", bool, glowFogDisplayBlend, false,
      "Blends the fog that shines by itself as a game does that lays its fog over the finished picture: a thin fog lifts dark "
      "surfaces much less than bright ones. Off, it blends in linear light.");
    RTX_OPTION("rtx.skyProvider", float, glowFogSurfaceLight, 0.0f,
      "With rtx.skyProvider.glowFogDisplayBlend: the display value (1 = white) a white surface has in the light of this hour without "
      "fog. Bright surfaces such as moonlit snow then fade into the fog as fast as in the game. Without it they show through. "
      "Range 0 to 16, 0 = not known.");
    RTX_OPTION("rtx.skyProvider", float, layerFogMax, 0.0f,
      "The largest share, 0 to 1, that the game's own distance fog takes of see-through layers far away that glow (clouds on "
      "mountains), where a game plugin mixes that fog into their color itself. Before the sky the fog's part of a layer then takes "
      "the color of the sky behind it, so it does not stand dark or bright in it. Before a surface the layer hides the fog of "
      "rtx.skyProvider.glowFogMax behind it. Layers near the camera do not change. A game plugin sets it. 0 = off.");
    RTX_OPTION("rtx.skyProvider", float, layerFogStartMeters, 0.0f,
      "Where the fog of rtx.skyProvider.layerFogMax begins, in meters.");
    RTX_OPTION("rtx.skyProvider", float, layerFogEndMeters, 1000.0f,
      "Where the fog of rtx.skyProvider.layerFogMax would hide everything, in meters. It stops growing at its largest share.");
    RTX_OPTION("rtx.skyProvider", float, layerFogPower, 1.0f,
      "How the fog of rtx.skyProvider.layerFogMax grows between its start and its end: 1 evenly, below 1 sooner. Range 0.05 to 8.");
    RTX_OPTION("rtx.skyProvider", float, hazeDisplayBlend, 0.0f,
      "How far the haze over surfaces blends as in a game that lays its fog over the finished picture, 0 to 1. A thin haze in "
      "front of something in the shade then lifts it much less; far away, where the haze covers nearly everything, nothing "
      "changes. It also dims the glow of lamps in thin haze. For games whose own fog looks like that. 0 = physical.");
    RTX_OPTION("rtx.skyProvider", IndirectHaze, indirectHaze, IndirectHaze::Full,
      "How much of the v3 haze's fog the sky light gathered by indirect rays passes through. 0: Off, the indirect "
      "rays see the sky without fog. 1: Automatic, the fog fades out of the indirect sky light while the fog is thin "
      "(its vertical optical depth from the ground below rtx.skyProvider.indirectHazeMinFogDepth) and is fully in "
      "from twice that depth. 2: Full, every indirect ray that reaches the sky is fogged. Off and thin fog in "
      "Automatic skip the fog's cost on every indirect sky ray, which is large where much of the sky is visible. "
      "Reflections in mirrors, glass and water, and the camera's view of the sky, always keep the full fog.");
    RTX_OPTION_ARGS("rtx.skyProvider", float, indirectHazeMinFogDepth, 0.05f,
      "Automatic indirect haze (rtx.skyProvider.indirectHaze 1): the fog's vertical optical depth from the ground "
      "up, below which the indirect sky light skips the fog. The fog is fully in from twice this depth. A clear "
      "day's thin ground fog is about 0.02. 0 keeps the fog whenever there is any.",
      args.minValue = 0.0f, args.maxValue = 10.0f);
    RTX_OPTION("rtx.numos", bool, logLights, false,
      "Logs the direction, strength and cloud shading of the sun and moon lights of every ray traced frame, as they are "
      "handed to the light manager. For tests: the log grows by one line per light and frame.");
    RTX_OPTION("rtx.numos", bool, cloudMotionVectors, true,
      "Gives pixels where the clouds hide the surface behind them the clouds' own depth and screen-space motion "
      "vectors, which the upscalers, ray reconstruction and frame generation read. Without it they move the clouds "
      "with the geometry under them. The clouds are reprojected as fixed in the world, without their wind drift.");
    RTX_OPTION_ARGS("rtx.numos", float, cloudMotionVectorCoverage, 0.5f,
      "The cloud opacity (1 - transmittance) from which a pixel takes the clouds' motion vectors and depth "
      "(rtx.numos.cloudMotionVectors). The motion vectors blend from the surface's to the clouds' over 0.15 either "
      "side of it, and the depth switches at the value itself.",
      args.minValue = 0.0f, args.maxValue = 1.0f);
    RTX_OPTION("rtx.numos", UpscalerSkyMask, upscalerSkyMask, UpscalerSkyMask::Everywhere,
      "Which pixels tell the upscaler (DLSS, ray reconstruction, FSR) to take this frame's colour instead of "
      "its history, because the sky, its clouds and the air move on their own. 0: Off, none. 1: Everywhere, every "
      "pixel by its share of sky, clouds and air. 2: Open sky, only sky with no surface within 3 pixels, and fully. "
      "NVIDIA's guide asks for a mask of only 0 and 1 on few spots. With 1, leaves around every gap to the sky "
      "can turn into flat grey squares, and in dense fog every surface loses part of its history. A surface that "
      "sparse rendering left unlit this frame is never marked.");
    RTX_OPTION_FLAG("rtx.numos", std::string, gameMoonMaps, std::string(""), RtxOptionFlags::NoSave,
      "A folder with the surfaces of a game's own moons: moon0.bin for rtx.atmosphere.moon0, up to moon3.bin, in the "
      "format of numos/nightsky/moon.bin. A moon with a map shows its pattern and colour on its disc; its light keeps "
      "rtx.atmosphere.moon<N>.color. Moons without one look like Earth's Moon. A game integration sets it; the maps "
      "are read again when the folder changes.");
    RTX_OPTION("rtx.numos", bool, gameFogInHaze, false,
      "V3 haze: adds the game's own fog (the fixed-function fog it draws) to the haze. The haze's fog becomes the "
      "denser of the configured fog and the game's, and takes the game's fog colour as the game's fog gets the "
      "denser one. Distances follow the game's units (rtx.atmosphere.unitsPerMeter). The game's fog fades in and "
      "out over about half a second. Turn it on for games whose fog matters to the look (weather, interiors, "
      "night), since the v3 haze replaces the game's fog. Underwater fog (denser than "
      "rtx.volumetrics.waterFogDensityThreshold) and fog replaced by a translucent medium are left out.");

    explicit RtxNumos(DxvkDevice* device);
    ~RtxNumos();

    // True while rtx.skyMode selects NUMOS and its shaders loaded.
    bool active() const;

    // True while rtx.skyMode selects NUMOS and rtx.atmosphere.hazeMode selects its v3 haze or the haze
    // reference. The haze then owns the air in front of every pixel: Remix's volumetrics are off (only the
    // consumer cache stays, for particles and decals) and the depth-based fog is not applied. Render thread.
    static bool hazeReplacesVolumetrics();

    // Registers every NUMOS pass the settings can dispatch for compilation while rtx.skyMode selects NUMOS
    // (RtxInitializer's shader prewarm). A pass of a feature that is off is registered when the feature is turned on.
    void prewarmShaders();

    void beginFrame(RtxContext& ctx, RaytraceArgs& constants);
    void setMissLinearViewZ(float missLinearViewZ) { m_missLinearViewZ = missLinearViewZ; }
    void dispatchPostDepth(RtxContext& ctx, const Resources::RaytracingOutput& rtOutput);
    void bindCommonResources(RtxContext& ctx);
    // The composite's NUMOS inputs (composite_binding_indices.h) and its CompositeArgs sky fields.
    void bindCompositeResources(RtxContext& ctx, uint32_t& skyProviderActive, float& skyWorldUnitsPerKm,
                                float& skyRadianceScale, uint32_t& skyHostSkyOverride, uint32_t& skyCloudsValid);

    // The haze code this frame's sky composite runs with: the variant the settings ask for, or a stand-in until that is
    // compiled (numos_features::compositeStandIn).
    numos_features::CompositeHaze compositeHaze() const { return m_compositeHaze; }
    // The variant the resolved settings ask for (CompositePass's shader prewarm).
    static numos_features::CompositeHaze configuredCompositeHaze();

    // This frame's outputs, or null while NUMOS is not rendering.
    const numos::FrameOutputs* outputs() const;
    // The composite folds NUMOS's layer (clouds, aerial perspective) into the upscaler's
    // bias-current-colour mask this frame (CompositeArgs::skyWriteBiasMask): NUMOS is rendering, the active
    // upscaler reads the mask (DLSS, Ray Reconstruction, FSR) and rtx.numos.upscalerSkyMask is not off. The
    // upscalers pass the mask whenever this holds, their own anti-ghost option aside.
    bool writesUpscalerBiasMask() const;
    // The composite gives cloud-covered pixels the clouds' depth and motion vectors this frame
    // (CompositeArgs::cloudMotionVectors): NUMOS is rendering and rtx.numos.cloudMotionVectors is on.
    bool writesCloudMotionVectors() const;
    NumosGpu& gpu();
    const Rc<DxvkBuffer>& argsBuffer() const { return m_argsBuffer; }
    // The weight of the v3 haze's fog on the indirect sky light this frame (rtx.skyProvider.indirectHaze), and the fog's
    // vertical optical depth it was taken from.
    float indirectHazeWeight() const { return m_indirectHazeWeight; }
    float indirectHazeFogDepth() const { return m_indirectHazeFogDepth; }
    numos::Renderer& renderer();

    // rtx.skyProvider.glowFog* for this frame (beginFrame). Without the fog maxShare is 0.
    struct GlowFog {
      Vector3 radiance = Vector3(0.0f, 0.0f, 0.0f);      // pre-exposed
      Vector3 nearRadiance = Vector3(0.0f, 0.0f, 0.0f);  // the same for its thin part
      float maxShare = 0.0f;
      float start = 0.0f;         // world units
      float inverseRange = 0.0f;
      float power = 1.0f;
      bool displayBlend = false;
      bool cutAtMax = false;
      float surfaceLight = 0.0f;  // of a white surface, pre-exposed, 0 = not known
      float layerLift = 1.0f;     // brings a glowing see-through layer to the level of this fog, at least 1
    };
    const GlowFog& glowFog() const { return m_glowFog; }
    // rtx.skyProvider.layerFog*: start and 1 / range in world units, power, max. Max 0 = off.
    static Vector4 layerFog();

    // rtx.skyProvider.palette* and displayLimitContrast as the shaders take them (RaytraceArgs::skyPalette).
    static SkyPaletteArgs skyPalette();

    // The sky a frontend reads from the game itself (rtx.gameSky): the directions towards its sun and moon (engine
    // space), whether its moon is the night's light, and its clock. While set and rtx.atmosphere.timeCycleEnable is
    // off, it places NUMOS's sun this frame in place of rtx.atmosphere.sunElevation and sunRotation, without changing
    // those options. The moon, while it is the night's light, takes the first moon's place. The clock, when given, sets
    // the time of day the stars and the real moon turn with. Empty gives the sky back to the options. Render thread.
    struct GameSky {
      Vector3 towardSun { 0.0f, 1.0f, 0.0f };
      std::optional<Vector3> towardMoon;
      bool moonIsDominant = false;
      std::optional<float> timeOfDayHours;
      bool clockRunning = true;
    };
    void setGameSky(const std::optional<GameSky>& sky) { m_gameSky = sky; }
    // What the game's sky did in the last frame, for the menus.
    struct GameSkyState {
      bool set = false;       // a frontend gives the game's sky
      bool applied = false;   // it placed the sun (false while the time cycle runs or NUMOS is off)
      float elevationDeg = 0.0f;
      float rotationDeg = 0.0f;
      bool moonApplied = false;  // the game's moon placed the first moon
      float moonElevationDeg = 0.0f;
      float moonRotationDeg = 0.0f;
      std::optional<float> timeOfDayHours;  // the game's clock, when it gives one
      bool clockRunning = true;
    };
    const GameSkyState& gameSkyState() const { return m_gameSkyState; }

  private:
    struct Impl;  // NUMOS types stay out of this header, which dxvk_objects.h spreads everywhere

    void loadNightSky();
    // Whether the pass's pipeline has compiled. Never waits for the compile.
    bool pipelineReady(RtxContext& ctx, numos::PassId pass);
    // Whether the composite's variant has its pipeline compiled. Asking queues it for compilation.
    bool compositeReady(RtxContext& ctx, numos_features::CompositeHaze haze);
    // Whether every pass NUMOS cannot render without, and the composite that draws it, have their pipelines compiled.
    bool corePipelinesReady(RtxContext& ctx);
    // Switches off, in this frame's settings, the optional passes and features whose pipelines are still compiling, and
    // chooses the composite's variant (compositeHaze).
    void holdBackUncompiledPasses(RtxContext& ctx, numos::Settings& settings);
    void syncLights(RtxContext& ctx, const numos::FrameOutputs& outputs);
    // Sets m_indirectHazeWeight from rtx.skyProvider.indirectHaze and this frame's fog.
    void updateIndirectHazeWeight(const numos::AtmosphereArgs& args);
    void dropLights();
    void gatherLocalLights(RtxContext& ctx);
    // Bakes the gobos of the lights gatherLocalLights gave a layer into the haze's light shaping atlas.
    void bakeShapingAtlas(RtxContext& ctx, const Resources::RaytracingOutput& rtOutput);
    // Reads the strikes the game reports (__sky.lightningStrike) into this frame's inputs.
    void readGameLightning(numos::Settings& settings, numos::FrameInputs& in);
    // Fills the game's fog (rtx.numos.gameFogInHaze, rtx_numos_game_fog.h) into this frame's inputs.
    void readGameFog(RtxContext& ctx, bool cut, numos::FrameInputs& in);

    std::unique_ptr<Impl> m_impl;
    Rc<DxvkBuffer> m_argsBuffer;
    bool m_rendering = false;
    bool m_nightSkyLoaded = false;
    std::string m_gameMoonMapsLoaded;  // the rtx.numos.gameMoonMaps folder the night sky was loaded with
    float m_missLinearViewZ = 0.0f;
    uint32_t m_frameIndex = 0;
    uint32_t m_lastCameraCutFrame = 0;
    uint32_t m_lastWorldChangeCount = 0;  // rtx.skyProvider.worldChangeCount last seen
    Vector3d m_lastRenderToCacheOffset = Vector3d(0.0);  // the render origin's offset NUMOS last drew with
    std::string m_lastGameStrike;         // the last __sky.lightningStrike value seen
    bool m_hostSkyOverride = false;
    numos_features::CompositeHaze m_compositeHaze = {};
    std::optional<GameSky> m_gameSky;
    GameSkyState m_gameSkyState;
    GlowFog m_glowFog;
    bool m_postDepthDone = false;  // dispatchPostDepth ran since this frame's beginFrame
    bool m_argsCleared = false;    // the args buffer was zeroed once (it is read even while NUMOS is off)
    float m_indirectHazeWeight = 1.0f;
    float m_indirectHazeFogDepth = 0.0f;
  };

}

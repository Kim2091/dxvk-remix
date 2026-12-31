#pragma once

namespace dxvk::option_names {

  struct RetiredNames {
    const char* category;
    const char* names;  // Separated by spaces.
  };

  // Settings that another released version of Remix or Remix Plus has, or a test build had, and this version does not.
  // A settings file that still holds one is old and not misspelled. A setting that is removed or renamed goes in here.
  // The weather presets repeat every name per preset, as in rtx.weather.preset.clear.clear_cloudColor. Their entry leaves
  // the preset out.
  inline constexpr RetiredNames kRetiredNames[] = {
    { "rtx",
      "adaptiveResolutionReservedCPUMemoryGiB assetEstimatedSizeGB assetEstimatedSizeGiB "
      "asyncTextureUploadPreloadMips cacheShaderBytecodeHash calculateMeshBoundingBox cutoutTextures "
      "decalNormalOffset enableAdaptiveResolutionReplacementTextures enableAsyncTextureUpload "
      "enableDeveloperOptions enableEmissiveParticlesInIndirectRays enableFogColorRemap enableFogMaxDistanceRemap "
      "enableFogRemap enableGeometryHashMemoization enablePreviousTLAS enableVolumetricLighting "
      "enableVolumetricsInPortals fogRemapColorMultiscatteringScale fogRemapColorStrength fogRemapMaxDistanceMax "
      "fogRemapMaxDistanceMin fogRemapTransmittanceMeasurementDistanceMax "
      "fogRemapTransmittanceMeasurementDistanceMin forceHighResolutionReplacementTextures forceVsyncOff "
      "freeCameraViewRelative froxelDepthSliceDistributionExponent froxelDepthSlices froxelFilterGaussianSigma "
      "froxelFireflyFilteringLuminanceThreshold froxelGridResolutionScale froxelKernelRadiusStabilityHistoryPower "
      "froxelMaxDistance froxelMaxKernelRadius froxelMaxKernelRadiusStabilityHistory froxelMaxReservoirSamples "
      "froxelMaxReservoirSamplesStabilityHistory froxelMinKernelRadius froxelMinKernelRadiusStabilityHistory "
      "froxelMinReservoirSamples froxelMinReservoirSamplesStabilityHistory "
      "froxelReservoirSamplesStabilityHistoryPower geometryHashMemoInline highlightedTexture "
      "ignoreStencilVolumeHeuristics ignoreTransparencyLayerTextures isLHS isReflexSupported "
      "lightConversionEqualityDirectionThreshold lightConversionEqualityDistanceThreshold lockCamera "
      "lockFreeOptionReads maxAccumulationFrames maxAnisotropyLevel maxInstanceHistoryRepairClusterSize "
      "minPrimsInStaticBLAS minReplacementTextureMipMapLevel noiseClampHigh noiseClampLow noiseMixRatio "
      "noiseNormalPower numFramesToKeepGeometryData numFramesToKeepMaterialTextures "
      "primaryIndirectSpecularFireflyFilteringThreshold recompileShadersOnLaunch "
      "repairInstanceMatchOnlyWhenClusterChanges resetBufferCacheOnEveryFrame sceneKeepAliveFrames "
      "serializeChangedOptionOnly showLegacyACESOption skipReplacementTextureMipMapLevel skyUseProbeForPrimaryRays "
      "sourceRootPath textureCategoryCache tonemappingMode trackerCreationLogTopN trackHashUsageOnlyWhenNeeded "
      "useFreeCamera useHighlightLegacyMode useHighlightUnsafeAnchorMode useHighlightUnsafeReplacementMode "
      "useLegacyACES useLiveShaderEditMode userBrightness userBrightnessEVRange useReSTIRGI validateCPUIndexData "
      "volumetricAnisotropy volumetricClampedReprojectionConfidencePenalty volumetricEnableInitialVisibility "
      "volumetricEnableTemporalResampling volumetricInitialRISSampleCount volumetricSingleScatteringAlbedo "
      "volumetricTemporalReuseMaxSampleCount volumetricTransmittanceColor "
      "volumetricTransmittanceMeasurementDistance" },
    { "rtx.accel",
      "clusterMergeOmm moverBackoff staticClusterQuality staticClusters tlasFastTrace" },
    { "rtx.alphaBake",
      "compactMicromaps" },
    { "rtx.antiCulling",
      "antiCullingFovScale enableAntiCulling numKeepInstances" },
    { "rtx.atmosphere",
      "altitude cloudAerialFadePerKm cloudAerialHazePerKm cloudAnisotropy cloudAnvilBias cloudBottomDarkening "
      "cloudCurvature cloudDetailScale cloudDetailStrength cloudEdgeAmbientFade cloudEdgeSoftness cloudEnergyConserve "
      "cloudEvolutionVerticalBias cloudHeightLutEnable cloudLayer2CoverageSpread cloudMoonBrightness cloudMsLobeWeight "
      "cloudMsScale cloudMsSdfDepth cloudMsSigmaDeep cloudMsSigmaShallow cloudMsSunDotMax cloudMultiScatterStrength "
      "cloudNoiseBaseFreqScale cloudPhaseG2 cloudRenderResolutionScale cloudShadowTint cloudShadowTintStrength "
      "cloudSkyAmbientFill cloudSkyAmbientStrength cloudSkyBleedStrength cloudSunsetAmbientRampHighSun "
      "cloudSunsetAmbientReachInvKm cloudSunsetAmbientStrength cloudSunsetWarmth cloudUndersideLightSigma "
      "cloudVerticalStretch cloudWorleyCarveStrength cloudWorleyFrequency cloudWorleyOctaves "
      "debugDispatchCloudVoxelGrids haloMoonBrightness milkyWayBackgroundBrightness milkyWayBackgroundColor "
      "milkyWayCoreColor milkyWayDensityBoost milkyWayDustAmount milkyWayDustColor milkyWayEnabled moonAmbientAirglow "
      "moonAtmosphericCouplingStrength moonCloudAnisotropy moonCloudDiffuseGain moonCloudPhaseGain moonHaloGlowStrength "
      "moonHaloMagnitude moonNeeStrength moonSilverLiningIntensity nightSkyBrightness nightSkyColor "
      "starAmbientCouplingStrength starAxisElevation starAxisRotation starBrightness starCloudExtinctionPower "
      "starDensity starPsfSharpness starRotation starTwinkleSpeed sunDisc surfaceMoonBrightness" },
    { "rtx.atmosphere.moon0",
      "angularRadius0 brightness0 color0 craterDensity0 darkSideBrightness0 elevation0 enabled0 phase0 rotation0 "
      "roughnessAmount0 surfaceContrast0 surfaceNoiseScale0 surfaceStyle0" },
    { "rtx.atmosphere.moon1",
      "angularRadius1 brightness1 color1 craterDensity1 darkSideBrightness1 elevation1 enabled1 phase1 rotation1 "
      "roughnessAmount1 surfaceContrast1 surfaceNoiseScale1 surfaceStyle1" },
    { "rtx.atmosphere.moon2",
      "angularRadius2 brightness2 color2 craterDensity2 darkSideBrightness2 elevation2 enabled2 phase2 rotation2 "
      "roughnessAmount2 surfaceContrast2 surfaceNoiseScale2 surfaceStyle2" },
    { "rtx.atmosphere.moon3",
      "angularRadius3 brightness3 color3 craterDensity3 darkSideBrightness3 elevation3 enabled3 phase3 rotation3 "
      "roughnessAmount3 surfaceContrast3 surfaceNoiseScale3 surfaceStyle3" },
    { "rtx.autoExposure",
      "autoExposureSpeed centerMeteringSize darkAdaptTau evMaxValue evMinValue exposureAverageMode "
      "exposureCenterMeteringEnabled exposureWeightCurve0 exposureWeightCurve1 exposureWeightCurve2 "
      "exposureWeightCurve3 exposureWeightCurve4 lightAdaptTau maxExposure mode targetAdaptedYf useExposureCompensation" },
    { "rtx.automation",
      "metricsWarmupFrames" },
    { "rtx.bloom",
      "intensity sigma" },
    { "rtx.camera",
      "freeCameraViewRelative trackCamerasSeenStats" },
    { "rtx.coreMaterial",
      "build legacyRecord" },
    { "rtx.d3d9Identity",
      "dynamicTopologyKey log logTopN stableGraceFrames traceFrames" },
    { "rtx.d3d9v2",
      "direct explicitCamera" },
    { "rtx.debugView",
      "enablePseudoColor" },
    { "rtx.decals",
      "maxOffsetIndex" },
    { "rtx.denoiser.nrd",
      "timeDeltaBetweenFrames" },
    { "rtx.dlfg",
      "enable" },
    { "rtx.dlssNeuralRendering",
      "enable enableHighlightRecovery enableVolumetricControlMask highlightRecoveryThresholds intensity model "
      "showVramUsage skinStructureStrength structuralStrength toneStrength useAutoMask" },
    { "rtx.faultNotice",
      "supportText" },
    { "rtx.fsr",
      "enableHDR useAutoExposure" },
    { "rtx.fsrfg",
      "enable" },
    { "rtx.gbuffer",
      "compactPsr deferUnorderedParticles slimVariants" },
    { "rtx.hostCalibration",
      "emissiveBlendAddedOver emissiveBlendMaxDisplayLevel emissiveBlendMinDisplayLevel emissiveBlendsFadeInGamma "
      "glowingSurfaceMaxDisplayLevel glowTextureFollowsSurface" },
    { "rtx.integrateDirect",
      "coreMaterial slimVariants" },
    { "rtx.integrateIndirect",
      "slimAssembly slimNonSharc slimVariants" },
    { "rtx.lights",
      "debugDrawLightHashes" },
    { "rtx.localtonemap",
      "boostLocalContrast displayMip ditherMode exposure exposurePreferenceOffset exposurePreferenceSigma "
      "finalizeWithACES highlights mip shadows useGaussian" },
    { "rtx.neuralUplift",
      "backend bypassCallerCheck" },
    { "rtx.opacityMicromap",
      "conservativeEstimationMaxTexelTapsPerMicroTriangle enableParticles maxBudgetSizeMB maxOmmBuildRequests "
      "maxVidmemSizePercentage minBudgetSizeMB minFreeVidmemMBToNotAllocate numFramesAtStartToBuildWithHighWorkload "
      "ommBuildRequest_minInstanceFrameAge ommBuildRequest_minNumFramesRequested ommBuildRequest_minNumRequests "
      "subdivisionLevel workloadHighWorkloadMultiplier" },
    { "rtx.opaqueMaterial",
      "thinFilmNormalizedThicknessOverride" },
    { "rtx.opaqueMaterial.energyConservingBsdf",
      "enableCoat enableFuzz enableMetalTint splitCoatPsrReSTIRGISpecularSelectedOnly" },
    { "rtx.profile",
      "splitAtmosphereStages splitPostStages" },
    { "rtx.rasterParticles",
      "refractScene" },
    { "rtx.rayreconstruction",
      "compositeVolumetricLight demodulateAttenuation enableDLSSRRSurfaceReplacement enableNRDForTraining "
      "enableTransformerModelD filterHitT model particleBufferMode preprocessSecondarySignal" },
    { "rtx.retained",
      "useV2 v2HoldSteadyEntries v2ParallelKeepAlive v2SelfCheckFrames v2SelfCheckSample" },
    { "rtx.scene",
      "assetKeys commandQueue d3d9CutAsEvent directRetained directServices directTransient directUnordered "
      "explicitLights noImplicitClears originShiftEvent resolveCategoriesOnOptionChange selectiveModChanges" },
    { "rtx.shader",
      "variantTables" },
    { "rtx.sharc",
      "minRoughness updateSer" },
    { "rtx.sparseRendering",
      "forceNrcTrainingPixelsActive" },
    { "rtx.spatiallyHashedRadianceCache",
      "averageUpdateRecordsPerPath combineUpdateAndQuery downscaleFactor enableClear enableResolve enableUpdate "
      "excludePrimaryVerticesFromTarget fireflyClampMultiplier jitterSequenceLength maxNumFramesToAccumulate "
      "numFramesToSmoothOutUpdateDimensions perceptualRoughnessThreshold qualityPreset resetHistory staleFrameNumber "
      "targetNumUpdateRecords voxelSize" },
    { "rtx.tonemap",
      "colorBalance colorGradingEnabled contrast curveShift dynamicRange finalizeWithACES grade maxExposureIncrease "
      "saturation shadowContrast shadowContrastEnd shadowMinSlope toneCurveMaxStops toneCurveMinStops tonemapOperator "
      "tuningMode" },
    { "rtx.tonemap.agx",
      "look saturation" },
    { "rtx.tonemap.hable",
      "exposureBias linearAngle linearStrength shoulderStrength toeDenominator toeNumerator toeStrength whitePoint" },
    { "rtx.tonemap.lottes",
      "contrast hdrMax midIn midOut shoulder" },
    { "rtx.tonemap.psycho17",
      "adaptationContrast bleachingIntensity clipPoint coneResponseExponent contrast exposure gamutCompression "
      "gamutCompressionMode highlights hueRestore purityScale shadows whiteCurveMode" },
    { "rtx.userBrightness",
      "userBrightness" },
    { "rtx.userBrightnessEVRange",
      "userBrightnessEVRange" },
    { "rtx.viewModel",
      "separateRays viewRelativeOffsetMeters" },
    { "rtx.volumetrics",
      "fogRemapMaxDistanceMax fogRemapMaxDistanceMin fogRemapTransmittanceMeasurementDistanceMax "
      "fogRemapTransmittanceMeasurementDistanceMin keepRadianceCacheWhenDisabled transmittanceMeasurementDistance" },
    { "rtx.weather.preset",
      "aerosolDensity airDensity cloudAnisotropy cloudAnvilBias cloudColor cloudCoverageMean cloudCoverageNoiseScale "
      "cloudCoverageSpread cloudDensity cloudShadowStrength cloudShadowTint cloudShadowTintStrength cloudSunsetWarmth "
      "cloudThickness cloudTypeMean cloudTypeNoiseScale cloudTypeSpread cloudWindDirection cloudWindSpeed "
      "moonAtmosphericCouplingStrength moonNeeStrength nightSkyBrightness singleScatteringAlbedo sunIlluminance "
      "transmittanceColor transmittanceMeasurementDistanceMeters volumetricAnisotropy" },
    { "rtx.wetness",
      "amount asCoat coatWeight coverBiasMeters coverCellMeters coverRaysPerFrame darkening drySeconds enable roughness "
      "verticalShare wetSeconds" },
    { "rtx.worldSpaceCapture",
      "alphaTestFromShader layersFromDetailTextures" },
    { "rtx.xess",
      "jitterScale scalingJitterDamping useOptimizedJitter" },
  };

}  // namespace dxvk::option_names

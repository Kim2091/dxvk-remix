#pragma once

// How far away the see-through layers of a pixel are for the air in front of them (AtmosphereForeground.w), shared with the
// unit tests. The composite has one distance for all of them. It was that of the nearest one, so a cloud on a far mountain
// behind a thin veil of mist at the camera got the air of a few meters and shone through thick fog. This is the distance at
// which fog takes as much from the sum of the layers as it takes from each of them where it is.

#ifdef __cplusplus
#include <cmath>
#define LAYER_DISTANCE_INLINE inline
#define LAYER_DISTANCE_EXP std::exp
#define LAYER_DISTANCE_LOG std::log
#else
#define LAYER_DISTANCE_INLINE
#define LAYER_DISTANCE_EXP exp
#define LAYER_DISTANCE_LOG log
#endif

// The weight of a layer's opacity next to its own light (layerDistanceWeight): the air covers a layer that has no light too.
// Radiance is stored with the pre-exposure, so about in units of the picture.
static const float kLayerDistanceOpacityWeight = 0.05f;

struct LayerDistance
{
  float nearest;  // of the layers so far
  float weight;   // their sum of weights, 0 = none yet
  float through;  // the same sum, each with the share of its light that fog between `nearest` and it lets through
};

LAYER_DISTANCE_INLINE LayerDistance layerDistanceNone()
{
  LayerDistance none;
  none.nearest = 0.0f;
  none.weight = 0.0f;
  none.through = 0.0f;
  return none;
}

// brightest: the strongest channel of the layer's light, opacity: how much of what is behind it a layer hides.
LAYER_DISTANCE_INLINE float layerDistanceWeight(float brightest, float opacity)
{
  return brightest + kLayerDistanceOpacityWeight * opacity;
}

// Adds a layer. fogPerUnit: the fog's extinction per world unit, above 0. Toward 0 the result becomes the plain mean.
// Shares are taken from the nearest layer on, so thick fog before all of them leaves no sum of zeros.
LAYER_DISTANCE_INLINE LayerDistance layerDistanceAdd(LayerDistance layers, float distance, float weight, float fogPerUnit)
{
  if (!(weight > 0.0f))
  {
    return layers;
  }
  LayerDistance sum = layers;
  if (!(sum.weight > 0.0f))
  {
    sum.nearest = distance;
  }
  else if (distance < sum.nearest)
  {
    sum.through *= LAYER_DISTANCE_EXP((distance - sum.nearest) * fogPerUnit);
    sum.nearest = distance;
  }
  sum.weight += weight;
  sum.through += weight * LAYER_DISTANCE_EXP((sum.nearest - distance) * fogPerUnit);
  return sum;
}

// The layers behind something that lets only `share` of them through.
LAYER_DISTANCE_INLINE LayerDistance layerDistanceScale(LayerDistance layers, float share)
{
  LayerDistance scaled = layers;
  scaled.weight *= share;
  scaled.through *= share;
  return scaled;
}

// The distance of all layers together, 0 = there are none.
LAYER_DISTANCE_INLINE float layerDistanceGet(LayerDistance layers, float fogPerUnit)
{
  if (!(layers.weight > 0.0f) || !(layers.through > 0.0f))
  {
    return layers.weight > 0.0f ? layers.nearest : 0.0f;
  }
  const float share = layers.through / layers.weight;
  return layers.nearest - (share < 1.0f ? LAYER_DISTANCE_LOG(share) : 0.0f) / fogPerUnit;
}

#undef LAYER_DISTANCE_INLINE
#undef LAYER_DISTANCE_EXP
#undef LAYER_DISTANCE_LOG

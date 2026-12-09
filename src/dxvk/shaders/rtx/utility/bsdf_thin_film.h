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
#pragma once

// The OpenPBR thin film of the energy-conserving BSDF (documentation/EnergyConservingBsdf.md, "Thin film"), shared by
// the shaders and the unit test. Plain arithmetic only, so it compiles as C++ and Slang alike.
//
// Airy reflectance of a non-absorbing film of IOR filmIor and thickness thicknessNm between an outside medium and a
// base, both with real IORs, for one wavelength:
//   r = (r12 + r23 e^(i phi)) / (1 + r12 r23 e^(i phi)),  phi = 4 pi filmIor d cos(theta_film) / wavelength
// per polarisation, averaged over s and p. Each colour channel uses one wavelength with its own base IOR (from the
// channel's F0), and the interference is damped by the channel's spectral width (a Gaussian of 40 nm) toward the
// incoherent sum, which stands in for the spectral integration of Belcour and Barla 2017 so that thick films fade to their incoherent
// average instead of aliasing. At thickness 0 it is the Fresnel reflectance of the base under the outside medium.
// [Belcour and Barla 2017, "A Practical Extension to Microfacet Theory for the Modeling of Varying Iridescence"]

#ifdef __cplusplus
#define BSDF_THIN_FILM_INLINE inline
#define BSDF_THIN_FILM_SQRT std::sqrt
#define BSDF_THIN_FILM_COS std::cos
#define BSDF_THIN_FILM_EXP std::exp
#else
#define BSDF_THIN_FILM_INLINE
#define BSDF_THIN_FILM_SQRT sqrt
#define BSDF_THIN_FILM_COS cos
#define BSDF_THIN_FILM_EXP exp
#endif

// The film IOR when none is authored: the legacy thin film's (materialIoRThinFilmLayer), not OpenPBR's 1.4, so existing
// thin-film materials change less.
#define BSDF_THIN_FILM_DEFAULT_IOR (1.5f)
// The spectral width (standard deviation, nm) of one colour channel for the interference damping.
#define BSDF_THIN_FILM_CHANNEL_WIDTH_NM (40.0f)

// The reflectance of a film for one polarisation from the two amplitude coefficients: the coherent Airy sum for the
// phase's cosine, blended toward the incoherent sum (the Airy sum averaged over the phase) by the damping.
BSDF_THIN_FILM_INLINE float bsdfThinFilmAiry(float r12, float r23, float phaseCosine, float damping)
{
  const float cross = 2.0f * r12 * r23 * phaseCosine;
  const float coherent = (r12 * r12 + r23 * r23 + cross) / (1.0f + r12 * r12 * r23 * r23 + cross);
  const float reflectance12 = r12 * r12;
  const float reflectance23 = r23 * r23;
  const float incoherent =
    (reflectance12 + reflectance23 - 2.0f * reflectance12 * reflectance23) / (1.0f - reflectance12 * reflectance23);

  return incoherent + (coherent - incoherent) * damping;
}

// cosine is the cosine of the angle of incidence in the outside medium (v.h for the lobe, n.v for the energy terms).
BSDF_THIN_FILM_INLINE float bsdfThinFilmReflectance(
  float outsideIor, float filmIor, float baseIor, float thicknessNm, float wavelengthNm, float cosine)
{
  const float cosine1 = cosine < 0.0f ? 0.0f : (cosine > 1.0f ? 1.0f : cosine);
  const float sine1Squared = 1.0f - cosine1 * cosine1;
  const float sine2Squared = sine1Squared * (outsideIor / filmIor) * (outsideIor / filmIor);
  const float sine3Squared = sine1Squared * (outsideIor / baseIor) * (outsideIor / baseIor);

  // Total internal reflection at either interface: nothing is transmitted and nothing is absorbed.
  if (sine2Squared >= 1.0f || sine3Squared >= 1.0f)
  {
    return 1.0f;
  }

  const float cosine2 = BSDF_THIN_FILM_SQRT(1.0f - sine2Squared);
  const float cosine3 = BSDF_THIN_FILM_SQRT(1.0f - sine3Squared);

  const float rs12 = (outsideIor * cosine1 - filmIor * cosine2) / (outsideIor * cosine1 + filmIor * cosine2);
  const float rp12 = (filmIor * cosine1 - outsideIor * cosine2) / (filmIor * cosine1 + outsideIor * cosine2);
  const float rs23 = (filmIor * cosine2 - baseIor * cosine3) / (filmIor * cosine2 + baseIor * cosine3);
  const float rp23 = (baseIor * cosine2 - filmIor * cosine3) / (baseIor * cosine2 + filmIor * cosine3);

  // Optical path difference of one round trip in the film, its phase for the wavelength, and the damping of the
  // interference by the channel's spectral width (the average of cos(k * opd) over a Gaussian in wavenumber k).
  const float pi2 = 6.28318530718f;
  const float opticalPathDifference = 2.0f * filmIor * thicknessNm * cosine2;
  const float wavenumber = pi2 / wavelengthNm;
  const float wavenumberWidth = pi2 * BSDF_THIN_FILM_CHANNEL_WIDTH_NM / (wavelengthNm * wavelengthNm);
  const float damping = BSDF_THIN_FILM_EXP(-0.5f * (wavenumberWidth * opticalPathDifference) * (wavenumberWidth * opticalPathDifference));
  const float phaseCosine = BSDF_THIN_FILM_COS(wavenumber * opticalPathDifference);

  return 0.5f * (bsdfThinFilmAiry(rs12, rs23, phaseCosine, damping) + bsdfThinFilmAiry(rp12, rp23, phaseCosine, damping));
}

// The IOR of a base from its F0 over an outside medium of IOR outsideIor (the inverse of ((n - 1) / (n + 1))^2),
// with F0 capped below 1 like baseReflectivityToIoR.
BSDF_THIN_FILM_INLINE float bsdfThinFilmBaseIor(float outsideIor, float baseReflectivity)
{
  float root = BSDF_THIN_FILM_SQRT(baseReflectivity < 0.0f ? 0.0f : baseReflectivity);
  root = root > 0.99f ? 0.99f : root;

  return outsideIor * (1.0f + root) / (1.0f - root);
}

#undef BSDF_THIN_FILM_INLINE
#undef BSDF_THIN_FILM_SQRT
#undef BSDF_THIN_FILM_COS
#undef BSDF_THIN_FILM_EXP

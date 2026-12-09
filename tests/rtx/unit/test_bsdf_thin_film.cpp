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

#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "../../test_utils.h"
#include "../../../src/dxvk/shaders/rtx/utility/bsdf_thin_film.h"

// The OpenPBR thin film of the energy-conserving BSDF (bsdf_thin_film.h, shared with the shaders).
namespace dxvk {
  namespace {
    void require(bool condition, const char* message) {
      if (!condition) {
        throw DxvkError(message);
      }
    }

    // Unpolarised Fresnel reflectance of one interface with real IORs.
    float fresnel(float outsideIor, float insideIor, float cosine) {
      const float sineSquared = (1.f - cosine * cosine) * (outsideIor / insideIor) * (outsideIor / insideIor);
      if (sineSquared >= 1.f) {
        return 1.f;
      }
      const float cosineInside = std::sqrt(1.f - sineSquared);
      const float rs = (outsideIor * cosine - insideIor * cosineInside) / (outsideIor * cosine + insideIor * cosineInside);
      const float rp = (insideIor * cosine - outsideIor * cosineInside) / (insideIor * cosine + outsideIor * cosineInside);
      return 0.5f * (rs * rs + rp * rp);
    }

    // At thickness 0 the film vanishes: the reflectance is the base's Fresnel under the outside medium. The same holds
    // for any thickness when the film's IOR equals the outside's; when it equals the base's, it is the film's Fresnel.
    void testLimits() {
      for (float cosine : { 1.f, 0.7f, 0.3f, 0.05f }) {
        for (float baseIor : { 1.2f, 1.5f, 2.4f, 8.f }) {
          const float base = fresnel(1.f, baseIor, cosine);
          require(std::abs(bsdfThinFilmReflectance(1.f, 1.5f, baseIor, 0.f, 532.f, cosine) - base) < 1e-5f,
                  "Thickness 0 is the base's Fresnel reflectance.");
          require(std::abs(bsdfThinFilmReflectance(1.f, 1.f, baseIor, 300.f, 532.f, cosine) - base) < 1e-5f,
                  "A film with the outside's IOR is invisible.");
          require(std::abs(bsdfThinFilmReflectance(1.f, baseIor, baseIor, 300.f, 532.f, cosine) - fresnel(1.f, baseIor, cosine)) < 1e-5f,
                  "A film with the base's IOR is the base.");
        }
      }
      require(std::abs(bsdfThinFilmReflectance(1.f, 1.5f, 1.5f, 0.f, 532.f, 1.f) - 0.04f) < 1e-6f, "IOR 1.5 at normal incidence is 0.04.");
    }

    // Energy: a non-absorbing film reflects between 0 and 1 everywhere, and thick films fade to the incoherent sum.
    void testRangeAndThickLimit() {
      for (float cosine = 0.01f; cosine <= 1.f; cosine += 0.03f) {
        for (float thickness = 0.f; thickness <= 1500.f; thickness += 11.f) {
          for (float baseIor : { 1.1f, 1.33f, 1.5f, 2.f, 20.f }) {
            for (float wavelength : { 630.f, 532.f, 465.f }) {
              const float r = bsdfThinFilmReflectance(1.f, 1.5f, baseIor, thickness, wavelength, cosine);
              require(r >= 0.f && r <= 1.f, "The film reflects between 0 and 1.");
            }
          }
        }
      }
      for (float cosine : { 1.f, 0.5f }) {
        const float r12 = fresnel(1.f, 1.5f, cosine);
        const float cosineFilm = std::sqrt(1.f - (1.f - cosine * cosine) / (1.5f * 1.5f));
        const float r23 = fresnel(1.5f, 1.33f, cosineFilm);
        const float incoherent = (r12 + r23 - 2.f * r12 * r23) / (1.f - r12 * r23);
        // Unpolarised incoherent sum of the polarised ones is close to that of the unpolarised reflectances.
        require(std::abs(bsdfThinFilmReflectance(1.f, 1.5f, 1.33f, 1500.f, 532.f, cosine) - incoherent) < 2e-3f,
                "A 1500 nm film is the incoherent sum.");
      }
      // Some thickness in the visible range interferes: the three channels differ.
      const float red = bsdfThinFilmReflectance(1.f, 1.5f, 1.33f, 250.f, 630.f, 1.f);
      const float blue = bsdfThinFilmReflectance(1.f, 1.5f, 1.33f, 250.f, 465.f, 1.f);
      require(std::abs(red - blue) > 0.01f, "A 250 nm film is iridescent.");
    }

    void testBaseIor() {
      require(std::abs(bsdfThinFilmBaseIor(1.f, 0.04f) - 1.5f) < 1e-5f, "F0 0.04 is IOR 1.5.");
      require(std::abs(bsdfThinFilmBaseIor(1.f, 0.f) - 1.f) < 1e-6f, "F0 0 is the outside's IOR.");
      require(std::isfinite(bsdfThinFilmBaseIor(1.f, 1.f)), "F0 1 is capped.");
      require(std::abs(fresnel(1.f, bsdfThinFilmBaseIor(1.f, 0.5f), 1.f) - 0.5f) < 1e-5f, "The IOR reproduces its F0.");
    }
  }
}

int main() {
  try {
    dxvk::testLimits();
    dxvk::testRangeAndThickLimit();
    dxvk::testBaseIor();
  } catch (const dxvk::DxvkError& error) {
    std::fprintf(stderr, "%s\n", error.message().c_str());
    return -1;
  }
  std::printf("test_bsdf_thin_film: PASS\n");
  return 0;
}

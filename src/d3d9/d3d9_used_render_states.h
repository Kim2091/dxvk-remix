#pragma once

// The render states that have an effect on a draw, for keys that tell draws apart.
// Unit tested in tests/rtx/unit/test_unchanged_draw.cpp.

#include <array>
#include <cstddef>
#include <initializer_list>

#include <d3d9.h>

namespace dxvk {

  // Returns the states with those at zero that have no effect while the feature they belong to is off, such as the
  // reference of an alpha test and the factors of a blend.
  // An application leaves these as an earlier draw set them, so they tell which draw came before, not what this one is.
  template<size_t Count>
  std::array<DWORD, Count> usedRenderStates(const std::array<DWORD, Count>& states) {
    static_assert(Count > size_t(D3DRS_BLENDOPALPHA), "D3DRS_BLENDOPALPHA is the last state");
    std::array<DWORD, Count> used = states;
    const auto clear = [&used](std::initializer_list<D3DRENDERSTATETYPE> unused) {
      for (const D3DRENDERSTATETYPE state : unused) {
        used[state] = 0;
      }
    };
    if (!states[D3DRS_ALPHATESTENABLE]) {
      clear({ D3DRS_ALPHAREF, D3DRS_ALPHAFUNC });
    }
    if (!states[D3DRS_ALPHABLENDENABLE]) {
      clear({ D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP, D3DRS_BLENDFACTOR, D3DRS_SEPARATEALPHABLENDENABLE });
    }
    if (!states[D3DRS_ALPHABLENDENABLE] || !states[D3DRS_SEPARATEALPHABLENDENABLE]) {
      clear({ D3DRS_SRCBLENDALPHA, D3DRS_DESTBLENDALPHA, D3DRS_BLENDOPALPHA });
    }
    if (!states[D3DRS_FOGENABLE]) {
      clear({ D3DRS_FOGCOLOR, D3DRS_FOGTABLEMODE, D3DRS_FOGVERTEXMODE, D3DRS_FOGSTART, D3DRS_FOGEND, D3DRS_FOGDENSITY,
              D3DRS_RANGEFOGENABLE });
    }
    if (!states[D3DRS_STENCILENABLE]) {
      clear({ D3DRS_STENCILFAIL, D3DRS_STENCILZFAIL, D3DRS_STENCILPASS, D3DRS_STENCILFUNC, D3DRS_STENCILREF, D3DRS_STENCILMASK,
              D3DRS_STENCILWRITEMASK, D3DRS_TWOSIDEDSTENCILMODE });
    }
    if (!states[D3DRS_STENCILENABLE] || !states[D3DRS_TWOSIDEDSTENCILMODE]) {
      clear({ D3DRS_CCW_STENCILFAIL, D3DRS_CCW_STENCILZFAIL, D3DRS_CCW_STENCILPASS, D3DRS_CCW_STENCILFUNC });
    }
    return used;
  }

} // namespace dxvk

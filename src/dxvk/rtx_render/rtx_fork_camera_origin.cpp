#include "rtx_fork_camera_origin.h"

// Ported from BetaRT (sambow23/dxvk-remix-gmod, commit 11761453a). See the header.

#include "rtx_fork_game_state.h"
#include "rtx_imgui.h"

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <string>

namespace dxvk {

  void WorldOrigin::showImguiSettings() {
    RemixGui::Checkbox("Host World Origin", &enableObject());
  }

  namespace fork_camera_origin {

    bool tryParseWorldOriginComponent(const std::string& raw, double& outValue) {
      const char* const begin = raw.c_str();
      char* end = nullptr;
      errno = 0;
      const double parsed = std::strtod(begin, &end);
      if (end == begin || errno == ERANGE || !std::isfinite(parsed)) {
        return false;
      }

      while (*end != '\0') {
        if (!std::isspace(static_cast<unsigned char>(*end))) {
          return false;
        }
        ++end;
      }

      outValue = parsed;
      return true;
    }

    bool tryReadWorldOriginOffsetFromGameState(Vector3d& outOrigin) {
      std::string rawX;
      std::string rawY;
      std::string rawZ;
      auto& gameState = fork_game_state::GameStateStore::get();
      if (!gameState.tryGet(kWorldOriginGameValueX, rawX)
          || !gameState.tryGet(kWorldOriginGameValueY, rawY)
          || !gameState.tryGet(kWorldOriginGameValueZ, rawZ)) {
        return false;
      }

      double x = 0.0;
      double y = 0.0;
      double z = 0.0;
      if (!tryParseWorldOriginComponent(rawX, x)
          || !tryParseWorldOriginComponent(rawY, y)
          || !tryParseWorldOriginComponent(rawZ, z)) {
        return false;
      }

      outOrigin = Vector3d(x, y, z);
      return true;
    }

  } // namespace fork_camera_origin
} // namespace dxvk

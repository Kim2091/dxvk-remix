#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "rtx_option_retired_names.h"

// Tells a misspelled name in a settings file from the names that are fine there although no RtxOption has them.
namespace dxvk::option_names {

  enum class Unknown {
    Ignored,     // Not a setting of the runtime, such as a DXVK or bridge option, or one that is read in another way.
    Retired,     // A setting that only other versions of Remix have.
    Misspelled,  // Every other name.
  };

  struct Verdict {
    Unknown kind = Unknown::Ignored;
    std::string suggestion;  // The known name that was probably meant, or empty.
  };

  // Settings that are no RtxOption, or that only some builds register.
  inline constexpr std::string_view kReadElsewhere[] = {
    // DxvkOptions reads these straight from the merged config.
    "rtx.enableGpuCrashState", "rtx.enableGpuCrashStateBufferRetention",
    // Builds without RTX IO.
    "rtx.io.enabled", "rtx.io.forceCpuDecoding", "rtx.io.memoryBudgetMB", "rtx.io.useAsyncQueue",
    // Builds without the D3D9 frontend.
    "rtx.d3d9v2.earlyChangeTestSelfCheckFrames", "rtx.d3d9v2.log", "rtx.d3d9v2.perDrawRenderState",
    "rtx.d3d9v2.perDrawRenderStateBit", "rtx.d3d9v2.perDrawRenderStateUnmarkedValue",
  };

  inline char toLowerAscii(char c) {
    return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
  }

  inline bool startsWith(std::string_view text, std::string_view start) {
    return text.substr(0, start.size()) == start;
  }

  inline bool isRetired(std::string_view name) {
    constexpr std::string_view kWeatherPreset = "rtx.weather.preset";
    const size_t dot = name.rfind('.');
    if (dot == std::string_view::npos) {
      return false;
    }
    std::string_view category = name.substr(0, dot);
    std::string_view last = name.substr(dot + 1);
    const size_t underscore = last.find('_');
    if (startsWith(category, kWeatherPreset) && underscore != std::string_view::npos) {
      category = kWeatherPreset;
      last = last.substr(underscore + 1);
    }
    for (const RetiredNames& group : kRetiredNames) {
      if (category != group.category) {
        continue;
      }
      std::string_view names = group.names;
      while (!names.empty()) {
        const size_t end = std::min(names.find(' '), names.size());
        if (names.substr(0, end) == last) {
          return true;
        }
        names.remove_prefix(std::min(end + 1, names.size()));
      }
    }
    return false;
  }

  // Returns how many letters have to be added, removed, replaced or swapped with their neighbour to get from a to b.
  // Upper and lower case count as the same.
  // Returns limit + 1 when it takes more than limit.
  inline uint32_t countTypos(std::string_view a, std::string_view b, uint32_t limit) {
    if (std::max(a.size(), b.size()) - std::min(a.size(), b.size()) > limit) {
      return limit + 1;
    }
    std::vector<uint32_t> beforeLast(b.size() + 1);
    std::vector<uint32_t> last(b.size() + 1);
    std::vector<uint32_t> row(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j) {
      last[j] = uint32_t(j);
    }
    for (size_t i = 1; i <= a.size(); ++i) {
      row[0] = uint32_t(i);
      uint32_t best = row[0];
      for (size_t j = 1; j <= b.size(); ++j) {
        const char x = toLowerAscii(a[i - 1]);
        const char y = toLowerAscii(b[j - 1]);
        row[j] = std::min({ last[j] + 1, row[j - 1] + 1, last[j - 1] + (x == y ? 0u : 1u) });
        if (i > 1 && j > 1 && x == toLowerAscii(b[j - 2]) && y == toLowerAscii(a[i - 2])) {
          row[j] = std::min(row[j], beforeLast[j - 2] + 1);
        }
        best = std::min(best, row[j]);
      }
      if (best > limit) {
        return limit + 1;
      }
      beforeLast.swap(last);
      last.swap(row);
    }
    return std::min(last[b.size()], limit + 1);
  }

  // Returns the known name that is at most two typos away, or the only one that ends the same but has another category.
  // Returns an empty string when there is none.
  inline std::string findClosest(std::string_view name, const std::vector<std::string>& knownNames) {
    constexpr uint32_t kMaxTypos = 2;
    constexpr size_t kMinLastPartLength = 8;  // Shorter ones, such as "enable", say too little.

    uint32_t fewest = kMaxTypos + 1;
    const std::string* closest = nullptr;
    for (const std::string& known : knownNames) {
      const uint32_t typos = countTypos(name, known, kMaxTypos);
      if (typos < fewest) {
        fewest = typos;
        closest = &known;
      }
    }
    if (closest != nullptr) {
      return *closest;
    }

    const std::string_view last = name.substr(name.rfind('.') + 1);
    if (last.size() < kMinLastPartLength) {
      return {};
    }
    for (const std::string& known : knownNames) {
      if (countTypos(last, std::string_view(known).substr(known.rfind('.') + 1), 0) == 0) {
        if (closest != nullptr) {
          return {};
        }
        closest = &known;
      }
    }
    return closest != nullptr ? *closest : std::string();
  }

  // Judges a name that no RtxOption has.
  inline Verdict judge(std::string_view name, const std::vector<std::string>& knownNames) {
    if (std::find(std::begin(kReadElsewhere), std::end(kReadElsewhere), name) != std::end(kReadElsewhere)) {
      return {};
    }
    if (isRetired(name)) {
      return { Unknown::Retired, {} };
    }
    Verdict verdict { Unknown::Misspelled, findClosest(name, knownNames) };
    // Without rtx. at the start it is a setting of DXVK or of another program, unless it nearly is a known name.
    if (countTypos(name.substr(0, 4), "rtx.", 0) != 0 && verdict.suggestion.empty()) {
      verdict.kind = Unknown::Ignored;
    }
    return verdict;
  }

}  // namespace dxvk::option_names

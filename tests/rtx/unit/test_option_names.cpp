// Checks how unknown names in settings files are judged (src/dxvk/rtx_render/rtx_option_names.h):
// - a misspelled name gets the known name that was probably meant;
// - a name that is far from every known one gets no suggestion;
// - settings that only other versions of Remix have are told apart from misspelled ones;
// - options of DXVK and of the bridge, and settings that are read in another way, are ignored.

#include <cstdio>
#include <string>
#include <vector>

#include "../../../src/dxvk/rtx_render/rtx_option_names.h"

namespace {
  using namespace dxvk::option_names;

  const std::vector<std::string> kKnownNames = {
    "rtx.enableRaytracing", "rtx.fallbackLightMode", "rtx.fallbackLightType", "rtx.bloom.enable", "rtx.fog.enable",
    "rtx.volumetrics.froxelMaxDistance", "rtx.sceneScale", "rtx.a.sameLastPart", "rtx.b.sameLastPart",
  };

  int g_failures = 0;

  void check(bool ok, const char* what) {
    if (!ok) {
      std::printf("FAIL: %s\n", what);
      ++g_failures;
    }
  }

  void expect(const char* name, Unknown kind, const char* suggestion = "") {
    const Verdict verdict = judge(name, kKnownNames);
    if (verdict.kind != kind || verdict.suggestion != suggestion) {
      std::printf("FAIL: %s gave kind %d and suggestion \"%s\"\n", name, int(verdict.kind), verdict.suggestion.c_str());
      ++g_failures;
    }
  }

  void testTypos() {
    check(countTypos("abc", "abc", 2) == 0, "equal names have no typo");
    check(countTypos("ABC", "abc", 0) == 0, "case does not count");
    check(countTypos("abcd", "abdc", 2) == 1, "two swapped letters are one typo");
    check(countTypos("abc", "abcd", 2) == 1 && countTypos("abcd", "abc", 2) == 1, "a letter more or less is one typo");
    check(countTypos("abc", "xyz", 2) == 3, "more typos than the limit give limit + 1");
    check(countTypos("", "ab", 2) == 2 && countTypos("", "", 0) == 0, "empty names work");
  }

  void testMisspelled() {
    expect("rtx.fallbackLightMod", Unknown::Misspelled, "rtx.fallbackLightMode");
    expect("rtx.falbackLigthMode", Unknown::Misspelled, "rtx.fallbackLightMode");
    expect("rtx.Enableraytracing", Unknown::Misspelled, "rtx.enableRaytracing");
    expect("RTX.sceneScale", Unknown::Misspelled, "rtx.sceneScale");
    expect("rtz.sceneScale", Unknown::Misspelled, "rtx.sceneScale");
    expect("enableRaytracing", Unknown::Misspelled, "rtx.enableRaytracing");
    expect("rtx.fog.froxelMaxDistance", Unknown::Misspelled, "rtx.volumetrics.froxelMaxDistance");
    expect("rtx.somewhereElse.sameLastPart", Unknown::Misspelled);
    expect("rtx.lamps.enable", Unknown::Misspelled);
    expect("rtx.somethingElseEntirely", Unknown::Misspelled);
  }

  void testRetired() {
    expect("rtx.dlfg.enable", Unknown::Retired);
    expect("rtx.froxelMaxDistance", Unknown::Retired);
    expect("rtx.weather.preset.clear.clear_cloudAnisotropy", Unknown::Retired);
    expect("rtx.weather.preset.partlyCloudy.partlyCloudy_cloudColor", Unknown::Retired);
    expect("rtx.dlfg.enabl", Unknown::Misspelled);
    for (const RetiredNames& group : kRetiredNames) {
      const std::string names = group.names;
      const std::string first = names.substr(0, names.find(' '));
      const std::string last = names.substr(names.rfind(' ') + 1);
      check(isRetired(std::string(group.category) + "." + first), group.category);
      check(isRetired(std::string(group.category) + "." + last), group.category);
    }
  }

  void testIgnored() {
    for (const char* name : { "", "d3d9.maxFrameRate", "dxgi.syncInterval", "dxvk.enableAftermath", "d3d11.samplerAnisotropy",
                              "client.forceWindowed", "server.shutdownTimeout", "logLevel", "rtx.enableGpuCrashState",
                              "rtx.io.enabled", "rtx.d3d9v2.log" }) {
      expect(name, Unknown::Ignored);
    }
  }
}

int main() {
  testTypos();
  testMisspelled();
  testRetired();
  testIgnored();
  if (g_failures != 0) {
    std::printf("%d failures\n", g_failures);
    return -1;
  }
  std::printf("test_option_names: all passed\n");
  return 0;
}

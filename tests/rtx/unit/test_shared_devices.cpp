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
#include <iostream>
#include <memory>

#include "../../test_utils.h"
#include "../../../src/dxvk/dxvk_shared_devices.h"

namespace dxvk {
  // Note: Logger needed by some shared code used in this Unit Test.
  Logger Logger::s_instance("test_shared_devices.log");
}

namespace {
  struct Adapter { };
  using Device = std::shared_ptr<int>;
  using Devices = dxvk::SharedDevices<Device, const Adapter*>;

  void check(bool condition, const char* message) {
    if (!condition) {
      throw dxvk::DxvkError(message);
    }
  }

  void testLastFrontendDropsTheDevice() {
    Devices devices;
    Adapter adapter;
    std::weak_ptr<int> alive;
    {
      const Device device = std::make_shared<int>(1);
      alive = device;
      devices.add(&adapter, device, true);
      check(devices.find(&adapter)->device == device, "the adapter's device must be found");
      check(devices.removeFrontend(device), "the only frontend must be reported as the last one");
      check(devices.find(&adapter) == nullptr, "a device without frontends must not be handed out again");
    }
    check(alive.expired(), "the list must not keep a device without frontends alive");
  }

  // An overlay creates and destroys a second device while the game's device is in use.
  void testShortLivedFrontendKeepsTheDevice() {
    Devices devices;
    Adapter adapter;
    const Device device = std::make_shared<int>(1);
    devices.add(&adapter, device, false);
    ++devices.find(&adapter)->frontendCount;

    check(!devices.removeFrontend(device), "a device with another frontend must stay");
    check(devices.find(&adapter) != nullptr, "a device with a frontend must be found");
    check(devices.removeFrontend(device), "the second frontend must be the last one");
    check(!devices.removeFrontend(device), "a frontend too many must not report the device again");
  }

  // The game destroys its device and creates a new one, ten times.
  void testRecreatedDeviceIsNew() {
    Devices devices;
    Adapter adapter;
    for (int round = 0; round < 10; ++round) {
      const Device device = std::make_shared<int>(round);
      check(devices.find(&adapter) == nullptr, "a recreated device must not find the old one");
      devices.add(&adapter, device, true);
      check(devices.size() == 1, "the old device must be gone");
      check(devices.removeFrontend(device), "every round must end with the last frontend");
    }
    check(devices.size() == 0, "no device may be left");
  }

  void testAdaptersAreSeparate() {
    Devices devices;
    // Members of an array have different addresses.
    const Adapter adapters[2];
    const Device first = std::make_shared<int>(1);
    const Device second = std::make_shared<int>(2);
    devices.add(&adapters[0], first, true);
    devices.add(&adapters[1], second, false);

    check(devices.find(&adapters[1])->device == second, "each adapter must have its own device");
    check(!devices.find(&adapters[1])->rtxInitialized, "each adapter must have its own state");
    check(devices.removeFrontend(first), "the first adapter's frontend must be its last one");
    check(devices.find(&adapters[0]) == nullptr, "the first adapter's device must be gone");
    check(devices.find(&adapters[1])->device == second, "the second adapter's device must stay");
  }
}

int main() {
  try {
    testLastFrontendDropsTheDevice();
    testShortLivedFrontendKeepsTheDevice();
    testRecreatedDeviceIsNew();
    testAdaptersAreSeparate();
  } catch (const dxvk::DxvkError& error) {
    std::cerr << error.message() << std::endl;
    return 1;
  }
  std::cout << "All shared device tests passed" << std::endl;
  return 0;
}

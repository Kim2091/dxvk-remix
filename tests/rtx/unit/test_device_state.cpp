// The states of files that hold resources of the device (rtx_device_state.h).

#include <iostream>
#include <memory>
#include <stdexcept>

#include "../../../src/dxvk/rtx_render/rtx_device_state.h"

namespace {
  void require(bool condition, const char* message) {
    if (!condition) {
      throw std::runtime_error(message);
    }
  }

  struct Readback {
    std::shared_ptr<int> buffer;
    int frames = 3;
  };

  struct Counters {
    std::shared_ptr<int> buffer;
  };
}

int main() {
  try {
    dxvk::DeviceStates::onDestroy();

    const auto device = std::make_shared<int>(0);
    dxvk::deviceState<Readback>().buffer = device;
    dxvk::deviceState<Readback>().frames = 7;
    dxvk::deviceState<Counters>().buffer = device;
    Readback* const first = &dxvk::deviceState<Readback>();
    require(first->frames == 7 && device.use_count() == 3, "A state did not keep its values.");

    dxvk::DeviceStates::onDestroy();
    require(device.use_count() == 1, "A state still held a buffer after the device was destroyed.");
    require(first->frames == 3, "A state did not go back to its first values.");

    // The next device uses the same states.
    require(&dxvk::deviceState<Readback>() == first, "A state moved.");
    dxvk::deviceState<Readback>().buffer = device;
    dxvk::DeviceStates::onDestroy();
    require(device.use_count() == 1, "A state was not reset for the second device.");
    std::cout << "Device state tests passed." << std::endl;
  } catch (const std::exception& error) {
    std::cerr << error.what() << std::endl;
    return 1;
  }
  return 0;
}

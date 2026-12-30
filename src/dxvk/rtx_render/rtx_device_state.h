#pragma once

#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace dxvk {

  // The file-scope states that hold resources of the device (deviceState below).
  class DeviceStates {
  public:
    static void add(std::function<void()> reset) {
      List& states = list();
      std::lock_guard<std::mutex> lock(states.mutex);
      states.resets.push_back(std::move(reset));
    }

    // Lets go of what the states hold. Called by DxvkObjects::onDestroy() once the GPU and the render thread are idle.
    static void onDestroy() {
      List& states = list();
      std::lock_guard<std::mutex> lock(states.mutex);
      for (const std::function<void()>& reset : states.resets) {
        reset();
      }
    }

  private:
    struct List {
      std::mutex mutex;
      std::vector<std::function<void()>> resets;
    };

    // Never freed, so it can be used while the process ends.
    static List& list() {
      static List* pList = new List();
      return *pList;
    }
  };

  // Returns the one state of type T, for code that keeps its state in a file instead of in a common device object.
  // It is set back to T{} when the common objects are destroyed, so no buffer or image outlives its device.
  // It is never freed, because a device that still runs when the process ends has nothing left to free it with.
  template<typename T>
  T& deviceState() {
    static T* pState = [] {
      T* pNew = new T();
      DeviceStates::add([pNew] { *pNew = T {}; });
      return pNew;
    }();
    return *pState;
  }

}

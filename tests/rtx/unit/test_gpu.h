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

#include <windows.h>
#include <tlhelp32.h>

#include <cstdint>
#include <cstdlib>
#include <iostream>

// For unit tests that need a Vulkan device. CI has none, so they are skipped unless DXVK_GPU_TESTS=1 is set.
namespace test_gpu {
  // meson reports a test that ends with this exit code as skipped.
  constexpr int kSkipped = 77;

  inline bool isEnabled() {
    char value[4] = {};
    const DWORD length = GetEnvironmentVariableA("DXVK_GPU_TESTS", value, sizeof(value));
    return length == 1 && value[0] == '1';
  }

  inline int skip() {
    std::cout << "Skipped. Set DXVK_GPU_TESTS=1 to run this test on the GPU." << std::endl;
    return kSkipped;
  }

  // The threads of this process, with those of the driver and the vendor libraries.
  inline uint32_t threadCount() {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
      return 0;
    }

    uint32_t count = 0;
    THREADENTRY32 entry = {};
    entry.dwSize = sizeof(entry);
    for (BOOL found = Thread32First(snapshot, &entry); found; found = Thread32Next(snapshot, &entry)) {
      if (entry.th32OwnerProcessID == GetCurrentProcessId()) {
        ++count;
      }
    }

    CloseHandle(snapshot);
    return count;
  }

  // Returns the positive number in argv[index], or fallback without one.
  inline uint32_t argument(int argc, const char* const* argv, int index, uint32_t fallback) {
    if (index >= argc) {
      return fallback;
    }
    const int value = std::atoi(argv[index]);
    return value > 0 ? uint32_t(value) : fallback;
  }
}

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

// Creates, uses and releases D3D9 devices of the built d3d9.dll in one process, the way a game does that recreates its
// device. The number of threads and the video memory of the process must not grow with every device.
// Arguments: the path of d3d9.dll, the number of devices (default 10), the frames per device (default 60).
// Settings come from an rtx.conf next to the test, for example to run it with the menu open.

#include <cstring>
#include <memory>
#include <optional>
#include <vector>

#include <d3d9.h>
#include <vulkan/vulkan.h>

#include "../../test_utils.h"
#include "test_dll_path.h"
#include "test_gpu.h"

namespace dxvk {
  Logger Logger::s_instance("test_d3d9_device_recreation.log");
}

using namespace dxvk;

namespace {
  constexpr VkDeviceSize kMiB = 1024 * 1024;

  // Threads that the driver and the vendor libraries may keep or start late, over all devices together.
  constexpr uint32_t kThreadTolerance = 4;
  // Memory that the driver may keep for later devices, over all devices together.
  constexpr VkDeviceSize kMemoryTolerance = 64 * kMiB;

  constexpr uint32_t kWidth = 640;
  constexpr uint32_t kHeight = 360;

  void check(bool condition, std::string message) {
    if (!condition) {
      throw DxvkError(std::move(message));
    }
  }

  void checkResult(HRESULT result, const char* call) {
    check(SUCCEEDED(result), str::format(call, " failed: ", uint32_t(result)));
  }

  // Reads the video memory that this process uses, through a Vulkan instance of its own.
  class ProcessMemory {
  public:
    ProcessMemory() {
      const HMODULE module = LoadLibraryA("vulkan-1.dll");
      if (module == nullptr) {
        return;
      }
      const auto getProc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(module, "vkGetInstanceProcAddr"));
      if (getProc == nullptr) {
        return;
      }
      const auto createInstance = reinterpret_cast<PFN_vkCreateInstance>(getProc(nullptr, "vkCreateInstance"));

      VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
      app.apiVersion = VK_API_VERSION_1_1;
      VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
      info.pApplicationInfo = &app;
      if (createInstance == nullptr || createInstance(&info, nullptr, &m_instance) != VK_SUCCESS) {
        return;
      }

      const auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(getProc(m_instance, "vkEnumeratePhysicalDevices"));
      m_getMemory = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties2>(getProc(m_instance, "vkGetPhysicalDeviceMemoryProperties2"));
      uint32_t count = 0;
      enumerate(m_instance, &count, nullptr);
      m_devices.resize(count);
      enumerate(m_instance, &count, m_devices.data());
    }

    // Returns zero when the driver does not report it.
    VkDeviceSize usage() const {
      VkDeviceSize total = 0;
      for (const VkPhysicalDevice device : m_devices) {
        VkPhysicalDeviceMemoryBudgetPropertiesEXT budget = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
        VkPhysicalDeviceMemoryProperties2 properties = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2 };
        properties.pNext = &budget;
        m_getMemory(device, &properties);
        for (uint32_t i = 0; i < properties.memoryProperties.memoryHeapCount; ++i) {
          if ((properties.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0) {
            total += budget.heapUsage[i];
          }
        }
      }
      return total;
    }

  private:
    VkInstance m_instance = VK_NULL_HANDLE;
    PFN_vkGetPhysicalDeviceMemoryProperties2 m_getMemory = nullptr;
    std::vector<VkPhysicalDevice> m_devices;
  };

  // A window with a D3D9 device that draws a lit, textured floor and wall.
  class Game {
  public:
    explicit Game(HMODULE d3d9) {
      using PFN_Direct3DCreate9Ex = HRESULT (WINAPI*)(UINT, IDirect3D9Ex**);
      const auto create = reinterpret_cast<PFN_Direct3DCreate9Ex>(GetProcAddress(d3d9, "Direct3DCreate9Ex"));
      check(create != nullptr, "d3d9.dll has no Direct3DCreate9Ex.");

      m_window = createWindow();
      checkResult(create(D3D_SDK_VERSION, &m_d3d), "Direct3DCreate9Ex");

      D3DPRESENT_PARAMETERS params = presentParameters();
      checkResult(m_d3d->CreateDeviceEx(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, m_window,
        D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &params, nullptr, &m_device), "CreateDeviceEx");

      createResources();
    }

    // Releases everything, and checks that nothing else holds the device.
    void close() {
      m_device->SetTexture(0, nullptr);
      m_device->SetStreamSource(0, nullptr, 0, 0);
      m_vertices->Release();
      m_texture->Release();
      const ULONG deviceReferences = m_device->Release();
      const ULONG d3dReferences = m_d3d->Release();
      DestroyWindow(m_window);
      pumpMessages();
      check(deviceReferences == 0, str::format("The D3D9 device still has ", deviceReferences, " references."));
      check(d3dReferences == 0, str::format("The D3D9 interface still has ", d3dReferences, " references."));
    }

    void reset() {
      D3DPRESENT_PARAMETERS params = presentParameters();
      checkResult(m_device->ResetEx(&params, nullptr), "ResetEx");
    }

    void render(uint32_t frames) {
      for (uint32_t i = 0; i < frames; ++i) {
        pumpMessages();
        drawFrame(m_frame++);
      }
    }

  private:
    struct Vertex {
      float position[3];
      float normal[3];
      float texcoord[2];
    };

    static constexpr DWORD kVertexFormat = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
    static constexpr uint32_t kTriangles = 4;

    static HWND createWindow() {
      static const ATOM windowClass = [] {
        WNDCLASSEXA info = {};
        info.cbSize = sizeof(info);
        info.lpfnWndProc = DefWindowProcA;
        info.hInstance = GetModuleHandleA(nullptr);
        info.lpszClassName = "RemixDeviceRecreationTest";
        return RegisterClassExA(&info);
      }();
      check(windowClass != 0, "The window class could not be registered.");

      const HWND window = CreateWindowExA(0, "RemixDeviceRecreationTest", "Device recreation test", WS_OVERLAPPEDWINDOW,
        0, 0, kWidth, kHeight, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
      check(window != nullptr, "The window could not be created.");
      ShowWindow(window, SW_SHOWNOACTIVATE);
      return window;
    }

    static void pumpMessages() {
      MSG message;
      while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
      }
    }

    D3DPRESENT_PARAMETERS presentParameters() const {
      D3DPRESENT_PARAMETERS params = {};
      params.BackBufferWidth = kWidth;
      params.BackBufferHeight = kHeight;
      params.BackBufferFormat = D3DFMT_X8R8G8B8;
      params.BackBufferCount = 1;
      params.SwapEffect = D3DSWAPEFFECT_DISCARD;
      params.hDeviceWindow = m_window;
      params.Windowed = TRUE;
      params.EnableAutoDepthStencil = TRUE;
      params.AutoDepthStencilFormat = D3DFMT_D24S8;
      params.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
      return params;
    }

    void createResources() {
      constexpr UINT kTextureSize = 512;
      checkResult(m_device->CreateTexture(kTextureSize, kTextureSize, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT,
        &m_texture, nullptr), "CreateTexture");
      D3DLOCKED_RECT locked = {};
      checkResult(m_texture->LockRect(0, &locked, nullptr, 0), "LockRect");
      for (UINT y = 0; y < kTextureSize; ++y) {
        auto* row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(locked.pBits) + size_t(y) * locked.Pitch);
        for (UINT x = 0; x < kTextureSize; ++x) {
          row[x] = ((x / 32 + y / 32) % 2) != 0 ? 0xFFC0C0C0u : 0xFF404040u;
        }
      }
      checkResult(m_texture->UnlockRect(0), "UnlockRect");

      const Vertex vertices[kTriangles * 3] = {
        // The floor
        { { -5.f, 0.f, -5.f }, { 0.f, 1.f, 0.f }, { 0.f, 0.f } },
        { { -5.f, 0.f, 5.f }, { 0.f, 1.f, 0.f }, { 0.f, 1.f } },
        { { 5.f, 0.f, 5.f }, { 0.f, 1.f, 0.f }, { 1.f, 1.f } },
        { { -5.f, 0.f, -5.f }, { 0.f, 1.f, 0.f }, { 0.f, 0.f } },
        { { 5.f, 0.f, 5.f }, { 0.f, 1.f, 0.f }, { 1.f, 1.f } },
        { { 5.f, 0.f, -5.f }, { 0.f, 1.f, 0.f }, { 1.f, 0.f } },
        // The wall
        { { -5.f, 0.f, 5.f }, { 0.f, 0.f, -1.f }, { 0.f, 1.f } },
        { { -5.f, 4.f, 5.f }, { 0.f, 0.f, -1.f }, { 0.f, 0.f } },
        { { 5.f, 4.f, 5.f }, { 0.f, 0.f, -1.f }, { 1.f, 0.f } },
        { { -5.f, 0.f, 5.f }, { 0.f, 0.f, -1.f }, { 0.f, 1.f } },
        { { 5.f, 4.f, 5.f }, { 0.f, 0.f, -1.f }, { 1.f, 0.f } },
        { { 5.f, 0.f, 5.f }, { 0.f, 0.f, -1.f }, { 1.f, 1.f } },
      };
      checkResult(m_device->CreateVertexBuffer(sizeof(vertices), D3DUSAGE_WRITEONLY, kVertexFormat, D3DPOOL_DEFAULT,
        &m_vertices, nullptr), "CreateVertexBuffer");
      void* data = nullptr;
      checkResult(m_vertices->Lock(0, 0, &data, 0), "Lock");
      std::memcpy(data, vertices, sizeof(vertices));
      checkResult(m_vertices->Unlock(), "Unlock");
    }

    void drawFrame(uint32_t frame) {
      D3DMATRIX world = {};
      world._11 = world._22 = world._33 = world._44 = 1.f;

      // The camera moves a little, so that the frames differ.
      D3DMATRIX view = world;
      view._41 = float(frame % 60) * 0.01f;
      view._42 = -1.5f;
      view._43 = 4.f;

      constexpr float kNear = 0.1f;
      constexpr float kFar = 1000.f;
      constexpr float kCotHalfFov = 1.732f;
      D3DMATRIX projection = {};
      projection._11 = kCotHalfFov * float(kHeight) / float(kWidth);
      projection._22 = kCotHalfFov;
      projection._33 = kFar / (kFar - kNear);
      projection._34 = 1.f;
      projection._43 = -kNear * kFar / (kFar - kNear);

      D3DLIGHT9 light = {};
      light.Type = D3DLIGHT_POINT;
      light.Diffuse = { 1.f, 1.f, 1.f, 1.f };
      light.Position = { 0.f, 3.f, 0.f };
      light.Range = 100.f;
      light.Attenuation1 = 0.2f;

      D3DMATERIAL9 material = {};
      material.Diffuse = { 1.f, 1.f, 1.f, 1.f };

      m_device->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF000000u, 1.f, 0);
      checkResult(m_device->BeginScene(), "BeginScene");
      m_device->SetTransform(D3DTS_WORLD, &world);
      m_device->SetTransform(D3DTS_VIEW, &view);
      m_device->SetTransform(D3DTS_PROJECTION, &projection);
      m_device->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
      m_device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
      m_device->SetRenderState(D3DRS_LIGHTING, TRUE);
      m_device->SetLight(0, &light);
      m_device->LightEnable(0, TRUE);
      m_device->SetMaterial(&material);
      m_device->SetTexture(0, m_texture);
      m_device->SetFVF(kVertexFormat);
      m_device->SetStreamSource(0, m_vertices, 0, sizeof(Vertex));
      m_device->DrawPrimitive(D3DPT_TRIANGLELIST, 0, kTriangles);
      checkResult(m_device->EndScene(), "EndScene");
      checkResult(m_device->PresentEx(nullptr, nullptr, nullptr, nullptr, 0), "PresentEx");
    }

    HWND m_window = nullptr;
    IDirect3D9Ex* m_d3d = nullptr;
    IDirect3DDevice9Ex* m_device = nullptr;
    IDirect3DTexture9* m_texture = nullptr;
    IDirect3DVertexBuffer9* m_vertices = nullptr;
    uint32_t m_frame = 0;
  };

  void run(const std::string& d3d9Path, uint32_t deviceCount, uint32_t frames) {
    const HMODULE d3d9 = LoadLibraryA(d3d9Path.c_str());
    check(d3d9 != nullptr, str::format("Unable to load ", d3d9Path));

    const ProcessMemory memory;
    std::optional<uint32_t> firstThreads;
    std::optional<VkDeviceSize> firstUsage;
    bool threadsGrew = false;
    bool memoryGrew = false;

    const auto checkFootprint = [&](const std::string& label, VkDeviceSize usageWithDevice) {
      const uint32_t threads = test_gpu::threadCount();
      const VkDeviceSize usageAtOnce = memory.usage();
      VkDeviceSize usage = usageAtOnce;
      for (uint32_t i = 0; i < 50 && usage > firstUsage.value_or(0) + kMemoryTolerance; ++i) {
        Sleep(100);
        usage = memory.usage();
      }
      std::cout << label << ": " << threads << " threads, " << usage / kMiB << " MiB of video memory ("
                << usageAtOnce / kMiB << " MiB right after the release), " << usageWithDevice / kMiB
                << " MiB while the device existed" << std::endl;

      // The first device starts what the process keeps, such as the driver's own threads.
      if (!firstThreads) {
        firstThreads = threads;
        firstUsage = usage;
        if (usageWithDevice <= usage) {
          std::cout << "The driver does not report this process's video memory, so only the threads are checked." << std::endl;
        }
        return;
      }
      threadsGrew |= threads > *firstThreads + kThreadTolerance;
      memoryGrew |= usage > *firstUsage + kMemoryTolerance;
    };

    for (uint32_t i = 0; i < deviceCount; ++i) {
      Game game(d3d9);
      game.render(frames / 2);
      game.reset();
      game.render(frames - frames / 2);
      const VkDeviceSize usageWithDevice = memory.usage();
      game.close();
      checkFootprint(str::format("After device ", i + 1), usageWithDevice);
    }

    // A game may create the next device before it releases the last one. Both share one Vulkan device then.
    {
      Game first(d3d9);
      first.render(frames / 2);
      Game second(d3d9);
      first.close();
      second.render(frames / 2);
      const VkDeviceSize usageWithDevice = memory.usage();
      second.close();
      checkFootprint("After two overlapping devices", usageWithDevice);
    }

    // Checked last, so that the output shows whether the use grows with every device or only once.
    check(!threadsGrew, "The number of threads grows.");
    check(!memoryGrew, "The video memory in use grows.");
  }
}

int main(int argc, char** argv) {
  if (!test_gpu::isEnabled()) {
    return test_gpu::skip();
  }

  try {
    run(test_dll_path::find(argc, argv, 1, TEST_D3D9_DLL_PATH), test_gpu::argument(argc, argv, 2, 10),
      test_gpu::argument(argc, argv, 3, 60));
  } catch (const DxvkError& e) {
    std::cerr << "FAILED: " << e.message() << std::endl;
    return -1;
  }

  std::cout << "All D3D9 device recreation tests passed" << std::endl;
  return 0;
}

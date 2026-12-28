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

#include <stddef.h>
#include <stdint.h>

// The C header refuses to compile for 32-bit targets, but the bridge client only needs its types.
#if _WIN64 != 1
#define REMIX_ALLOW_X86
#endif
#include <remix/remix_c.h>
#if _WIN64 != 1
#undef REMIX_ALLOW_X86
#endif

// Version rules of the Remix API, shared by the runtime, the bridge client and the unit tests.
// See documentation/RemixSDK.md, "Extensibility", for the rules every API change follows.
namespace remixapi_version {

// Returns true when the runtime can serve a client built against clientVersion.
// A 1.x runtime serves any 1.x client with an older or equal minor version, whatever its patch version.
// It also serves 0.1000.x clients, whose interface table and structs are the same as 1.0's.
// While the major version is 0 the minor version is the compatibility level and the patch version only appends,
// so a client may not be newer than the runtime.
constexpr bool isClientVersionCompatible(uint64_t clientVersion, uint64_t runtimeVersion) {
  if (REMIXAPI_VERSION_GET_MAJOR(runtimeVersion) == 1 &&
      REMIXAPI_VERSION_GET_MAJOR(clientVersion) == 0 &&
      REMIXAPI_VERSION_GET_MINOR(clientVersion) == 1000) {
    return true;
  }
  if (REMIXAPI_VERSION_GET_MAJOR(clientVersion) != REMIXAPI_VERSION_GET_MAJOR(runtimeVersion)) {
    return false;
  }
  if (REMIXAPI_VERSION_GET_MAJOR(runtimeVersion) == 0) {
    return REMIXAPI_VERSION_GET_MINOR(clientVersion) == REMIXAPI_VERSION_GET_MINOR(runtimeVersion) &&
           REMIXAPI_VERSION_GET_PATCH(clientVersion) <= REMIXAPI_VERSION_GET_PATCH(runtimeVersion);
  }
  return REMIXAPI_VERSION_GET_MINOR(clientVersion) <= REMIXAPI_VERSION_GET_MINOR(runtimeVersion);
}

// Returns the size in bytes of the remixapi_Interface prefix that a client of the given version allocates.
// A client newer than the runtime gets the runtime's whole interface.
// Every version that appends a function pointer adds a branch here.
// 0.1000.x and 1.0 share the 41-slot table, 1.1 appends QueryStructSupport and TakeIgnoredStructs,
// 1.2 appends QueryFormatSupport through CreateMeshFromBuffers, 1.3 appends CreateHostBuffer through
// UpdateMeshFromBuffers, 1.4 appends SetSceneConventions through DestroyInstances, and 1.5 appends ImportD3D9Buffer and
// ImportD3D9TextureVNext. 1.6 to 1.8 append no slot (their additions are structs, flags and a format use), 1.9
// appends SetDistortionVolumes, 1.10 to 1.16 append no slot, 1.17 appends DrawParticleBatch, and 1.18 to 1.22 append no slot.
constexpr size_t clientInterfaceSize(uint64_t clientVersion) {
  if (clientVersion < REMIXAPI_VERSION_MAKE(1, 1, 0)) {
    return offsetof(remixapi_Interface, QueryStructSupport);
  }
  if (clientVersion < REMIXAPI_VERSION_MAKE(1, 2, 0)) {
    return offsetof(remixapi_Interface, QueryFormatSupport);
  }
  if (clientVersion < REMIXAPI_VERSION_MAKE(1, 3, 0)) {
    return offsetof(remixapi_Interface, CreateHostBuffer);
  }
  if (clientVersion < REMIXAPI_VERSION_MAKE(1, 4, 0)) {
    return offsetof(remixapi_Interface, SetSceneConventions);
  }
  if (clientVersion < REMIXAPI_VERSION_MAKE(1, 5, 0)) {
    return offsetof(remixapi_Interface, ImportD3D9Buffer);
  }
  if (clientVersion < REMIXAPI_VERSION_MAKE(1, 9, 0)) {
    return offsetof(remixapi_Interface, SetDistortionVolumes);
  }
  if (clientVersion < REMIXAPI_VERSION_MAKE(1, 17, 0)) {
    return offsetof(remixapi_Interface, DrawParticleBatch);
  }
  return sizeof(remixapi_Interface);
}

static_assert(offsetof(remixapi_Interface, QueryStructSupport) == 41 * sizeof(void*), "The 1.0 interface has 41 slots");
static_assert(offsetof(remixapi_Interface, QueryFormatSupport) == 43 * sizeof(void*), "The 1.1 interface has 43 slots");
static_assert(offsetof(remixapi_Interface, CreateHostBuffer) == 48 * sizeof(void*), "The 1.2 interface has 48 slots");
static_assert(offsetof(remixapi_Interface, SetSceneConventions) == 51 * sizeof(void*), "The 1.3 interface has 51 slots");
static_assert(offsetof(remixapi_Interface, ImportD3D9Buffer) == 55 * sizeof(void*), "The 1.4 interface has 55 slots");
static_assert(offsetof(remixapi_Interface, SetDistortionVolumes) == 57 * sizeof(void*), "The 1.5 to 1.8 interface has 57 slots");
static_assert(offsetof(remixapi_Interface, DrawParticleBatch) == 58 * sizeof(void*), "The 1.9 to 1.16 interface has 58 slots");
static_assert(sizeof(remixapi_Interface) == 59 * sizeof(void*), "Add a branch to clientInterfaceSize for the new interface");

}

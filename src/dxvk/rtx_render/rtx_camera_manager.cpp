/*
* Copyright (c) 2022-2024, NVIDIA CORPORATION. All rights reserved.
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
#include <cmath>

#include "rtx_camera_manager.h"

#include "dxvk_device.h"

namespace dxvk {

  namespace {
    // Fields of view closer than this belong to the same camera.
    constexpr float kFallbackFovToleranceRadians = 0.001f;
  }

  CameraManager::CameraManager(DxvkDevice* device) : CommonDeviceObject(device) {
    for (int i = 0; i < CameraType::Count; i++) {
      m_cameras[i].setCameraType(CameraType::Enum(i));
    }
  }

  bool CameraManager::isCameraValid(CameraType::Enum cameraType) const {
    assert(cameraType < CameraType::Enum::Count);
    return accessCamera(*this, cameraType).isValid(m_device->getCurrentFrameId());
  }

  void CameraManager::onFrameEnd() {
    m_lastSetCameraType = CameraType::Unknown;
    m_decompositionCache.clear();
  }

  void CameraManager::applyFrameCamera(CameraType::Enum cameraType, const Matrix4& worldToView, const Matrix4& viewToProjection) {
    const uint32_t frameId = m_device->getCurrentFrameId();
    const DecomposeProjectionParams decomposeProjectionParams = getOrDecomposeProjection(viewToProjection);
    auto& camera = getCamera(cameraType);
    auto cameraSequence = RtCameraSequence::getInstance();
    bool shouldUpdateMainCamera = cameraType == CameraType::Main && camera.getLastUpdateFrame() != frameId;
    bool isPlaying = RtCameraSequence::mode() == RtCameraSequence::Mode::Playback;
    bool isBrowsing = RtCameraSequence::mode() == RtCameraSequence::Mode::Browse;
    bool isCameraCut = false;
    if (isPlaying || isBrowsing) {
      if (shouldUpdateMainCamera) {
        RtCamera::RtCameraSetting setting;
        cameraSequence->getRecord(cameraSequence->currentFrame(), setting);
        isCameraCut = camera.updateFromSetting(frameId, setting, 0);

        if (isPlaying) {
          cameraSequence->goToNextFrame();
        }
      }
    } else {
      isCameraCut = camera.update(
        frameId,
        worldToView,
        viewToProjection,
        decomposeProjectionParams.fov,
        decomposeProjectionParams.aspectRatio,
        decomposeProjectionParams.nearPlane,
        decomposeProjectionParams.farPlane,
        decomposeProjectionParams.isLHS,
        (uint32_t) RtCamera::UpdateFlag::UpdateNormal,
        nullptr,
        cameraType == CameraType::Main ? &m_freeCamera : nullptr
      );
    }


    if (shouldUpdateMainCamera && RtCameraSequence::mode() == RtCameraSequence::Mode::Record) {
      cameraSequence->addRecord(camera.getRecordableSetting());
    }

    // Register camera cut when there are significant interruptions to the view (like changing level, or opening a menu)
    if (isCameraCut && cameraType == CameraType::Main) {
      m_lastCameraCutFrameId = m_device->getCurrentFrameId();
    }
    m_lastSetCameraType = cameraType;
  }

  void CameraManager::holdFallbackCamera(const Matrix4& worldToView, const Matrix4& viewToProjection) {
    m_fallbackWorldToView = worldToView;
    m_fallbackViewToProjection = viewToProjection;
    m_fallbackFov = getOrDecomposeProjection(viewToProjection).fov;
    m_fallbackCameraFrameId = m_device->getCurrentFrameId();
    m_fallbackCameraHeld = true;
  }

  bool CameraManager::takeFallbackCamera(Matrix4& worldToView, Matrix4& viewToProjection) {
    if (!m_fallbackCameraHeld) {
      return false;
    }
    m_fallbackCameraHeld = false;
    // The camera is this frame's, or one that arrived after the previous frame's ray tracing.
    if (m_device->getCurrentFrameId() - m_fallbackCameraFrameId > 1) {
      return false;
    }
    worldToView = m_fallbackWorldToView;
    viewToProjection = m_fallbackViewToProjection;
    return true;
  }

  bool CameraManager::applyHeldFallbackCamera(float drawFov) {
    // A draw with the held camera's field of view is the world camera itself and sets Main as always. A draw with
    // another one, such as a first-person draw, must not become the frame's camera.
    const uint32_t frameId = m_device->getCurrentFrameId();
    if (!m_fallbackCameraHeld || m_fallbackCameraFrameId != frameId || getCamera(CameraType::Main).isValid(frameId) ||
        std::abs(drawFov - m_fallbackFov) < kFallbackFovToleranceRadians) {
      return false;
    }
    m_fallbackCameraHeld = false;
    applyFrameCamera(CameraType::Main, m_fallbackWorldToView, m_fallbackViewToProjection);
    if (m_fallbackAheadLogs < 8) {
      ++m_fallbackAheadLogs;
      Logger::info(str::format("[RTX] Frame ", frameId, ": the host's fallback camera (FOV ", m_fallbackFov,
                               " rad) set the Main camera ahead of a draw camera with FOV ", drawFov,
                               " rad. The first 8 are logged."));
    }
    return true;
  }

  void CameraManager::applyDrawCamera(CameraType::Enum cameraType, const Matrix4& worldToView, const Matrix4& viewToProjection) {
    // Only a Main or view-model draw can find Main unset in a frame that has a held fallback camera.
    if (m_fallbackCameraHeld && (cameraType == CameraType::Main || cameraType == CameraType::ViewModel)) {
      applyHeldFallbackCamera(getOrDecomposeProjection(viewToProjection).fov);
    }
    applyFrameCamera(cameraType, worldToView, viewToProjection);
  }

  bool CameraManager::isCameraCutThisFrame() const {
    return m_lastCameraCutFrameId == m_device->getCurrentFrameId();
  }

  void CameraManager::signalCameraCut() {
    getMainCamera().invalidateViewHistory(m_device->getCurrentFrameId());
  }

  void CameraManager::shiftOrigin(const Vector3d& delta) {
    const uint32_t frameId = m_device->getCurrentFrameId();
    for (RtCamera& camera : m_cameras) {
      camera.shiftOrigin(delta, camera.getLastUpdateFrame() == frameId, m_freeCamera.isPlacedByGameCamera());
    }
    m_freeCamera.shiftOrigin(delta, getMainCamera().getLastUpdateFrame() == frameId);
    if (m_fallbackCameraHeld && m_fallbackCameraFrameId != frameId) {
      Matrix4d viewToWorld = inverse(Matrix4d { m_fallbackWorldToView });
      viewToWorld[3].xyz() += delta;
      m_fallbackWorldToView = Matrix4 { inverse(viewToWorld) };
    }
  }

  void CameraManager::setRenderOrigin(const RenderOrigin& origin) {
    for (RtCamera& camera : m_cameras) {
      camera.setRenderToCacheOffset(origin.renderToCacheOffset());
    }
    m_freeCamera.setWorldOrigin(origin.origin());
  }

  void CameraManager::processExternalCamera(CameraType::Enum type,
                                            const Matrix4& worldToView,
                                            const Matrix4& viewToProjection) {
    processExternalCamera(type, worldToView, viewToProjection, nullptr);
  }

  void CameraManager::processExternalCamera(CameraType::Enum type,
                                            const Matrix4& worldToView,
                                            const Matrix4& viewToProjection,
                                            const Matrix4d* preciseWorldToView) {
    DecomposeProjectionParams decomposeProjectionParams = getOrDecomposeProjection(viewToProjection);

    getCamera(type).update(
      m_device->getCurrentFrameId(),
      worldToView,
      viewToProjection,
      decomposeProjectionParams.fov,
      decomposeProjectionParams.aspectRatio,
      decomposeProjectionParams.nearPlane,
      decomposeProjectionParams.farPlane,
      decomposeProjectionParams.isLHS,
      (uint32_t) RtCamera::UpdateFlag::UpdateNormal,
      preciseWorldToView,
      type == CameraType::Main ? &m_freeCamera : nullptr);
  }

    DecomposeProjectionParams CameraManager::getOrDecomposeProjection(const Matrix4& viewToProjection) {
      XXH64_hash_t projectionHash = XXH64(&viewToProjection, sizeof(viewToProjection), 0);
      auto iter = m_decompositionCache.find(projectionHash);
      if (iter != m_decompositionCache.end()) {
        return iter->second;
      }

      DecomposeProjectionParams decomposeProjectionParams;
      decomposeProjection(viewToProjection, decomposeProjectionParams);
      m_decompositionCache.emplace(projectionHash, decomposeProjectionParams);
      return decomposeProjectionParams;
    }
}  // namespace dxvk

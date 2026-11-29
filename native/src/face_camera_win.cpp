#include "tracking.hpp"

// Windows에는 Vision 같은 OS 얼굴 랜드마크 API가 없어 웹캠 추적은 아직 아이폰 입력으로 대신한다.
namespace studio {
struct FaceCamera::Impl { mutable std::mutex mutex; FaceCameraState state; };
FaceCamera::FaceCamera() : impl_(std::make_shared<Impl>()) {}
FaceCamera::~FaceCamera() = default;
std::vector<CameraDevice> FaceCamera::devices() const { return {}; }
void FaceCamera::start(const std::string&) { std::lock_guard lock(impl_->mutex); impl_->state = {}; impl_->state.error = "Windows판은 아직 웹캠 얼굴 추적을 지원하지 않아요. 아이폰 Kasa Face로 연결해 주세요."; }
void FaceCamera::stop() { std::lock_guard lock(impl_->mutex); impl_->state = {}; }
FaceCameraState FaceCamera::snapshot(bool) const { std::lock_guard lock(impl_->mutex); return impl_->state; }
FaceFrame FaceCamera::analyzeImage(const std::string&) { return {}; }
}

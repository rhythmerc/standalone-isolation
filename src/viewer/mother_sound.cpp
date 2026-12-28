#include "viewer/mother_sound.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

#ifdef __ANDROID__
#include <aaudio/AAudio.h>
#endif

namespace iso {

#ifdef __ANDROID__
struct MotherSound::Device {
    AAudioStream* stream = nullptr;
    explicit Device(MotherSound& of) {
        AAudioStreamBuilder* b;
        if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return;
        AAudioStreamBuilder_setSampleRate(b, kRate), AAudioStreamBuilder_setChannelCount(b, 2), AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY), AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_GAME);
        AAudioStreamBuilder_setDataCallback(b, [](AAudioStream*, void* me, void* to, int32_t frames) -> aaudio_data_callback_result_t {
            static_cast<MotherSound*>(me)->mix(static_cast<float*>(to), frames);
            return AAUDIO_CALLBACK_RESULT_CONTINUE;
        }, &of);
        const aaudio_result_t r = AAudioStreamBuilder_openStream(b, &stream);
        AAudioStreamBuilder_delete(b);
        if (r != AAUDIO_OK) { stream = nullptr, std::printf("mother: no sound (%s)\n", AAudio_convertResultToText(r)); return; }
        AAudioStream_setBufferSizeInFrames(stream, AAudioStream_getFramesPerBurst(stream) * 2);
        const aaudio_result_t s = AAudioStream_requestStart(stream);
        std::printf("mother: sound, %d Hz, bursts of %d (%s)\n", AAudioStream_getSampleRate(stream), AAudioStream_getFramesPerBurst(stream), AAudio_convertResultToText(s));
    }
    ~Device() { if (stream) AAudioStream_requestStop(stream), AAudioStream_close(stream); }
    bool lost() const { return stream && AAudioStream_getState(stream) == AAUDIO_STREAM_STATE_DISCONNECTED; } // (other headphones)
};
#else
struct MotherSound::Device { explicit Device(MotherSound&) {} bool lost() const { return false; } };
#endif

MotherSound::MotherSound(const std::filesystem::path& folder) {
    std::vector<Sound> all;
    uint32_t head[3] = {}; // "KEY3", how many keys, how many large ones; then come the greeting, her start and the rattle
    if (std::ifstream in(folder / "keys.bin", std::ios::binary); in.read(reinterpret_cast<char*>(head), sizeof head) && head[0] == 0x3359454B && head[1] - 1 < 64 && head[2] - 1 < 64) {
        std::vector<uint32_t> sizes(head[1] + head[2] + 3);
        in.read(reinterpret_cast<char*>(sizes.data()), std::streamsize(sizes.size() * 4));
        for (size_t i = 0; in && i < sizes.size() && sizes[i] > 0 && sizes[i] < uint32_t(kRate) * 20; i++) {
            std::vector<int16_t> s(sizes[i]);
            if (!in.read(reinterpret_cast<char*>(s.data()), std::streamsize(s.size() * 2))) break;
            Sound& to = all.emplace_back(s.size());
            std::transform(s.begin(), s.end(), to.begin(), [](int16_t x) { return float(x) / 32768; });
        }
        if (all.size() != sizes.size()) all.clear();
    }
    if (all.empty()) { std::printf("mother: no sounds in %s\n", folder.string().c_str()); return; }
    text_.sound = std::move(all.back()), all.pop_back(), boot_.sound = std::move(all.back()), all.pop_back(), near_ = std::move(all.back()), all.pop_back();
    keys_.assign(all.begin(), all.begin() + head[1]), large_.assign(all.begin() + head[1], all.end());
}
MotherSound::~MotherSound() { device_.reset(); }

void MotherSound::on(bool is) {
    if (!is) device_.reset();
    else if (!device_ || device_->lost()) device_.reset(), device_ = std::make_unique<Device>(*this);
    if (is) return;
    const std::lock_guard hold(lock_);
    voices_.fill({}), boot_.is = text_.is = false, boot_.loud = text_.loud = 0;
}
void MotherSound::begin(const Sound& s, float loud) { // in a voice that is free, or the oldest
    if (!s.empty()) *std::max_element(voices_.begin(), voices_.end(), [](const Voice& a, const Voice& b) { return (a.sound ? a.at : SIZE_MAX) < (b.sound ? b.at : SIZE_MAX); }) = {&s, 0, loud};
}
void MotherSound::enters() { const std::lock_guard hold(lock_); begin(near_, 1); }
void MotherSound::key(bool large) {
    if (device_ && device_->lost()) on(true);
    const std::lock_guard hold(lock_);
    const std::vector<Sound>& all = large ? large_ : keys_;
    if (all.empty()) return;
    turn_ += 1 + (turn_ * 7 + 3) % 5 % std::max<size_t>(all.size() - 1, 1); // (never the same twice)
    begin(all[turn_ % all.size()], 0.88f + 0.04f * float(turn_ % 4));
}
void MotherSound::boots(bool is) {
    const std::lock_guard hold(lock_);
    if (is) boot_.at = 0, boot_.loud = 1;
    boot_.is = is;
}
void MotherSound::prints(bool is) { const std::lock_guard hold(lock_); text_.is = is; }
void MotherSound::mix(float* stereo, int frames) {
    constexpr float kIn = 1 / (0.006f * kRate), kOut = 1 / (0.06f * kRate), kEnds = 1 / (0.25f * kRate);
    const std::lock_guard hold(lock_);
    for (int i = 0; i < frames; i++) {
        float x = 0;
        for (Voice& v : voices_) if (v.sound) { x += (*v.sound)[v.at] * v.loud; if (++v.at >= v.sound->size()) v.sound = nullptr; }
        if (boot_.loud = boot_.is ? 1 : std::max(boot_.loud - kEnds, 0.0f); boot_.loud > 0 && boot_.at < boot_.sound.size()) x += boot_.sound[boot_.at++] * boot_.loud;
        text_.loud = text_.is ? std::min(text_.loud + kIn, 1.0f) : std::max(text_.loud - kOut, 0.0f);
        if (text_.loud > 0 && !text_.sound.empty()) x += text_.sound[text_.at] * text_.loud, text_.at = (text_.at + 1) % text_.sound.size(); // (round and round, and on from where it was)
        stereo[i * 2] = stereo[i * 2 + 1] = x;
    }
}

} // namespace iso

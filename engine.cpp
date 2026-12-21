#include <jni.h>
#include <oboe/Oboe.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <vector>
#include <mutex>
#include <string>
#include "NAM/get_dsp.h"

// Ordem: gate, comp, overdrive, dist, amp, chorus, delay, reverb
// 8 tape delay, 9 multi delay, 10 cloud reverb, 11 NAM
static std::atomic<bool> on[12];
static std::atomic<float> knob[12], knob2[12];
static std::mutex namLock;
static std::unique_ptr<nam::DSP> model;

// Compatível com as duas assinaturas de process() do NAM Core
template <class D> auto runNam(D *d, double *i, double *o, int n, int) -> decltype(d->process(&i, &o, n), void()) { d->process(&i, &o, n); }
template <class D> void runNam(D *d, double *i, double *o, int n, long) { d->process(i, o, n); }

struct Line {
    std::vector<float> b; size_t w = 0;
    void size(size_t n) { b.assign(n, 0.f); w = 0; }
    float read(float d) const {
        float p = w + b.size() - d; size_t i = (size_t)p; float f = p - i;
        return b[i % b.size()] * (1 - f) + b[(i + 1) % b.size()] * f;
    }
    void push(float x) { b[w] = x; w = (w + 1) % b.size(); }
};

struct Engine : oboe::FullDuplexStream {
    std::shared_ptr<oboe::AudioStream> in, out;
    float sr = 48000, env = 0, gate = 0, cenv = 0, hp = 0, lp = 0, dlp = 0, cab1 = 0, cab2 = 0, low = 0, lfo = 0;
    Line chorus, delay, comb[4], ap[2], tape, multi, cloud[4];
    float tlp = 0, clp[4] = {}, wow = 0;
    double nin[512], nout[512];

    float coef(float hz) const { return 1.f - std::exp(-6.2832f * hz / sr); }

    float pre(float x) {
        // Noise gate
        env += (std::fabs(x) - env) * (std::fabs(x) > env ? 0.05f : 0.001f);
        gate += ((env > 0.002f + knob[0] * 0.05f ? 1.f : 0.f) - gate) * 0.005f;
        if (on[0]) x *= gate;
        // Compressor (inspiração: Dyna Comp)
        cenv += (std::fabs(x) - cenv) * (std::fabs(x) > cenv ? 0.01f : 0.0003f);
        if (on[1]) x *= std::pow(std::max(cenv, 0.05f) / 0.2f, -0.7f * knob[1]);
        // Overdrive (inspiração: Tube Screamer): reforço de médios + clip suave
        if (on[2]) {
            hp += (x - hp) * coef(720);
            float y = std::tanh(x + (x - hp) * (3 + knob[2] * 60));
            lp += (y - lp) * coef(3500);
            x = lp * knob2[2];
        }
        // Distortion (inspiração: DS-1 / RAT): clip forte
        if (on[3]) {
            float y = std::max(-0.6f, std::min(0.7f, x * (5 + knob[3] * 150)));
            dlp += (y - dlp) * coef(4000);
            x = dlp * knob2[3];
        }
        // Amp + caixa: saturação, graves e corte de agudos
        if (on[4]) {
            float g = 1 + knob[4] * 8;
            float y = std::tanh(x * g) / std::tanh(g) * 0.7f;
            low += (y - low) * coef(120);
            y += low * 0.5f;
            cab1 += (y - cab1) * coef(4500);
            cab2 += (cab1 - cab2) * coef(4500);
            x = cab2;
        }
        return x;
    }

    float post(float x) {
        // Chorus (inspiração: CE-2)
        lfo += 6.2832f * 0.8f / sr; if (lfo > 6.2832f) lfo -= 6.2832f;
        chorus.push(x);
        if (on[5]) x = (x + chorus.read(sr * (0.012f + 0.004f * knob[5] * std::sin(lfo))) * 0.8f) * 0.6f;
        // Delay (inspiração: analógico), 380 ms
        float d = delay.read(sr * (0.05f + 0.9f * knob2[6]));
        delay.push((on[6] ? x : 0.f) + d * 0.4f);
        if (on[6]) x += d * knob[6];
        // Reverb Schroeder
        float wet = 0;
        for (auto &c : comb) {
            float v = c.read(c.b.size() - 1.f);
            c.push((on[7] ? x : 0.f) + v * 0.8f); wet += v * 0.25f;
        }
        for (auto &a : ap) {
            float v = a.read(a.b.size() - 1.f), y = v - 0.5f * wet;
            a.push(wet + 0.5f * y); wet = y;
        }
        if (on[7]) x += wet * knob[7];
        // Tape delay: repetições escuras com oscilação de fita
        wow += 6.2832f * 1.3f / sr; if (wow > 6.2832f) wow -= 6.2832f;
        float t = tape.read(sr * (0.08f + 0.8f * knob2[8] + 0.002f * std::sin(wow)));
        tlp += (t - tlp) * coef(2500);
        tape.push((on[8] ? x : 0.f) + std::tanh(tlp) * 0.5f);
        if (on[8]) x += tlp * knob[8];
        // Multi delay: três cabeças rítmicas
        float T = sr * (0.1f + 0.8f * knob2[9]);
        float m = multi.read(T), taps = m * 0.5f + multi.read(T * 0.75f) * 0.35f + multi.read(T * 0.5f) * 0.25f;
        multi.push((on[9] ? x : 0.f) + m * 0.35f);
        if (on[9]) x += taps * knob[9];
        // Cloud reverb: cauda longa e amortecida
        float cw = 0, fb = 0.75f + 0.23f * knob2[10];
        for (int k = 0; k < 4; k++) {
            float v = cloud[k].read(cloud[k].b.size() - 1.f - 8 * (1 + std::sin(wow + k)));
            clp[k] += (v - clp[k]) * coef(3500);
            cloud[k].push((on[10] ? x * 0.5f : 0.f) + clp[k] * fb); cw += v * 0.3f;
        }
        if (on[10]) x += cw * knob[10];
        return std::max(-1.f, std::min(1.f, x));
    }

    oboe::DataCallbackResult onBothStreamsReady(const void *i, int ni, void *o, int no) override {
        auto *src = static_cast<const float *>(i);
        auto *dst = static_cast<float *>(o);
        for (int s = 0; s < no; s += 512) {
            int len = std::min(512, no - s);
            for (int n = 0; n < len; n++) nin[n] = pre(s + n < ni ? src[s + n] : 0.f) * (on[11] ? knob[11] * 2 : 1.f);
            std::unique_lock<std::mutex> l(namLock, std::try_to_lock);
            bool use = on[11] && l.owns_lock() && model;
            if (use) runNam(model.get(), nin, nout, len, 0);
            for (int n = 0; n < len; n++) dst[s + n] = post(use ? (float)nout[n] * knob2[11] * 2 : (float)nin[n]);
        }
        return oboe::DataCallbackResult::Continue;
    }

    bool open() {
        oboe::AudioStreamBuilder b;
        b.setDirection(oboe::Direction::Output)->setFormat(oboe::AudioFormat::Float)
         ->setChannelCount(1)->setSampleRate(48000)
         ->setSampleRateConversionQuality(oboe::SampleRateConversionQuality::Medium)->setPerformanceMode(oboe::PerformanceMode::LowLatency)
         ->setSharingMode(oboe::SharingMode::Exclusive)->setDataCallback(this);
        if (b.openStream(out) != oboe::Result::OK) return false;
        sr = out->getSampleRate();
        oboe::AudioStreamBuilder r;
        r.setDirection(oboe::Direction::Input)->setFormat(oboe::AudioFormat::Float)
         ->setChannelCount(1)->setPerformanceMode(oboe::PerformanceMode::LowLatency)
         ->setSharingMode(oboe::SharingMode::Exclusive)->setSampleRate((int)sr)
         ->setInputPreset(oboe::InputPreset::VoicePerformance)
         ->setBufferCapacityInFrames(out->getBufferCapacityInFrames() * 2);
        if (r.openStream(in) != oboe::Result::OK) { out->close(); return false; }
        chorus.size(sr * 0.05f); delay.size(sr);
        const float c[4] = {.0297f, .0371f, .0411f, .0437f};
        for (int k = 0; k < 4; k++) comb[k].size(sr * c[k]);
        ap[0].size(sr * .005f); ap[1].size(sr * .0017f);
        tape.size(sr); multi.size(sr);
        const float cl[4] = {.0531f, .0673f, .0797f, .0919f};
        for (int k = 0; k < 4; k++) cloud[k].size(sr * cl[k]);
        setSharedInputStream(in); setSharedOutputStream(out);
        return start() == oboe::Result::OK;
    }
    void close() { stop(); if (out) out->close(); if (in) in->close(); }
};

static std::unique_ptr<Engine> engine;
static void kill() { if (engine) { engine->close(); engine.reset(); } }

extern "C" {
JNIEXPORT jboolean JNICALL Java_com_pedalbox_MainActivity_loadNam(JNIEnv *env, jobject, jstring p) {
    const char *s = env->GetStringUTFChars(p, nullptr);
    std::string path(s); env->ReleaseStringUTFChars(p, s);
    try {
        auto m = nam::get_dsp(std::filesystem::path(path));
        if (m) m->Reset(48000.0, 512);
        std::lock_guard<std::mutex> l(namLock); model = std::move(m);
        return model != nullptr;
    } catch (...) { return false; }
}
JNIEXPORT jboolean JNICALL Java_com_pedalbox_MainActivity_startAudio(JNIEnv *, jobject) {
    kill(); engine = std::make_unique<Engine>();
    if (engine->open()) return true;
    kill(); return false;
}
JNIEXPORT void JNICALL Java_com_pedalbox_MainActivity_stopAudio(JNIEnv *, jobject) { kill(); }
JNIEXPORT void JNICALL Java_com_pedalbox_MainActivity_setFx(JNIEnv *, jobject, jint i, jboolean e, jfloat v, jfloat v2) {
    on[i] = e; knob[i] = v; knob2[i] = v2;
}
}

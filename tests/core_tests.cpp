// Unit tests for the engine-independent MyVoice core. Run: make test
#include "core/analysis.h"
#include "core/archive.h"
#include "core/dialogue.h"
#include "core/dialogue_profile.h"
#include "core/dsp.h"
#include "core/fft.h"
#include "core/file_utils.h"
#include "core/phoneme_set.h"
#include "core/processing.h"
#include "core/settings.h"
#include "core/singing.h"
#include "core/speech.h"
#include "core/voicebank_store.h"
#include "core/wav.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

using namespace myvoice;
namespace fs = std::filesystem;

namespace
{
int failures = 0;
int checks = 0;

#define CHECK(condition)                                                                           \
    do                                                                                             \
    {                                                                                              \
        ++checks;                                                                                  \
        if (!(condition))                                                                          \
        {                                                                                          \
            ++failures;                                                                            \
            std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);                   \
        }                                                                                          \
    } while (0)

#define CHECK_NEAR(a, b, tolerance)                                                                \
    do                                                                                             \
    {                                                                                              \
        ++checks;                                                                                  \
        const double va = (a);                                                                     \
        const double vb = (b);                                                                     \
        if (!(std::fabs(va - vb) <= (tolerance)))                                                  \
        {                                                                                          \
            ++failures;                                                                            \
            std::printf("  FAILED %s:%d: %s = %g, expected %g +- %g\n", __FILE__, __LINE__, #a, va, \
                        vb, static_cast<double>(tolerance));                                       \
        }                                                                                          \
    } while (0)

std::vector<std::pair<std::string, std::function<void()>>> &Registry()
{
    static std::vector<std::pair<std::string, std::function<void()>>> tests;
    return tests;
}

struct Register
{
    Register(const char *name, std::function<void()> fn)
    {
        Registry().emplace_back(name, std::move(fn));
    }
};

#define TEST(name)                                                                                 \
    void name();                                                                                   \
    Register register_##name(#name, name);                                                         \
    void name()

std::string TempDir(const std::string &name)
{
    const fs::path path = fs::temp_directory_path() / ("myvoice_tests_" + name);
    std::error_code ec;
    fs::remove_all(path, ec);
    fs::create_directories(path);
    return path.string();
}

AudioBuffer Sine(float hz, float seconds, float amplitude, int rate = 48000)
{
    AudioBuffer b;
    b.sampleRate = rate;
    b.samples.resize(static_cast<size_t>(seconds * rate));
    for (size_t i = 0; i < b.samples.size(); ++i)
    {
        b.samples[i] = amplitude * std::sin(2.0f * static_cast<float>(M_PI) * hz * i / rate);
    }
    return b;
}

// Source-filter vowel: glottal pulse train through formant resonators, with optional leading
// fricative noise and silence padding. Good enough to exercise pitch/formant analysis.
AudioBuffer SyntheticSyllable(float f0, float f1, float f2, float vowel_seconds, float fricative_seconds = 0.0f, float pad_seconds = 0.3f, float noise_db = -70.0f, int rate = 48000)
{
    AudioBuffer b;
    b.sampleRate = rate;
    std::mt19937 rng(42);
    std::normal_distribution<float> gauss(0.0f, 1.0f);
    const size_t pad = static_cast<size_t>(pad_seconds * rate);
    const size_t fric = static_cast<size_t>(fricative_seconds * rate);
    const size_t vowel = static_cast<size_t>(vowel_seconds * rate);
    b.samples.assign(pad + fric + vowel + pad, 0.0f);
    std::vector<float> source(vowel, 0.0f);
    double phase = 0.0;
    for (size_t i = 0; i < vowel; ++i)
    {
        phase += f0 / rate;
        if (phase >= 1.0)
        {
            phase -= 1.0;
            source[i] = 1.0f;
        }
    }
    auto resonate = [&](std::vector<float> &x, float f, float bw)
    {
        const double r = std::exp(-M_PI * bw / rate);
        const double c = 2.0 * r * std::cos(2.0 * M_PI * f / rate);
        double y1 = 0.0;
        double y2 = 0.0;
        for (auto &v : x)
        {
            const double y = (1.0 - r) * v + c * y1 - r * r * y2;
            y2 = y1;
            y1 = y;
            v = static_cast<float>(y);
        }
    };
    std::vector<float> a = source;
    resonate(a, f1, 80.0f);
    std::vector<float> c = source;
    resonate(c, f2, 100.0f);
    std::vector<float> d = source;
    resonate(d, 2800.0f, 150.0f);
    std::vector<float> voice(vowel);
    for (size_t i = 0; i < vowel; ++i)
    {
        voice[i] = a[i] + 0.6f * c[i] + 0.2f * d[i];
    }
    AudioBuffer v{voice, rate};
    dsp::NormalizePeak(v, -6.0f);
    dsp::ApplyFades(v, 30.0f, 60.0f);
    for (size_t i = 0; i < vowel; ++i)
    {
        b.samples[pad + fric + i] = v.samples[i];
    }
    if (fric > 0)
    {
        std::vector<float> noise(fric);
        for (auto &n : noise)
        {
            n = gauss(rng) * 0.15f;
        }
        AudioBuffer n{noise, rate};
        dsp::HighPass(n, 4000.0f, 2);
        dsp::ApplyFades(n, 10.0f, 5.0f);
        for (size_t i = 0; i < fric; ++i)
        {
            b.samples[pad + i] = n.samples[i];
        }
    }
    const float noise_amplitude = dsp::DbToLinear(noise_db);
    for (auto &s : b.samples)
    {
        s += gauss(rng) * noise_amplitude;
    }
    return b;
}

float ZeroCrossingHz(const AudioBuffer &b)
{
    int crossings = 0;
    for (size_t i = 1; i < b.samples.size(); ++i)
    {
        if ((b.samples[i - 1] < 0.0f) != (b.samples[i] < 0.0f))
        {
            ++crossings;
        }
    }
    return crossings / 2.0f / static_cast<float>(DurationSeconds(b));
}
TEST(WrongTypedJsonIsRejected)
{
    std::string error;
    CHECK(!VoicebankFromJson(R"({"format":"myvoice-voicebank","formatVersion":1,"name":42,"phonemes":"x"})", &error));
    CHECK(!error.empty());
    error.clear();
    CHECK(!ParsePhonemeSetJson(R"({"id":"x","name":"X","entries":[{"id":5}]})", &error));
    const AppSettings settings = SettingsFromJson(R"({"uiScale":"big","recentVoicebanks":7})");
    CHECK_NEAR(settings.uiScale, AppSettings{}.uiScale, 1e-6);
}

} // namespace

TEST(WavRoundTrip)
{
    const AudioBuffer sine = Sine(440.0f, 0.1f, 0.5f, 44100);
    for (auto format : {WavSampleFormat::Pcm16, WavSampleFormat::Pcm24, WavSampleFormat::Float32})
    {
        const auto bytes = EncodeWav(sine, format);
        auto decoded = DecodeWav(bytes);
        CHECK(decoded.has_value());
        if (!decoded)
        {
            continue;
        }
        CHECK(decoded->sampleRate == 44100);
        CHECK(decoded->samples.size() == sine.samples.size());
        float error = 0.0f;
        for (size_t i = 0; i < sine.samples.size(); ++i)
        {
            error = std::max(error, std::fabs(decoded->samples[i] - sine.samples[i]));
        }
        CHECK(error < (format == WavSampleFormat::Pcm16 ? 1e-4f : 1e-6f));
    }
    std::string error;
    CHECK(!DecodeWav(std::vector<uint8_t>{1, 2, 3}, &error).has_value());
    CHECK(!error.empty());
    StereoBuffer stereo{{0.1f, -0.1f, 0.2f, -0.2f}, 22050};
    auto decoded = DecodeWavStereo(EncodeWav(stereo, WavSampleFormat::Float32));
    CHECK(decoded && decoded->samples.size() == 4 && std::fabs(decoded->samples[1] + 0.1f) < 1e-6f);
}

TEST(FftInverse)
{
    std::vector<std::complex<float>> data(64);
    for (size_t i = 0; i < data.size(); ++i)
    {
        data[i] = std::complex<float>(std::sin(i * 0.3f), 0.0f);
    }
    const auto original = data;
    Fft(data, false);
    Fft(data, true);
    float error = 0.0f;
    for (size_t i = 0; i < data.size(); ++i)
    {
        error = std::max(error, std::abs(data[i] - original[i]));
    }
    CHECK(error < 1e-4f);
}

TEST(ResamplePreservesFrequency)
{
    const AudioBuffer sine = Sine(1000.0f, 0.5f, 0.5f, 48000);
    const AudioBuffer down = dsp::Resample(sine, 16000);
    CHECK(down.sampleRate == 16000);
    CHECK_NEAR(static_cast<double>(down.samples.size()), 8000.0, 2.0);
    CHECK_NEAR(ZeroCrossingHz(down), 1000.0, 10.0);
    CHECK_NEAR(dsp::PeakDb(std::vector<float>(down.samples.begin() + 100, down.samples.end() - 100)), dsp::LinearToDb(0.5f), 0.3);
}

TEST(FiltersAndDc)
{
    AudioBuffer b = Sine(1000.0f, 0.5f, 0.3f);
    for (auto &s : b.samples)
    {
        s += 0.2f;
    }
    const float offset = dsp::RemoveDcOffset(b);
    CHECK_NEAR(offset, 0.2, 0.01);
    AudioBuffer rumble = Sine(20.0f, 1.0f, 0.5f);
    dsp::HighPass(rumble, 80.0f, 2);
    CHECK(dsp::RmsDb(rumble.samples, 24000) < dsp::LinearToDb(0.5f) - 30.0f);
    AudioBuffer hiss = Sine(15000.0f, 0.5f, 0.5f);
    dsp::LowPass(hiss, 3000.0f, 2);
    CHECK(dsp::PeakDb(std::vector<float>(hiss.samples.begin() + 2000, hiss.samples.end())) < -40.0f);
}

TEST(NoiseReductionKeepsVoiceRemovesHiss)
{
    AudioBuffer b = SyntheticSyllable(200.0f, 750.0f, 1300.0f, 0.8f, 0.0f, 0.5f, -45.0f);
    const size_t pad = static_cast<size_t>(0.5f * 48000);
    const float silence_before = dsp::RmsDb(b.samples, 0, pad - 2000);
    const float voice_before = dsp::RmsDb(b.samples, pad + 5000, pad + 30000);
    const auto result = dsp::ReduceNoise(b, 15.0f, 1.5f);
    CHECK(result.applied);
    const float silence_after = dsp::RmsDb(b.samples, 0, pad - 2000);
    const float voice_after = dsp::RmsDb(b.samples, pad + 5000, pad + 30000);
    CHECK(silence_after < silence_before - 8.0f);
    CHECK(std::fabs(voice_after - voice_before) < 2.0f);
}

TEST(ClickRepair)
{
    AudioBuffer b = Sine(300.0f, 0.5f, 0.3f);
    b.samples[12000] = 0.95f;
    b.samples[12001] = -0.9f;
    const int repaired = dsp::ReduceClicks(b, 1.0f);
    CHECK(repaired >= 1);
    CHECK(std::fabs(b.samples[12000]) < 0.4f);
    AudioBuffer clean = Sine(300.0f, 0.5f, 0.3f);
    CHECK(dsp::ReduceClicks(clean, 1.0f) == 0);
}

TEST(TrimAndLoudness)
{
    AudioBuffer b = SyntheticSyllable(180.0f, 500.0f, 1500.0f, 0.6f, 0.0f, 0.8f, -80.0f);
    const auto range = dsp::TrimSilence(b, -40.0f, 50.0f);
    CHECK(range.begin > 30000);
    CHECK_NEAR(DurationSeconds(b), 0.7, 0.12);
    AudioBuffer tone = Sine(1000.0f, 3.0f, 0.1f);
    dsp::NormalizeLoudness(tone, -18.0f, -1.0f);
    CHECK_NEAR(dsp::MeasureLoudness(tone), -18.0, 0.5);
    AudioBuffer loud = Sine(1000.0f, 1.0f, 0.9f);
    dsp::NormalizeLoudness(loud, 0.0f, -1.0f);
    CHECK(dsp::PeakDb(loud.samples) <= -0.99f);
}

TEST(CompressorAndDeEsser)
{
    AudioBuffer b = Sine(500.0f, 0.5f, 0.9f);
    dsp::CompressorSettings settings;
    settings.thresholdDb = -20.0f;
    settings.ratio = 4.0f;
    const float reduction = dsp::Compress(b, settings);
    CHECK(reduction > 6.0f);
    CHECK(dsp::PeakDb(std::vector<float>(b.samples.begin() + 4800, b.samples.end())) < -3.0f);
    AudioBuffer s = Sine(8000.0f, 0.5f, 0.5f);
    const float before = dsp::RmsDb(s.samples);
    dsp::DeEss(s, 6000.0f, -30.0f, 8.0f);
    CHECK(dsp::RmsDb(s.samples) < before - 3.0f);
}

TEST(PitchTracking)
{
    const AudioBuffer b = SyntheticSyllable(220.0f, 750.0f, 1300.0f, 0.6f);
    const auto frames = TrackPitch(b);
    CHECK_NEAR(MedianPitch(frames), 220.0, 4.0);
    const AudioBuffer low = SyntheticSyllable(110.0f, 700.0f, 1200.0f, 0.6f);
    CHECK_NEAR(MedianPitch(TrackPitch(low)), 110.0, 3.0);
}

TEST(VoiceActivity)
{
    VoiceActivityDetector vad;
    std::mt19937 rng(1);
    std::normal_distribution<float> gauss(0.0f, 0.001f);
    std::vector<float> block(480);
    for (int i = 0; i < 50; ++i)
    {
        for (auto &v : block)
        {
            v = gauss(rng);
        }
        vad.Process(block.data(), block.size(), 48000);
    }
    CHECK(!vad.Active());
    const AudioBuffer tone = Sine(200.0f, 0.3f, 0.3f);
    for (size_t i = 0; i + 480 <= tone.samples.size(); i += 480)
    {
        vad.Process(&tone.samples[i], 480, 48000);
    }
    CHECK(vad.Active());
    for (int i = 0; i < 60; ++i)
    {
        for (auto &v : block)
        {
            v = gauss(rng);
        }
        vad.Process(block.data(), block.size(), 48000);
    }
    CHECK(!vad.Active());
}

TEST(FormantsAndPronunciation)
{
    const auto sets = BuiltInPhonemeSets();
    const PhonemeSet &ja = sets[0];
    const AudioBuffer a = SyntheticSyllable(200.0f, 780.0f, 1300.0f, 0.8f);
    const Formants formants = EstimateFormants(a, static_cast<size_t>(0.4f * 48000), static_cast<size_t>(0.9f * 48000));
    CHECK(formants.valid);
    CHECK_NEAR(formants.f1, 780.0, 150.0);
    CHECK_NEAR(formants.f2, 1300.0, 250.0);
    const auto check_a = CheckPronunciation(a, *FindEntry(ja, "a"), ja);
    const auto check_i = CheckPronunciation(a, *FindEntry(ja, "i"), ja);
    CHECK(check_a.confidence > check_i.confidence);
    CHECK(check_a.closestVowel == "a");
    const AudioBuffer i = SyntheticSyllable(200.0f, 300.0f, 2300.0f, 0.8f);
    CHECK(CheckPronunciation(i, *FindEntry(ja, "i"), ja).confidence > CheckPronunciation(i, *FindEntry(ja, "o"), ja).confidence);
    const AudioBuffer sa = SyntheticSyllable(200.0f, 780.0f, 1300.0f, 0.6f, 0.12f);
    const auto check_sa = CheckPronunciation(sa, *FindEntry(ja, "sa"), ja);
    CHECK(check_sa.consonantConfidence >= 0.6f);
    const auto check_a_with_s = CheckPronunciation(sa, *FindEntry(ja, "a"), ja);
    CHECK(check_a_with_s.consonantConfidence < 0.5f);
}

TEST(QualityReportChecks)
{
    const auto sets = BuiltInPhonemeSets();
    AnalysisOptions options;
    options.phonemeSet = &sets[0];
    options.entry = FindEntry(sets[0], "a");
    const AudioBuffer good = SyntheticSyllable(200.0f, 780.0f, 1300.0f, 0.8f);
    const QualityReport report = AnalyzeRecording(good, options);
    CHECK(report.voiceDetected);
    CHECK(report.verdict == Verdict::Accepted);
    CHECK(report.score >= 70);
    AudioBuffer silent;
    silent.samples.assign(48000, 0.0f);
    const QualityReport empty = AnalyzeRecording(silent, options);
    CHECK(!empty.voiceDetected);
    CHECK(empty.verdict == Verdict::Rejected);
    AudioBuffer clipped = good;
    for (auto &s : clipped.samples)
    {
        s = std::clamp(s * 6.0f, -1.0f, 1.0f);
    }
    const QualityReport clip = AnalyzeRecording(clipped, options);
    CHECK(clip.clippedSamples > 20);
    CHECK(clip.verdict == Verdict::Rejected);
    AudioBuffer quiet = good;
    dsp::ApplyGain(quiet.samples, -32.0f);
    const QualityReport q = AnalyzeRecording(quiet, options);
    bool too_quiet = false;
    for (const auto &issue : q.issues)
    {
        too_quiet |= issue.code == "too_quiet";
    }
    CHECK(too_quiet);
    AudioBuffer cut(good);
    cut.samples.erase(cut.samples.begin(), cut.samples.begin() + static_cast<long>(0.45f * 48000));
    CHECK(AnalyzeRecording(cut, options).cutOffStart);
}

TEST(ProcessingPipeline)
{
    const auto sets = BuiltInPhonemeSets();
    AnalysisOptions options;
    options.phonemeSet = &sets[0];
    options.entry = FindEntry(sets[0], "a");
    AudioBuffer noisy = SyntheticSyllable(200.0f, 780.0f, 1300.0f, 0.8f, 0.0f, 0.6f, -50.0f);
    dsp::ApplyGain(noisy.samples, -12.0f);
    for (auto &s : noisy.samples)
    {
        s += 0.05f;
    }
    const ProcessingResult result = ProcessRecording(noisy, ProcessingSettings{}, options, 44100);
    CHECK(result.audio.sampleRate == 44100);
    CHECK(DurationSeconds(result.audio) < DurationSeconds(noisy) - 0.5);
    CHECK_NEAR(dsp::MeasureLoudness(result.audio), -18.0, 1.5);
    CHECK(dsp::PeakDb(result.audio.samples) <= -0.9f);
    CHECK(result.after.noiseFloorDb < result.before.noiseFloorDb);
    CHECK(!result.steps.empty());
    CHECK(result.timing.sustainEndMs > result.timing.sustainStartMs);
    CHECK(result.timing.endMs > result.timing.offsetMs);
    for (const auto &preset : ProcessingPresets())
    {
        const auto r = ProcessRecording(noisy, preset.settings, options, 0);
        CHECK(!r.audio.samples.empty());
    }
    nlohmann::json j = ProcessingSettings{};
    CHECK(j.get<ProcessingSettings>().targetLufs == ProcessingSettings{}.targetLufs);
}

TEST(PhonemeSets)
{
    const auto sets = BuiltInPhonemeSets();
    CHECK(sets.size() == 4);
    CHECK(sets[0].entries.size() == 46);
    CHECK(sets[1].entries.size() > 90);
    CHECK(FindEntry(sets[0], "shi") && FindEntry(sets[0], "shi")->consonantClass == ConsonantClass::Fricative);
    CHECK(FindEntry(sets[0], "n") && FindEntry(sets[0], "n")->kind == PhonemeKind::Consonant);
    for (const auto &set : sets)
    {
        for (const auto &entry : set.entries)
        {
            CHECK(!entry.guide.empty());
            CHECK(entry.vowel.empty() || entry.kind == PhonemeKind::Consonant || FindVowelTarget(set, entry.vowel));
        }
    }
    const auto parsed = ParsePhonemeSetJson(PhonemeSetToJson(sets[2]), nullptr);
    CHECK(parsed && parsed->entries.size() == sets[2].entries.size());
    const auto loaded = LoadPhonemeSets({std::string(MYVOICE_RESOURCE_DIR) + "/phonemes"});
    bool quick = false;
    for (const auto &set : loaded)
    {
        quick |= set.id == "quick-start-vowels" && set.entries.size() == 5;
    }
    CHECK(quick);
    std::string error;
    CHECK(!ParsePhonemeSetJson("{\"id\":\"x\"}", &error));
}

TEST(ZipArchive)
{
    std::vector<ArchiveEntry> entries{{"a/b.txt", {'h', 'i'}}, {"c.bin", {0, 1, 2, 255}}};
    const auto zip = WriteZip(entries);
    auto read = ReadZip(zip, nullptr);
    CHECK(read && read->size() == 2 && (*read)[1].data[3] == 255);
    auto corrupted = zip;
    corrupted[37] ^= 0xff;
    std::string error;
    CHECK(!ReadZip(corrupted, &error));
    const std::string dir = TempDir("zip");
    CHECK(!ExtractArchive({{"../evil.txt", {1}}}, dir, &error));
    CHECK(ExtractArchive(entries, dir, &error));
    CHECK(FileExists(dir + "/a/b.txt"));
}

TEST(VoicebankLifecycle)
{
    const std::string root = TempDir("banks");
    VoicebankStore store(root);
    const auto sets = LoadPhonemeSets({std::string(MYVOICE_RESOURCE_DIR) + "/phonemes"});
    PhonemeSet quick;
    for (const auto &set : sets)
    {
        if (set.id == "quick-start-vowels")
        {
            quick = set;
        }
    }
    NewVoicebankInfo info;
    info.name = "Test Voice";
    info.creator = "Tester";
    info.phonemeSet = quick;
    std::string error;
    auto bank = store.Create(info, &error);
    CHECK(bank.has_value());
    if (!bank)
    {
        std::printf("  %s\n", error.c_str());
        return;
    }
    CHECK(FileExists(bank->directory + "/recordings/raw"));
    CHECK(FileExists(bank->directory + "/metadata"));
    const std::map<std::string, std::pair<float, float>> formants = {{"a", {780, 1300}}, {"i", {300, 2300}}, {"u", {350, 1400}}, {"e", {480, 1950}}, {"o", {480, 880}}};
    for (const auto &entry : quick.entries)
    {
        const auto f = formants.at(entry.id);
        const AudioBuffer raw = SyntheticSyllable(200.0f, f.first, f.second, 0.8f, 0.0f, 0.4f, -65.0f);
        const PreparedTake prepared = PrepareTake(raw, entry, bank->phonemeSet, bank->processing, bank->sampleRate);
        const CommitResult commit = CommitTake(*bank, prepared, "test-mic");
        CHECK(commit.ok);
    }
    CHECK(store.Save(*bank));
    const Completion completion = ComputeCompletion(*bank);
    CHECK(completion.total == 5);
    CHECK(completion.approved + completion.needsReview == 5);
    const SampleTake *take = SelectedTake(*bank, "a");
    CHECK(take && FileExists(AbsolutePath(*bank, take->processedFile)) && FileExists(AbsolutePath(*bank, take->rawFile)));
    CHECK(take && take->sampleRate == 48000);
    CHECK(take && take->meanPitchHz > 180.0f && take->meanPitchHz < 220.0f);
    for (const auto &entry : quick.entries)
    {
        if (StatusOf(*bank, entry.id) != PhonemeStatus::Approved)
        {
            ApproveTake(*bank, entry.id, SelectedTake(*bank, entry.id)->id, true);
        }
    }
    CHECK(ComputeCompletion(*bank).approved == 5);
    CHECK(NextIncompleteIndex(*bank) == -1);
    CHECK(store.Save(*bank));

    auto loaded = store.Load(bank->directory, &error);
    CHECK(loaded && loaded->phonemes.size() == 5 && loaded->name == "Test Voice");
    CHECK(loaded && ComputeCompletion(*loaded).approved == 5);
    CHECK(loaded && loaded->voice.medianPitchHz > 150.0f);

    ProcessingSettings gentle = PresetSettings("gentle");
    auto reprocess = PrepareReprocess(*loaded, "a", SelectedTake(*loaded, "a")->id, gentle, &error);
    CHECK(reprocess.has_value());
    CHECK(reprocess && CommitReprocess(*loaded, *reprocess).ok);
    CHECK(SelectedTake(*loaded, "a")->processing.preset == "gentle");

    const std::string oto = BuildOtoIni(*loaded);
    CHECK(oto.find("=a,") != std::string::npos);

    auto zip = store.Export(*loaded, &error);
    CHECK(zip.has_value());
    auto imported_dir = store.Import(*zip, &error);
    CHECK(imported_dir.has_value());
    auto imported = imported_dir ? store.Load(*imported_dir, &error) : std::nullopt;
    CHECK(imported && imported->phonemes.size() == 5 && FileExists(AbsolutePath(*imported, SelectedTake(*imported, "o")->processedFile)));

    auto renamed = store.Rename(*loaded, "Renamed Voice", &error);
    CHECK(renamed && FileExists(*renamed + "/voicebank.json"));
    auto copy = store.Duplicate(*renamed, "Copy Voice", &error);
    CHECK(copy.has_value());
    CHECK(store.List().size() == 3);

    // Corrupt voicebank.json: loading falls back to the .bak copy.
    WriteFileAtomic(*renamed + "/voicebank.json", std::string("{broken"));
    bool recovered = false;
    auto fallback = store.Load(*renamed, &error, &recovered);
    CHECK(fallback.has_value());
    CHECK(recovered);

    // Orphaned raw take (crash before the bank was saved) is re-attached on load.
    WriteWavFile(*copy + "/recordings/raw/u__orphan1.wav", Sine(200.0f, 0.5f, 0.3f), WavSampleFormat::Float32);
    auto with_orphan = store.Load(*copy, &error, &recovered);
    CHECK(with_orphan && recovered && with_orphan->phonemes["u"].takes.size() == 2);

    CHECK(DeleteTake(*with_orphan, "u", "orphan1"));
    CHECK(!FileExists(*copy + "/recordings/raw/u__orphan1.wav"));
    CHECK(store.Delete(*copy, &error));
    CHECK(!FileExists(*copy));
    CHECK(!store.Delete("/tmp", &error));
}

TEST(DialogueRendering)
{
    CHECK(DialoguePresets().size() == 13);
    const AudioBuffer raw = SyntheticSyllable(220.0f, 780.0f, 1300.0f, 0.4f, 0.0f, 0.3f, -60.0f);
    const AudioBuffer sample = PrepareDialogueSample(raw);
    CHECK(DurationSeconds(sample) < DurationSeconds(raw));
    for (const auto &preset : DialoguePresets())
    {
        const StereoBuffer blip = RenderBlip(sample, preset.settings, {}, 48000);
        CHECK(!blip.samples.empty());
        CHECK(dsp::PeakLinear(blip.samples) > 0.01f);
        CHECK(dsp::PeakLinear(blip.samples) <= 1.0f);
    }
    DialogueVoiceSettings settings = *DialoguePresetSettings("classic_rpg");
    settings.charactersPerBlip = 1;
    const auto render = RenderDialogue(sample, settings, "Hi, you!", 48000);
    CHECK(render.events.size() == 8);
    int blips = 0;
    for (const auto &e : render.events)
    {
        blips += e.blip ? 1 : 0;
    }
    CHECK(blips == 5);
    CHECK(render.durationSeconds > 8.0f / settings.charactersPerSecond + settings.commaPauseMs / 1000.0f);
    CHECK(render.events[3].timeSeconds > render.events[2].timeSeconds + settings.commaPauseMs / 1000.0f);
    CHECK(ClassifyCharacter('a') == CharacterClass::Vowel && ClassifyCharacter('k') == CharacterClass::Consonant && ClassifyCharacter('?') == CharacterClass::SentenceEnd);
    CHECK(RenderVariations(sample, settings, 6, 44100).size() == 6);
    nlohmann::json j = settings;
    CHECK(j.get<DialogueVoiceSettings>().charactersPerSecond == settings.charactersPerSecond);
}

TEST(DialogueProfiles)
{
    const std::string root = TempDir("profiles");
    DialogueProfileStore store(root);
    std::string error;
    const AudioBuffer raw = SyntheticSyllable(220.0f, 780.0f, 1300.0f, 0.4f);
    auto profile = store.Create("Shopkeeper", raw, "deep_monster", &error);
    CHECK(profile.has_value());
    if (!profile)
    {
        return;
    }
    CHECK(profile->settings.presetId == "deep_monster");
    CHECK(store.LoadProcessedSample(*profile).has_value());
    profile->settings.pitchSemitones = -4.0f;
    CHECK(store.Save(*profile));
    CHECK(store.SavePreset(*profile, "Grumpy"));
    CHECK(store.ListPresets(*profile).size() == 1);
    auto preset = store.LoadPreset(*profile, "grumpy");
    CHECK(preset && preset->pitchSemitones == -4.0f);
    auto zip = store.Export(*profile, 4, &error);
    CHECK(zip.has_value());
    auto entries = ReadZip(*zip, nullptr);
    int wavs = 0;
    bool config = false;
    for (const auto &entry : *entries)
    {
        wavs += entry.path.find("blips/") != std::string::npos ? 1 : 0;
        config |= entry.path.find("game_config.json") != std::string::npos;
    }
    CHECK(wavs == 4 && config);
    auto imported = store.Import(*zip, &error);
    CHECK(imported.has_value());
    CHECK(store.List().size() == 2);
    auto loaded = store.Load(*imported, &error);
    CHECK(loaded && loaded->settings.pitchSemitones == -4.0f);
    CHECK(store.Delete(*imported, &error));
}

TEST(SingingPreview)
{
    CHECK(NoteNameToMidi("A4") == 69);
    CHECK(NoteNameToMidi("C#5") == 73);
    CHECK(!NoteNameToMidi("H2").has_value());
    CHECK(MidiToNoteName(60) == "C4");
    std::vector<std::string> errors;
    const auto notes = ParseScore("ka C4 1\n- - 0.5\nra E4 2\n# comment\nxx Q9 1\n", &errors);
    CHECK(notes.size() == 3 && notes[1].lyric == "-" && notes[2].midiNote == 64);
    CHECK(errors.size() == 1);
    const auto sets = BuiltInPhonemeSets();
    std::vector<std::string> unknown;
    const auto phonemes = LyricsToPhonemes("sakura shi", sets[0], &unknown);
    CHECK(phonemes.size() == 4 && phonemes[0] == "sa" && phonemes[1] == "ku" && phonemes[3] == "shi");
    CHECK(unknown.empty());

    SingingSample sample;
    sample.audio = SyntheticSyllable(200.0f, 780.0f, 1300.0f, 0.8f, 0.0f, 0.1f);
    sample.pitch = TrackPitch(sample.audio);
    sample.timing = EstimateTiming(sample.audio, FindEntry(sets[0], "a"));
    SingingSettings settings;
    settings.vibratoDepthCents = 0.0f;
    settings.portamentoMs = 0.0f;
    const std::vector<SingingNote> score{{"a", 57, 2.0f, 1.0f}, {"a", 64, 2.0f, 1.0f}, {"zz", 60, 1.0f, 1.0f}};
    const auto render = RenderSinging(score, settings, [&](const std::string &id) -> const SingingSample * { return id == "a" ? &sample : nullptr; }, 48000);
    CHECK(!render.audio.samples.empty());
    CHECK(render.warnings.size() == 1);
    const double beat = 60.0 / settings.tempoBpm;
    AudioBuffer first;
    first.sampleRate = 48000;
    const size_t a0 = static_cast<size_t>((render.noteStartSeconds[0] + 0.3) * 48000);
    first.samples.assign(render.audio.samples.begin() + a0, render.audio.samples.begin() + a0 + static_cast<size_t>(beat * 48000));
    CHECK_NEAR(MedianPitch(TrackPitch(first)), MidiToHz(57), 8.0);
    AudioBuffer second;
    second.sampleRate = 48000;
    const size_t b0 = static_cast<size_t>((render.noteStartSeconds[1] + 0.3) * 48000);
    second.samples.assign(render.audio.samples.begin() + b0, render.audio.samples.begin() + b0 + static_cast<size_t>(beat * 48000));
    CHECK_NEAR(MedianPitch(TrackPitch(second)), MidiToHz(64), 10.0);
}

TEST(SpeakingPreview)
{
    const auto sets = BuiltInPhonemeSets();
    const PhonemeSet &ja = sets[0];
    const auto plan = PlanSpeech("Konnichiwa, kitte kudasai... sore wa nan ka?", ja, 1.0f);
    std::vector<std::string> ids;
    for (const auto &s : plan.syllables)
    {
        ids.push_back(s.phoneme);
    }
    // "da" is not in the basic set; the doubled "tt" becomes a short stop, not an unknown letter.
    CHECK(plan.unknown.size() == 1 && plan.unknown[0] == "d");
    CHECK(ids.size() >= 5 && ids[0] == "ko" && ids[1] == "n" && ids[2] == "ni" && ids[3] == "chi" && ids[4] == "wa");
    CHECK(plan.syllables[0].wordStart && !plan.syllables[1].wordStart);
    CHECK(plan.syllables[4].phraseEnd && plan.syllables[4].pauseAfterSeconds > 0.1f);
    CHECK(plan.syllables[5].phoneme == "ki" && plan.syllables[5].pauseAfterSeconds > 0.0f && plan.syllables[5].pauseAfterSeconds < 0.1f);
    const auto &last = plan.syllables.back();
    CHECK(last.phoneme == "ka" && last.phraseEnd);
    CHECK(last.endSemitones > last.startSemitones + 2.0f); // question rises
    const auto statement = PlanSpeech("sakura.", ja, 1.0f);
    CHECK(statement.syllables.back().endSemitones < statement.syllables.back().startSemitones); // statement falls
    CHECK(statement.syllables.front().startSemitones > statement.syllables.back().startSemitones); // declination
    const auto flat = PlanSpeech("sakura sakura", ja, 0.0f);
    for (const auto &s : flat.syllables)
    {
        CHECK_NEAR(s.startSemitones, 0.0, 1e-4);
    }
    CHECK(PlanSpeech("\xE2\x80\x9Csa\xE2\x80\x9D \xC3\xA9", ja, 1.0f).unknown == std::vector<std::string>{"\xC3\xA9"});

    SingingSample sample;
    sample.audio = SyntheticSyllable(200.0f, 780.0f, 1300.0f, 0.8f, 0.0f, 0.1f);
    sample.pitch = TrackPitch(sample.audio);
    sample.timing = EstimateTiming(sample.audio, FindEntry(ja, "a"));
    CHECK_NEAR(NaturalSpeakingPitch({&sample}), 200.0, 8.0);
    CHECK(NaturalSpeakingPitch({}, 123.0f) == 123.0f);

    SpeechSettings settings;
    settings.expressiveness = 0.0f;
    const auto speech = PlanSpeech("a a a a. aa", ja, 0.0f);
    const auto render = RenderSpeech(speech, settings, 200.0f, [&](const std::string &id) -> const SingingSample * { return id == "a" ? &sample : nullptr; }, 48000);
    CHECK(!render.audio.samples.empty() && render.warnings.empty());
    CHECK(render.noteStartSeconds.size() == 6);
    // Syllables are short (speech, not notes) and the full stop adds a pause.
    CHECK(render.noteStartSeconds[1] - render.noteStartSeconds[0] < 0.25f);
    CHECK(render.noteStartSeconds[4] - render.noteStartSeconds[3] > 0.5f);
    AudioBuffer middle;
    middle.sampleRate = 48000;
    const size_t m0 = static_cast<size_t>(render.noteStartSeconds[0] * 48000);
    middle.samples.assign(render.audio.samples.begin() + m0, render.audio.samples.begin() + static_cast<size_t>(render.noteStartSeconds[3] * 48000));
    CHECK_NEAR(MedianPitch(TrackPitch(middle)), 200.0, 10.0); // monotone at the natural pitch
    settings.speed = 2.0f;
    const auto fast = RenderSpeech(speech, settings, 200.0f, [&](const std::string &id) -> const SingingSample * { return id == "a" ? &sample : nullptr; }, 48000);
    CHECK(fast.audio.samples.size() < render.audio.samples.size());
    const auto missing = RenderSpeech(PlanSpeech("ka ka", ja, 1.0f), settings, 200.0f, [](const std::string &) -> const SingingSample * { return nullptr; }, 48000);
    CHECK(missing.warnings.size() == 1);
}

TEST(TypedSyllablesMatchEveryBuiltInSet)
{
    for (const auto &set : BuiltInPhonemeSets())
    {
        // Every entry can be typed and read back as itself, alone and inside a generated example.
        std::vector<std::string> ids;
        for (const auto &entry : set.entries)
        {
            const std::string spelling = TypeableSpelling(entry, set);
            size_t length = 0;
            CHECK(LongestPhonemeAt(spelling, 0, set, &length) == entry.id && length == spelling.size());
            ids.push_back(entry.id);
        }
        const auto plan = PlanSpeech(ExampleFromPhonemes(set, ids, true, ids.size()), set, 1.0f);
        CHECK(plan.unknown.empty());
        CHECK(plan.syllables.size() == ids.size());
        for (size_t i = 0; i < plan.syllables.size() && i < ids.size(); ++i)
        {
            CHECK(plan.syllables[i].phoneme == ids[i]);
        }
        std::vector<std::string> unknown;
        CHECK(LyricsToPhonemes(ExampleFromPhonemes(set, ids, false, 6), set, &unknown).size() == 6 && unknown.empty());
    }
    const auto sets = BuiltInPhonemeSets();
    const PhonemeSet *en = nullptr;
    for (const auto &set : sets)
    {
        if (set.id == "en-cv-basic")
        {
            en = &set;
        }
    }
    CHECK(en != nullptr);
    if (en)
    {
        // English ids contain '_' ("s_iy"); the readable spellings must work.
        const auto plan = PlanSpeech("hee! doo yoo see mee? nah, noo. haa", *en, 1.0f);
        CHECK(plan.unknown.empty());
        CHECK(plan.syllables.size() == 8 && plan.syllables[0].phoneme == "h_iy" && plan.syllables[3].phoneme == "s_iy" && plan.syllables[7].phoneme == "h_aa");
        CHECK(LongestPhonemeAt("ay", 0, *en) == "ay"); // an exact id beats another entry's display ("ey" shows as AY)
    }
    CHECK(ExampleFromPhonemes(sets[0], {}, true).empty());
}

TEST(AutoSaveThresholds)
{
    QualityReport good;
    good.voiceDetected = true;
    good.score = 92;
    good.verdict = Verdict::Accepted;
    good.pronunciation.evaluated = true;
    good.pronunciation.confidence = 0.8f;
    AutoSavePolicy policy;
    CHECK(DecideAutoSave(good, policy).save);

    QualityReport low = good;
    low.score = 74;
    low.verdict = Verdict::Accepted;
    const auto decision = DecideAutoSave(low, policy);
    CHECK(!decision.save && decision.reason.find("74%") != std::string::npos);
    policy.minQualityPercent = 70;
    CHECK(DecideAutoSave(low, policy).save);

    QualityReport mumbled = good;
    mumbled.pronunciation.confidence = 0.45f;
    CHECK(!DecideAutoSave(mumbled, policy).save);
    mumbled.pronunciation.evaluated = false; // vowels-only checks may be skipped
    CHECK(DecideAutoSave(mumbled, policy).save);

    QualityReport clipped = good;
    clipped.issues.push_back({IssueSeverity::Error, "clipping", "Clipping."});
    CHECK(!DecideAutoSave(clipped, policy).save);
    QualityReport cut = good;
    cut.cutOffEnd = true;
    CHECK(!DecideAutoSave(cut, policy).save);
    QualityReport rejected = good;
    rejected.verdict = Verdict::Rejected;
    CHECK(!DecideAutoSave(rejected, policy).save);
    QualityReport silent = good;
    silent.voiceDetected = false;
    CHECK(!DecideAutoSave(silent, policy).save);

    // A real recording: a clean synthetic vowel passes, a heavily clipped one does not.
    const auto sets = BuiltInPhonemeSets();
    AnalysisOptions options;
    options.entry = FindEntry(sets[0], "a");
    options.phonemeSet = &sets[0];
    AudioBuffer clean = SyntheticSyllable(200.0f, 780.0f, 1300.0f, 0.8f);
    const QualityReport clean_report = AnalyzeRecording(clean, options);
    AudioBuffer loud = clean;
    for (auto &x : loud.samples)
    {
        x = std::clamp(x * 40.0f, -1.0f, 1.0f);
    }
    CHECK(!DecideAutoSave(AnalyzeRecording(loud, options), AutoSavePolicy{}).save);
    CHECK(DecideAutoSave(clean_report, AutoSavePolicy{clean_report.score, 0}).save || clean_report.verdict != Verdict::Accepted);
}

TEST(SettingsRoundTrip)
{
    AppSettings settings;
    settings.inputDevice = "USB Mic";
    settings.autoRecordMode = true;
    settings.autoSaveMinQuality = 85;
    settings.autoSaveTakes = false;
    PushRecent(settings, "/a");
    PushRecent(settings, "/b");
    PushRecent(settings, "/a");
    const AppSettings loaded = SettingsFromJson(SettingsToJson(settings));
    CHECK(loaded.inputDevice == "USB Mic");
    CHECK(loaded.autoRecordMode);
    CHECK(loaded.autoSaveMinQuality == 85 && !loaded.autoSaveTakes && loaded.autoSaveMinPronunciation == 60);
    CHECK(loaded.recentVoicebanks.size() == 2 && loaded.recentVoicebanks[0] == "/a");
    CHECK(SettingsFromJson("garbage").inputDevice.empty());
}

int main()
{
    for (const auto &[name, fn] : Registry())
    {
        const int before = failures;
        fn();
        std::printf("%s %s\n", failures == before ? "[ OK ]" : "[FAIL]", name.c_str());
    }
    std::printf("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

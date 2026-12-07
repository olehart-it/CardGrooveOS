#include "storage/Storage.hpp"
#include "audio/SampleManager.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <iostream>
#include <string>

FakeSD SD;
using namespace groove;

int main(int argc, char** argv) {
    assert(argc == 3);
    SD.root = argv[1];
    assert(std::filesystem::create_directory(SD.root));
    std::ofstream(SD.root + "/launcher.conf") << "sentinel";
    assert(createDirectories() && createDirectories());
    assert(SD.exists(kRecordings) && SD.exists(kSamples) && SD.exists(kExports));
    assert(SD.exists("/CardGroove/Config"));

    char first[kPathSize], second[kPathSize], target[kPathSize];
    assert(uniquePath(kRecordings, "REC_0001", ".wav", first));
    assert(std::string(first) == "/CardGroove/Recordings/REC_0001.wav");
    std::array<int16_t, 1000> pcm{};
    for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = i * 10;
    assert(saveWave(first, pcm.data() + 100, 800, 16000, 4096));
    assert(!saveWave(first, pcm.data(), pcm.size(), 16000, 4096));
    assert(uniquePath(kRecordings, "REC_0001", ".wav", second));
    assert(std::string(second) == "/CardGroove/Recordings/REC_0002.wav");
    assert(saveWave(second, pcm.data(), pcm.size(), 32000, 4096));
    assert(!std::filesystem::exists(std::string(SD.root) + first + ".part"));

    File file = SD.open(first);
    FileSource source(file);
    WaveInfo info;
    assert(inspectWave(source, info) == WaveStatus::Ok && info.frames == 800 && info.rate == 16000);
    std::array<int16_t, 800> restored{};
    assert(readWave(source, info, restored.data(), restored.size()) == WaveStatus::Ok);
    assert(std::equal(restored.begin(), restored.end(), pcm.begin() + 100));
    file.close();

    assert(!renameSample(second, "REC_0001", target));
    assert(renameSample(second, "Take 2", target) && SD.exists(target) && !SD.exists(second));
    assert(!sampleWritable("/launcher.conf") && !sampleWritable("/Media/external.wav"));
    assert(!sampleWritable("/CardGroove/Samples/../external.wav") && sampleWritable(first));

    assert(SD.mkdir("/CardGroove/Samples/Nested"));
    const std::string nested = "/CardGroove/Samples/Nested";
    for (int i = 0; i < 5; ++i) {
        std::ofstream(SD.root + nested + "/file" + std::to_string(i) + ".wav");
    }
    std::ofstream(SD.root + nested + "/pending.wav.part");
    std::ofstream(SD.root + nested + "/ignore.txt");
    Page page;
    assert(listDirectory(kSamples, 0, page) && page.count == 1 && page.rows[0].directory);
    assert(listDirectory(nested.c_str(), 0, page) && page.count == 4 && page.next);
    for (const auto& entry : page.rows) assert(hasExtension(entry.path, ".wav"));
    assert(listDirectory(nested.c_str(), 1, page) && page.count == 1 && !page.next);
    assert(listDirectory(nested.c_str(), 2, page) && page.count == 0 && !page.next);

    const uint8_t midi[] = {
        'M','T','h','d',0,0,0,6,0,0,0,1,1,224,
        'M','T','r','k',0,0,0,4,0,255,47,0,
    };
    assert(uniquePath(kExports, "NON", ".mid", target));
    assert(!saveMidi(target, midi, 12) && saveMidi(target, midi, sizeof(midi)));
    assert(!saveMidi(target, midi, sizeof(midi)));
    std::ifstream written(SD.local(target), std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(written), {}};
    assert(bytes.size() == sizeof(midi) && std::memcmp(bytes.data(), midi, sizeof(midi)) == 0);
    assert(!std::filesystem::exists(SD.local(target) + ".part"));
    std::ifstream launcher(SD.local("/launcher.conf"));
    std::string sentinel;
    launcher >> sentinel;
    assert(sentinel == "sentinel");
    Arrangement song;
    Kit kit;
    SampleManager manager;
    std::array<int16_t, kMaxClipFrames> scratch;
    constexpr const char* drums[]{"KICK", "SNARE", "CLAP", "CH", "OH", "PERC", "TOM", "BASS"};
    for (unsigned track = 0; track < kTracks; ++track) {
        if (track) assert(song.insert(track, kit));
        const auto basename = std::string(drums[track]) + ".WAV";
        const auto path = std::string(kSamples) + "/" + basename;
        assert(std::filesystem::copy_file(std::filesystem::path(argv[2]) / basename, SD.local(path.c_str())));
        File sampleFile = SD.open(path.c_str());
        FileSource wave(sampleFile);
        const auto result = manager.assign(song, kit, song.lanes[track].id, path.c_str(), &wave,
                                           scratch.data(), scratch.size(), true);
        assert(result.status == Assignment::Ok && result.binding.mode == SampleMode::Ram);
        assert(result.binding.wave.rate == 32000 && result.binding.wave.channels == 1);
        song.lanes[track].steps[0] = 1;
        Groove voice;
        voice.trigger(track, kit.views()[track]);
        std::array<int16_t, kBlockFrames> out;
        voice.render(song.pattern(false), kit.views(), out.data(), out.size());
        assert(std::any_of(out.begin(), out.end(), [](int16_t v) { return v != 0; }));
    }
    Groove all;
    std::array<int16_t, kBlockFrames> out;
    all.render(song.pattern(true), kit.views(), out.data(), out.size());
    assert(all.voiceCount() == kTracks);
    assert(std::any_of(out.begin(), out.end(), [](int16_t v) { return v != 0; }));
    std::cout << "Mock SD: folders, pagination, staged WAV/MIDI, names, protected paths and all eight kit WAVs passed\n";
}

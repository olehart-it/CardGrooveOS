#include "storage/Projects.hpp"
#include "arrangement/Midi.hpp"
#include "arrangement/Stem.hpp"
#include "audio/SampleManager.hpp"
#include "audio/Envelope.hpp"

#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>

using namespace groove;
FakeSD SD;

namespace {

constexpr char a[] = "/CardGroove/Config/SESSION_A.CGP";
constexpr char b[] = "/CardGroove/Config/SESSION_B.CGP";
constexpr char kick[] = "/CardGroove/Samples/Kick.wav";
constexpr char music[] = "/CardGroove/Samples/Music.wav";

bool output(void* context, const int16_t* block, size_t frames) {
    return static_cast<StagedFile*>(context)->append(block, frames * sizeof(int16_t));
}

void envelope() {
    Envelope result;
    std::array<int16_t, 456> input{};
    result.build(input.data(), input.size());
    assert(result.scale == Envelope::noiseFloor && result.bins[0].high == 0);
    input[24] = 45;
    input[25] = 120;
    result.build(input.data(), input.size());
    assert(result.scale == Envelope::noiseFloor);
    assert(result.bins[12].low == 45 && result.bins[12].high == 120);
    input[25] = -32768;
    input[455] = 25108;
    result.build(input.data(), input.size());
    assert(result.scale == 32768 && result.bins[12].low == -32768 && result.bins[12].high == 45);
    assert(result.bins.back().high == 25108);
    assert(result.offset(result.bins[12].low, 26) == -26);
    assert(result.offset(result.bins.back().high, 26) == 19);
}

void roundTrip() {
    const auto restoreOrder = projectLoadOrder({40000, 20000, 20000, 15000});
    assert(restoreOrder[4] == 3 && restoreOrder[5] == 1 && restoreOrder[6] == 2 && restoreOrder[7] == 0);
    ProjectData state;
    Kit kit;
    std::strcpy(state.name, "Blue Beat");
    state.song.bpm = 137;
    state.song.swing = 63;
    state.song.master = 83;
    for (unsigned i = 0; i < kTracks; ++i) {
        if (i) assert(state.song.insert(i, kit));
        auto& lane = state.song.lanes[i];
        std::strcpy(lane.name, "WAV");
        std::strcpy(lane.source, i == 0 ? kick : music);
        lane.volume = 10 + i;
        for (unsigned bar = 0; bar < kReleaseBars; ++bar) lane.steps[bar] = (1u << (bar + i));
        lane.binding.id = 42; // runtime IDs are deliberately omitted
    }
    assert(state.song.move(7, 0, kit));
    ProjectBytes blob;
    const auto size = encodeProject(state, blob);
    ProjectData loaded;
    assert(decodeProject(blob, size, loaded));
    assert(!std::strcmp(loaded.name, state.name));
    assert(loaded.song.bpm == 137 && loaded.song.swing == 63 && loaded.song.master == 83 && loaded.song.count == 8);
    for (unsigned i = 0; i < kTracks; ++i) {
        const auto& lane = loaded.song.lanes[i];
        const auto& old = state.song.lanes[i];
        assert(lane.id == old.id && lane.volume == old.volume && lane.steps == old.steps);
        assert(!std::strcmp(lane.source, old.source) && !std::strcmp(lane.name, old.name) && !lane.binding.id);
    }
    assert(loaded.song.remove(1, kit) && loaded.song.insert(7, kit) && loaded.song.lanes[7].id == 9);
    auto malformed = blob;
    malformed[4] = 2;
    assert(!decodeProject(malformed, size, loaded));
    malformed = blob;
    malformed[8] = 101;
    const auto crc = ~updateCrc(UINT32_MAX, malformed.data(), size - 4);
    for (size_t i = 0; i < 4; ++i) malformed[size - 4 + i] = crc >> (i * 8);
    assert(!decodeProject(malformed, size, loaded));
    blob[size - 1] ^= 0x80;
    assert(!decodeProject(blob, size, loaded) && loaded.song.bpm == 137);

    char name[kPathSize];
    assert(projectPath(state.name, name));
    assert(!writeProject(name, state) && writeProject(name, state));
    assert(storedSampleReference(kick));
    assert(!storedSampleReference("/CardGroove/Samples/unrelated.wav"));
    for (unsigned i = 0; i < 40; ++i) assert(readProject(name, loaded));
    assert(!saveSession(state));
    state.song.bpm = 145;
    assert(!saveSession(state));
    assert(loadSession(loaded) && loaded.song.bpm == 145);
    SD.writable = 17;
    state.song.bpm = 150;
    assert(saveSession(state));
    SD.writable = SIZE_MAX;
    assert(loadSession(loaded) && loaded.song.bpm == 145);
    SD.failRename = a;
    assert(saveSession(state));
    SD.failRename.clear();
    assert(loadSession(loaded) && loaded.song.bpm == 145);
    assert(!SD.exists("/CardGroove/Config/SESSION_A.CGP.part"));
    assert(!saveSession(state));
    assert(loadSession(loaded) && loaded.song.bpm == 150);
    std::ofstream(SD.local(a), std::ios::trunc) << "interrupted";
    assert(loadSession(loaded) && loaded.song.bpm == 145);
    std::ofstream(SD.local(b), std::ios::trunc) << "corrupt";
    assert(!loadSession(loaded));
    assert(readProject(name, loaded) && loaded.song.count == 8);
    assert(!SD.exists(kick)); // references and steps survived file absence
    assert(loaded.song.lanes[1].source[0] && loaded.song.lanes[1].steps[3]);
}

void exportTest() {
    const auto pattern = [] {
        Pattern p;
        p.bpm = 120;
        p.swing = 60;
        p.master = 80;
        p.gain.fill(50);
        p.barCount = 4;
        p.steps.fill(0);
        p.steps[0] = (1u << 1) | (1u << 15);
        p.bar(2)[1] = 0x0005; // stream retrigger in second used bar
        return p;
    }();
    assert(stemFrames(pattern) == 128000);
    std::array<int16_t, 9000> kickData;
    kickData.fill(12000);
    std::vector<int16_t> musicData(320000, 8000);
    assert(saveWave(kick, kickData.data(), kickData.size(), kSampleRate, 4096));
    assert(saveWave(music, musicData.data(), musicData.size(), kSampleRate, 4096));
    File kickHandle = SD.open(kick);
    File musicHandle = SD.open(music);
    FileSource kickWave(kickHandle), musicWave(musicHandle);

    ProjectData work;
    Kit kit;
    SampleManager manager;
    std::array<int16_t, kMaxClipFrames> scratch;
    assert(work.song.insert(1, kit));
    const auto ramBinding = manager.assign(work.song, kit, work.song.lanes[0].id, kick, &kickWave,
                                           scratch.data(), scratch.size(), true);
    const auto streamBinding = manager.assign(work.song, kit, work.song.lanes[1].id, music, &musicWave,
                                              scratch.data(), scratch.size(), true);
    assert(ramBinding.binding.mode == SampleMode::Ram && streamBinding.binding.mode == SampleMode::Stream);
    for (unsigned track = 0; track < 3; ++track) {
        char base[24], midiPath[kPathSize], wavPath[kPathSize];
        std::snprintf(base, sizeof(base), "Blue Beat_%02u_L%02u", track + 1, track);
        assert(uniquePath(kExports, base, ".mid", midiPath));
        assert(uniquePath(kExports, base, ".wav", wavPath));
        uint8_t midi[kMidiCapacity];
        const auto count = encodeMidi(pattern, track, midi);
        SD.failOpen = std::string(midiPath) + ".part";
        assert(std::strcmp(saveMidiError(midiPath, midi, count), "SD open failed") == 0);
        SD.failOpen.clear();
        SD.failRename = midiPath;
        assert(std::strcmp(saveMidiError(midiPath, midi, count), "SD rename failed") == 0);
        SD.failRename.clear();
        assert(!saveMidiError(midiPath, midi, count));

        StreamBuffer stream;
        Sample sample = kit.views()[track];
        sample.streamed = track == 1;
        if (sample.streamed) stream.configure(streamBinding.binding.wave, manager.streamAttack());
        StagedFile writer(wavPath);
        uint8_t hdr[44];
        writeWaveHeader(hdr, kSampleRate, stemFrames(pattern));
        assert(writer.append(hdr, sizeof(hdr)));
        assert(renderStem(pattern, track, sample, sample.streamed ? &stream : nullptr,
                          sample.streamed ? &musicWave : nullptr, output, &writer) == StemResult::Ok);
        assert(writer.commit(44 + stemFrames(pattern) * 2));
    }

    const char* rejected = "/CardGroove/Exports/rejected.wav";
    {
        StagedFile fail(rejected);
        SD.writable = 0; // budget captured at open, so use a separate writer
        const char* full = "/CardGroove/Exports/full.wav";
        StagedFile noSpace(full);
        assert(renderStem(pattern, 0, kit.views()[0], nullptr, nullptr, output, &noSpace) == StemResult::Write);
    }
    assert(!SD.exists(rejected) && !SD.exists("/CardGroove/Exports/rejected.wav.part"));
    assert(!SD.exists("/CardGroove/Exports/full.wav"));
    SD.writable = SIZE_MAX;
    class FailingSource final : public WaveSource {
    public:
        uint64_t size() const override { return 1000000; }
        bool readAt(uint64_t, uint8_t*, size_t) override { return false; }
    } failedInput;
    {
        StreamBuffer orphan;
        orphan.configure(streamBinding.binding.wave, manager.streamAttack());
        StagedFile failedSource(rejected);
        assert(renderStem(pattern, 1, {nullptr, 0, kSampleRate, true}, &orphan,
                          &failedInput, output, &failedSource) == StemResult::Source);
    }
    assert(!SD.exists(rejected) && !SD.exists("/CardGroove/Exports/rejected.wav.part"));

    ProjectData restored;
    char archived[kPathSize];
    assert(projectPath("Blue Beat", archived) && readProject(archived, restored));
    kit.clear();
    for (unsigned i = 0; i < restored.song.count; ++i) {
        auto& lane = restored.song.lanes[i];
        assert(!lane.binding.id);
        File source = SD.open(lane.source);
        FileSource wav(source);
        const auto result = manager.assign(restored.song, kit, lane.id, lane.source,
                                           &wav, scratch.data(), scratch.size(), true);
        assert(result.status == Assignment::Ok);
        assert(result.binding.mode == (!std::strcmp(lane.source, kick) ? SampleMode::Ram : SampleMode::Stream));
    }

}

} // namespace

int main(int argc, char** argv) {
    assert(argc == 2);
    SD.root = argv[1];
    assert(std::filesystem::create_directory(SD.root));
    assert(SD.mkdir("/CardGroove"));
    std::ofstream(SD.local(kConfig)) << "unrelated object";
    assert(!createDirectories() && ensureDirectory(kExports)); // old global guard failed MIDI here
    assert(SD.remove(kConfig) && createDirectories());
    envelope();
    roundTrip();
    exportTest();
    std::cout << "Envelope, project codec, autosave slots, SD errors and RAM/STREAM stems passed\n";
}

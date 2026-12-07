#include <Arduino.h>
#include <M5Cardputer.h>
#include <SD.h>
#include <SPI.h>
#include <esp_heap_caps.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "arrangement/Arrangement.hpp"
#include "arrangement/Midi.hpp"
#include "arrangement/Stem.hpp"
#include "audio/Envelope.hpp"
#include "storage/Projects.hpp"
#include "audio/AudioRuntime.hpp"
#include "audio/SampleManager.hpp"
#include "audio/Sampler.hpp"
#include "hardware/AdvPins.hpp"
#include "hardware/LauncherExit.hpp"
#include "storage/SdStream.hpp"
#include "ui/Display.hpp"
#include "ui/Input.hpp"

namespace {
using namespace groove;
using namespace groove::ui;

constexpr uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
constexpr uint32_t dma = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA;
constexpr unsigned diagnosticsCount = 17;
constexpr const char* sourceNames[]{"Projects", "Recordings", "Samples", "Browse SD"};
constexpr const char* takeNames[]{"Trim IN/OUT", "Normalize", "Input gain",
                                  "Assign to track", "Assign to new track", "Save WAV", "Discard take"};
constexpr const char* laneNames[]{"Select sample", "Rename track", "Move up", "Move down",
                                  "Save MIDI", "Save WAV", "Save Project As", "Delete track"};
constexpr const char* projectNames[]{"Open Project", "Rename Project", "Delete Project"};
constexpr const char* sampleNames[]{"Preview", "Assign to track", "Edit in Sampler", "Rename", "Delete"};

enum class Menu { Track, Add, Sample, Take, Lanes, Project };
enum class Confirm { DeleteLane, DeleteSample, DiscardTake, ReplaceTake, NewProject, DeleteProject };
enum class Rename { Lane, Sample, Save, SaveProject, Project };

SPIClass sdBus(FSPI);
Kit kit;
SdStream sdStream;
SampleManager samples;
AudioRuntime audio(kit, sdStream.buffer());
Sampler sampler;
ProjectData project;
Arrangement& song = project.song;
Input input;
Display display;
Scene scene;
Page filePage;
Tab tab = Tab::Sequencer;
Overlay popup = Overlay::None;
Menu menu = Menu::Track;
Confirm confirmation = Confirm::DeleteLane;
Rename rename = Rename::Lane;
uint32_t trimFirst = 0, trimLast = 0;
bool trimOut = false;
TrackId assignmentTarget = 0;
bool chooseTakeLane = false;

unsigned track = 0, bar = 0, step = 0, samplerCursor = 0, row = 0, pageNo = 0, selected = 0;
unsigned rootRow = 0, modalPage = 0, depth = 0;
int library = -1;
struct Cursor { unsigned row = 0, page = 0; };
std::array<Cursor, 16> ancestry{};
char directory[kPathSize]{}, picked[kPathSize]{}, takeSource[kPathSize]{};
char textEntry[kFileNameSize]{}, metadata[40]{}, takeName[kFileNameSize] = "NO TAKE";
Envelope waveform;
uint32_t observedProject = 0, savedProject = 0, namedBaseline = 0, projectEditAt = 0, observedAt = 0;
bool messageWarning = false, exitPending = false, exitCapture = false;
const char* message = "";
uint32_t repaintAfter = 0, ioRead = 0, ioWrite = 0, lastLoadUs = 0;
int shownPosition = -1;
unsigned pga = 4;
bool plus = false, mounted = false, storage = false, codec = false, playing = false;
bool ready = false, speakerOn = false, renderTask = false, dirty = true, temporaryPreview = false;
bool libraryStreaming = false, streamFaultReported = false, trackStreamReady = false;

void status(const char* line, bool warning = false) {
    message = line;
    messageWarning = warning;
    dirty = true;
    Serial.println(line);
}

Lane& lane() { return song.lanes[track]; }

const Lane* streamLane() {
    for (unsigned i = 0; i < song.count; ++i)
        if (song.lanes[i].binding.mode == SampleMode::Stream) return &song.lanes[i];
    return nullptr;
}

const char* modeName(SampleMode mode) {
    switch (mode) {
        case SampleMode::Ram: return "RAM";
        case SampleMode::Stream: return "STREAM";
        case SampleMode::Empty: return "EMPTY";
    }
    return "EMPTY";
}

void publish() {
    auto snapshot = song.pattern(playing);
    if (playing && !snapshot.occupiedBars()) {
        playing = false;
        snapshot.playing = false;
        status("All bars empty");
    }
    audio.publish(snapshot);
    dirty = true;
}

bool beginOutput() {
    if (!codec) return false;
    auto& speaker = M5Cardputer.Speaker;
    auto cfg = speaker.config();
    cfg.dma_buf_len = 128;
    cfg.dma_buf_count = 4;
    cfg.task_priority = 4;
    cfg.task_pinned_core = 0;
    speaker.config(cfg);
    speaker.setVolume(240);
    return speaker.begin();
}

bool mountSd() {
    SdStream::Lock guard(sdStream);
    sdStream.select();
    if (mounted) SD.end();
    mounted = SD.begin(adv::kSdCs, sdBus, 10000000);
    storage = mounted && createDirectories();
    if (mounted && !storage) ++ioWrite;
    return mounted;
}

bool busy() { return sampler.recording || sampler.previewing || sampler.fault || libraryStreaming; }

bool idle() {
    if (playing || busy()) { status("Stop transport / sampler first"); return false; }
    return true;
}

bool park() {
    if (!audio.park()) { status("Audio busy  try again"); return false; }
    return true;
}

void resume() { if (speakerOn) audio.resume(); }

void transport() {
    if (libraryStreaming) { audio.previewStream(false); return; }
    if (busy() || !speakerOn || !renderTask) { status("Transport unavailable"); return; }
    if (!playing && !song.pattern(false).occupiedBars()) {
        status("Add steps before Play");
        return;
    }
    playing = !playing;
    status(playing && streamLane() && !trackStreamReady ? "STREAM unavailable  Fn+S remount" : "");
    publish();
}

template<typename Reader>
auto withAsset(const char* reference, Reader read) -> decltype(read(nullptr)) {
    SdStream::Lock guard(sdStream);
    if (mounted && safePath(reference)) {
        File file = SD.open(reference, FILE_READ);
        if (file && !file.isDirectory()) {
            FileSource source(file);
            return read(&source);
        }
    }
    return read(nullptr);
}

const char* reason(const AssignmentResult& result) {
    switch (result.status) {
        case Assignment::Ok: return result.binding.mode == SampleMode::Stream ? "STREAM assigned" : "RAM assigned";
        case Assignment::MissingTrack: return "Target track was removed";
        case Assignment::Invalid: return "Invalid WAV data";
        case Assignment::Unsupported: return "Use PCM16 mono/stereo 8-48kHz";
        case Assignment::ReadError: return "WAV unavailable / SD read error";
        case Assignment::PoolFull: return "PCM pool full / stream unavailable";
        case Assignment::StreamBusy: return "SD stream reserved by another WAV";
        case Assignment::StreamUnavailable: return "SD reader unavailable";
    }
    return "Invalid sample";
}

void clearTake() {
    sampler.clear();
    takeSource[0] = 0;
    std::strcpy(takeName, "NO TAKE");
    waveform = {};
}

void summarizeWaveform() {
    waveform.build(sampler.data(), sampler.frames);
}

bool scratchAvailable() {
    if (!sampler.dirty) return true;
    status("Save or discard the sampler take");
    return false;
}

void configureTrackStream() {
    const auto* stream = streamLane();
    if (stream && mounted && trackStreamReady) {
        sdStream.select(stream->source, stream->binding.wave, samples.streamAttack());
    } else sdStream.select();
    streamFaultReported = false;
}

void remount() {
    trackStreamReady = false;
    if (!mountSd()) { status("SD mount failed"); return; }
    if (const auto* stream = streamLane()) {
        trackStreamReady = withAsset(stream->source, [&](WaveSource* wave) {
            return wave && samples.reloadAttack(*wave, stream->binding.wave);
        });
        if (!trackStreamReady) ++ioRead;
    }
    configureTrackStream();
    status(streamLane() && !trackStreamReady ? "SD connected  STREAM unavailable" :
           storage ? "SD connected" : "SD folders unavailable");
}

AssignmentResult bind(TrackId id, const char* reference) {
    char stable[kPathSize];
    std::snprintf(stable, sizeof(stable), "%s", reference);
    const auto started = micros();
    const auto index = song.position(id);
    const bool wasStream = index >= 0 && song.lanes[index].binding.mode == SampleMode::Stream;
    const auto result = withAsset(stable, [&](WaveSource* wave) {
        return samples.assign(song, kit, id, stable, wave, sampler.data(), Sampler::maxFrames,
                              sdStream.available());
    });
    lastLoadUs = micros() - started;
    if (result.usedScratch) clearTake();
    if (result.status == Assignment::ReadError) ++ioRead;
    if (result.status == Assignment::Ok &&
        (result.binding.mode == SampleMode::Stream || (wasStream && !streamLane()))) {
        trackStreamReady = result.binding.mode == SampleMode::Stream;
        configureTrackStream();
    }
    Serial.printf("assign track=%lu sample=%lu wav=%s result=%s rate=%lu frames=%lu pool=%lu\n",
                  static_cast<unsigned long>(id), static_cast<unsigned long>(result.binding.id),
                  stable, reason(result), static_cast<unsigned long>(result.binding.wave.rate),
                  static_cast<unsigned long>(result.binding.wave.frames),
                  static_cast<unsigned long>(kit.usedFrames() * 2));
    return result;
}

bool assignTo(TrackId id, const char* ref) {
    if (!idle() || !scratchAvailable() || !park()) return false;
    const auto result = bind(id, ref);
    if (result.status == Assignment::Ok) {
        track = song.position(id);
        plus = false;
        tab = Tab::Sequencer;
        assignmentTarget = 0;
        publish();
    }
    resume();
    status(reason(result), result.status != Assignment::Ok);
    return result.status == Assignment::Ok;
}

bool loadTake(const char* ref) {
    if (!idle() || !scratchAvailable()) return false;
    WaveInfo info;
    bool scratchTouched = false;
    const auto result = withAsset(ref, [&](WaveSource* wave) {
        if (!wave) return WaveStatus::ReadError;
        const auto inspected = inspectWave(*wave, info);
        if (inspected != WaveStatus::Ok) return inspected;
        if (info.frames > Sampler::maxFrames) return WaveStatus::TooLong;
        scratchTouched = true;
        return readWave(*wave, info, sampler.data(), Sampler::maxFrames);
    });
    if (result != WaveStatus::Ok) {
        if (scratchTouched) clearTake();
        ioRead += result == WaveStatus::ReadError;
        if (result == WaveStatus::Unsupported) status("Use PCM16 mono/stereo 8-48kHz");
        else if (result == WaveStatus::TooLong) status("Editor limit 40000 frames  use Preview");
        else if (result == WaveStatus::ReadError) status("WAV unavailable / SD read error");
        else status("Invalid WAV data");
        return false;
    }
    sampler.adopt(info.frames, info.rate);
    std::strcpy(takeSource, ref);
    std::snprintf(takeName, sizeof(takeName), "%s", shortName(ref));
    summarizeWaveform();
    return true;
}

bool preview() {
    if (sampler.previewing) { sampler.stopPreview(); return true; }
    if (!idle() || !speakerOn || !sampler.length() || !park()) return false;
    const auto time = millis();
    while (M5Cardputer.Speaker.isPlaying() && millis() - time < 45) delay(1);
    auto& speaker = M5Cardputer.Speaker;
    const auto gain = static_cast<uint8_t>(255 * std::sqrt(song.master / 100.0));
    speaker.setChannelVolume(1, gain);
    if (speaker.isPlaying() || !sampler.beginPreview()) {
        resume();
        status("Preview unavailable");
        return false;
    }
    status("Preview");
    return true;
}

void previewFile(const char* path) {
    if (libraryStreaming) { audio.previewStream(false); return; }
    if (sampler.previewing) { sampler.stopPreview(); return; }
    if (!idle() || !scratchAvailable()) return;
    WaveInfo info;
    auto checked = withAsset(path, [&](WaveSource* wave) {
        return wave ? inspectWave(*wave, info) : WaveStatus::ReadError;
    });
    if (checked != WaveStatus::Ok) {
        if (checked == WaveStatus::ReadError) ++ioRead;
        status(checked == WaveStatus::Unsupported ? "Use PCM16 mono/stereo 8-48kHz" :
               checked == WaveStatus::ReadError ? "WAV unavailable / SD read error" : "Invalid WAV data");
        return;
    }
    if (info.frames <= Sampler::maxFrames) {
        if (loadTake(path)) temporaryPreview = preview();
        return;
    }
    if (!sdStream.available() || !renderTask || !speakerOn) { status("SD reader unavailable"); return; }
    if (!park()) return;
    checked = withAsset(path, [&](WaveSource* wave) {
        WaveInfo current;
        if (!wave) return WaveStatus::ReadError;
        const auto format = inspectWave(*wave, current);
        if (format != WaveStatus::Ok) return format;
        info = current;
        return readWaveFrames(*wave, info, 0, std::min(info.frames, StreamBuffer::attackFrames), sampler.data());
    });
    clearTake();
    if (checked != WaveStatus::Ok) {
        ++ioRead;
        resume();
        status("WAV unavailable / SD read error");
        return;
    }
    if (sdStream.buffer().fault()) trackStreamReady = false;
    sdStream.select(path, info, sampler.data());
    libraryStreaming = true;
    audio.resume();
    audio.previewStream(true);
    status("STREAM preview  Space/Del stops");
}

void pollStream() {
    if (libraryStreaming) {
        if (audio.previewingStream() || M5Cardputer.Speaker.isPlaying(0)) return;
        const bool failed = sdStream.buffer().fault();
        if (!park()) return;
        libraryStreaming = false;
        configureTrackStream();
        resume();
        status(failed ? "STREAM stopped  SD read error" : "Preview ended");
    } else if (sdStream.buffer().fault() && !streamFaultReported) {
        streamFaultReported = true;
        trackStreamReady = false;
        status("STREAM stopped  SD read error");
    }
}

void record() {
    if (sampler.recording) { sampler.stopCapture(); status("Finishing capture"); return; }
    if (!idle() || !speakerOn || !codec || !park()) return;
    M5Cardputer.Speaker.end();
    speakerOn = false;
    if (!sampler.beginCapture(pga, 0)) {
        M5Cardputer.Mic.end();
        speakerOn = beginOutput();
        resume();
        status("Mic start / gain write failed");
        return;
    }
    takeSource[0] = 0;
    waveform = {};
    std::strcpy(takeName, "MIC TAKE");
    status("Recording  Enter Stop   Del Cancel");
}

void requestRecording() {
    if (!sampler.recording && sampler.dirty) {
        confirmation = Confirm::ReplaceTake;
        popup = Overlay::Confirm;
        dirty = true;
    } else record();
}

bool saveTake(const char* name) {
    SdStream::Lock guard(sdStream);
    if (!mounted || !ensureDirectory("/CardGroove") || !ensureDirectory(kRecordings) || !sampler.length()) {
        status("Ready SD and a take required", true); return false;
    }
    char target[kPathSize];
    if (!uniquePath(kRecordings, name, ".wav", target) ||
        !saveWave(target, sampler.trimmed(), sampler.length(), sampler.rate, sampler.gain())) {
        ++ioWrite;
        status("WAV save failed");
        return false;
    }
    std::strcpy(takeSource, target);
    std::snprintf(takeName, sizeof(takeName), "%s", shortName(target));
    sampler.dirty = false;
    status("Saved to Recordings");
    return true;
}

void assignTake(bool newLane, TrackId selectedId = 0) {
    if (!idle() || !sampler.length()) { status("Record or open a WAV first"); return; }
    if (newLane && song.count >= kTracks) { status("Maximum 8 tracks"); return; }
    if ((!takeSource[0] || sampler.dirty) && !saveTake("REC_0001")) return;
    if (!park()) return;
    const unsigned at = song.count;
    if (newLane) {
        song.insert(at, kit);
        selectedId = song.lanes[at].id;
    }
    const auto result = bind(selectedId, takeSource);
    if (result.status == Assignment::Ok) {
        track = song.position(selectedId);
        plus = false;
        tab = Tab::Sequencer;
        publish();
    } else if (newLane) song.remove(at, kit);
    resume();
    status(reason(result), result.status != Assignment::Ok);
}

void pollSampler() {
    switch (sampler.tick()) {
        case Sampler::Event::Captured:
            speakerOn = beginOutput();
            resume();
            summarizeWaveform();
            Serial.printf("capture frames=%u peak=%u rms=%u clip=%u gaps=%u\n",
                          unsigned(sampler.frames), unsigned(sampler.input.peak), unsigned(sampler.input.rms),
                          unsigned(sampler.input.clipped), unsigned(sampler.gaps));
            if (!sampler.frames) clearTake();
            status(sampler.length() ? "Take ready" : "Take discarded");
            break;
        case Sampler::Event::CaptureFault: status("Mic timeout  Fn+L Launcher"); break;
        case Sampler::Event::PreviewEnded:
            resume();
            if (temporaryPreview) { clearTake(); temporaryPreview = false; }
            status("Preview ended");
            break;
        case Sampler::Event::None: break;
    }
}

bool projectDirectory(const char* directory) {
    return mounted && ensureDirectory("/CardGroove") && ensureDirectory(directory);
}

bool checkpointSession() {
    const auto digest = projectFingerprint(project);
    if (digest == savedProject) return true;
    SdStream::Lock guard(sdStream);
    const auto* error = projectDirectory(kConfig) ? saveSession(project) : "SD session dir unavailable";
    if (error) {
        ++ioWrite;
        status(error, true);
        return false;
    }
    observedProject = savedProject = digest;
    return true;
}

void pollAutosave(uint32_t now) {
    if (now - observedAt < 250) return;
    observedAt = now;
    const auto digest = projectFingerprint(project);
    if (digest != observedProject) {
        observedProject = digest;
        projectEditAt = now;
    }
    // A project save must not contend with a realtime SD stream.
    if (!mounted || (playing && streamLane()) || busy() || sdStream.buffer().active() ||
        digest == savedProject || now - projectEditAt < 1600) return;
    if (!checkpointSession()) projectEditAt = now;
}

bool preserveUnnamedWork() {
    const auto digest = projectFingerprint(project);
    if (digest == namedBaseline) return true;
    SdStream::Lock guard(sdStream);
    char path[kPathSize];
    if (!projectDirectory(kProjects) || !uniquePath(kProjects, "Recovery", kProjectSuffix, path)) {
        status("Cannot keep recovery project", true);
        return false;
    }
    ProjectData recovery = project;
    const char* error = writeProject(path, recovery);
    if (error) { ++ioWrite; status(error, true); return false; }
    namedBaseline = digest;
    return true;
}

bool restoreBindings() {
    kit.clear();
    trackStreamReady = false;
    sdStream.select();
    bool all = true;
    std::array<uint32_t, kTracks> frames{};
    for (unsigned i = 0; i < song.count; ++i) {
        auto& current = song.lanes[i];
        current.binding = {};
        if (!current.source[0]) continue;
        // Fill RAM with the smaller clips first. This leaves the one STREAM
        // slot for the largest clip when all assignments cannot fit in RAM.
        frames[i] = withAsset(current.source, [](WaveSource* wave) {
            WaveInfo info;
            return wave && inspectWave(*wave, info) == WaveStatus::Ok ? info.frames : UINT32_MAX;
        });
    }
    for (const auto i : projectLoadOrder(frames)) {
        if (!frames[i]) continue;
        const auto& current = song.lanes[i];
        if (bind(current.id, current.source).status != Assignment::Ok) all = false;
    }
    return all;
}

void startProject(const ProjectData& next, bool named) {
    project = next;
    const bool samplesReady = restoreBindings();
    track = bar = step = 0;
    plus = false;
    playing = false;
    tab = Tab::Sequencer;
    assignmentTarget = 0;
    observedProject = projectFingerprint(project);
    projectEditAt = millis();
    if (named) namedBaseline = observedProject;
    publish();
    status(samplesReady ? "Project loaded" : "Project loaded  WAV unavailable", !samplesReady);
}

void openProject(const char* path) {
    if (!idle() || !scratchAvailable()) return;
    ProjectData next;
    {
        SdStream::Lock guard(sdStream);
        if (!mounted || !namedProject(path) || !readProject(path, next)) {
            ++ioRead;
            status("Project invalid or unreadable", true);
            return;
        }
    }
    if (!preserveUnnamedWork() || !park()) return;
    startProject(next, true);
    resume();
}

void newProject() {
    if (!idle() || !scratchAvailable() || !preserveUnnamedWork() || !park()) return;
    const ProjectData next;
    startProject(next, true);
    checkpointSession();
    resume();
}

void saveNamedProject(const char* name) {
    SdStream::Lock guard(sdStream);
    char path[kPathSize];
    if (!projectDirectory(kProjects) || !projectPath(name, path)) {
        status("Project directory unavailable", true);
        return;
    }
    if (SD.exists(path)) { status("Project exists  choose a new name", true); return; }
    ProjectData next = project;
    std::strcpy(next.name, name);
    if (const auto* error = writeProject(path, next)) { ++ioWrite; status(error, true); return; }
    std::strcpy(project.name, name);
    namedBaseline = projectFingerprint(project);
    status("Project saved");
}

bool exportPath(const char* ext, char (&filename)[kPathSize]) {
    if (!projectDirectory(kExports)) { status("Exports directory unavailable", true); return false; }
    char name[32];
    std::snprintf(name, sizeof(name), "%.20s_%02u_%.3s", project.name, track + 1, lane().name);
    if (!uniquePath(kExports, name, ext, filename)) { status("Cannot allocate export name", true); return false; }
    return true;
}

void writeMidi() {
    if (!idle()) return;
    SdStream::Lock guard(sdStream);
    const auto pattern = song.pattern(false);
    if (!pattern.occupiedBars()) { status("No occupied bars to export", true); return; }
    char filename[kPathSize];
    if (!exportPath(".mid", filename)) return;
    uint8_t bytes[kMidiCapacity];
    const auto count = encodeMidi(pattern, track, bytes);
    if (const auto* error = saveMidiError(filename, bytes, count)) {
        ++ioWrite;
        Serial.printf("MIDI path=%s bytes=%u stage=%s\n", filename, unsigned(count), error);
        status(error, true);
    } else {
        Serial.printf("MIDI path=%s bytes=%u verified\n", filename, unsigned(count));
        status("MIDI saved in Exports");
    }
}

bool writeStemBlock(void* context, const int16_t* block, size_t frames) {
    if (!static_cast<StagedFile*>(context)->append(block, frames * sizeof(int16_t))) return false;
    yield();
    return true;
}

const char* writeStemFile(const char* path, Pattern pattern, Sample sample, StreamBuffer* buffer, WaveSource* wave) {
    StagedFile file(path);
    uint8_t header[44];
    const auto frames = stemFrames(pattern);
    writeWaveHeader(header, kSampleRate, frames);
    if (!file.append(header, sizeof(header))) return file.error();
    switch (renderStem(pattern, track, sample, buffer, wave, writeStemBlock, &file)) {
        case StemResult::Ok: file.commit(sizeof(header) + frames * sizeof(int16_t)); return file.error();
        case StemResult::Write: return file.error();
        case StemResult::Missing: return "Track WAV is unavailable";
        case StemResult::Source: return "STREAM source read failed";
        case StemResult::Empty: return "No occupied bars to export";
    }
    return "WAV export failed";
}

void writeStem() {
    if (!idle()) return;
    const auto pattern = song.pattern(false);
    if (!stemFrames(pattern)) { status("No occupied bars to export", true); return; }
    bool notes = false;
    for (unsigned b = 0; b < kReleaseBars; ++b) notes |= lane().steps[b] != 0;
    const bool streaming = notes && lane().binding.mode == SampleMode::Stream;
    if ((notes && lane().binding.mode == SampleMode::Empty) || (streaming && !trackStreamReady)) {
        status("Track WAV is unavailable", true);
        return;
    }
    if (!park()) return;
    SdStream::Lock guard(sdStream);
    char filename[kPathSize];
    if (!exportPath(".wav", filename)) { resume(); return; }
    auto sample = kit.views()[track];
    const char* error = nullptr;
    if (streaming) {
        sample.streamed = true;
        sdStream.select();
        error = withAsset(lane().source, [&](WaveSource* wave) -> const char* {
            WaveInfo info;
            if (!wave || inspectWave(*wave, info) != WaveStatus::Ok) return "STREAM WAV unreadable";
            const auto& expected = lane().binding.wave;
            if (info.frames != expected.frames || info.rate != expected.rate ||
                info.channels != expected.channels || info.dataAt != expected.dataAt) return "STREAM WAV changed  reassign";
            auto& buffer = sdStream.buffer();
            buffer.configure(info, samples.streamAttack());
            return writeStemFile(filename, pattern, sample, &buffer, wave);
        });
        configureTrackStream();
    } else error = writeStemFile(filename, pattern, sample, nullptr, nullptr);
    resume();
    if (error) { ++ioWrite; status(error, true); }
    else { Serial.println(filename); status("WAV saved in Exports"); }
}

void logDiagnostics() {
    const auto views = kit.views();
    const auto sample = views[track];
    const auto& binding = lane().binding;
    Serial.printf("CardGroove v0.3.4 ram=%u min=%u largest=%u pool=%u/%u voices=%u render_avg=%u render_max=%u queue=%u capture=%u SD r=%u w=%u load_us=%u\n",
                  unsigned(heap_caps_get_free_size(internal)), unsigned(heap_caps_get_minimum_free_size(internal)),
                  unsigned(heap_caps_get_largest_free_block(internal)), unsigned(kit.usedFrames() * 2),
                  unsigned(kKitCapacity * 2), audio.voices(), unsigned(audio.averageUs()), unsigned(audio.peakUs()),
                  unsigned(audio.underruns()), unsigned(sampler.gaps), unsigned(ioRead), unsigned(ioWrite),
                  unsigned(lastLoadUs));
    Serial.printf("track id=%u sample=%u mode=%s wav=%s frames=%u rate=%u channels=%u ms=%llu PCM=%p started=%u missing=%u volume=%u master=%u\n",
                  unsigned(lane().id), unsigned(binding.id), modeName(binding.mode), lane().source,
                  unsigned(binding.wave.frames), unsigned(binding.wave.rate), unsigned(binding.wave.channels),
                  static_cast<unsigned long long>(binding.durationMs()), static_cast<const void*>(sample.data),
                  unsigned(audio.started(track)), unsigned(audio.missing(track)),
                  unsigned(lane().volume), unsigned(song.master));
    Serial.printf("dma=%u dma_max=%u streams=%u fill_frames=%u ring_bytes=%u attack_bytes=%u read_avg=%u read_max=%u errors=%u stream_underruns=%u\n",
                  unsigned(heap_caps_get_free_size(dma)), unsigned(heap_caps_get_largest_free_block(dma)),
                  unsigned(sdStream.buffer().active()), unsigned(sdStream.buffer().bufferedFrames()),
                  unsigned(StreamBuffer::bufferFrames * sizeof(int16_t)),
                  unsigned(StreamBuffer::attackFrames * sizeof(int16_t)),
                  unsigned(sdStream.meanReadUs()), unsigned(sdStream.maxReadUs()),
                  unsigned(sdStream.errors()), unsigned(sdStream.buffer().underruns()));
}

void leaveLauncher() {
    if (exitPending) return;
    if (!launcher::available()) { status("Launcher slot unavailable", true); return; }
    exitPending = true;
    exitCapture = sampler.recording;
    popup = Overlay::None;
    playing = false;
    publish();
    if (sampler.recording) sampler.stopCapture();
    if (sampler.previewing) sampler.stopPreview();
    if (libraryStreaming) audio.previewStream(false);
    status("Saving session for Launcher");
}

void pollExit() {
    if (sampler.recording || sampler.previewing || libraryStreaming) return;
    if (exitCapture && sampler.fault) {
        exitPending = false;
        status("Capture recovery failed  exit cancelled", true);
        return;
    }
    if ((sampler.dirty && !saveTake("REC_0001")) || !checkpointSession() || !park()) {
        exitPending = false;
        return;
    }
    if (launcher::prepareWakeup() != ESP_OK) {
        exitPending = false;
        resume();
        status("Launcher wakeup failed", true);
        return;
    }
    if (speakerOn) { M5Cardputer.Speaker.end(); speakerOn = false; }
    SdStream::Lock guard(sdStream);
    sdStream.select();
    if (mounted) SD.end();
    Serial.println("Returning to Launcher");
    delay(80);
    launcher::reboot();
}

bool browsingProjects() { return library == 0; }

bool selectedProject(char (&path)[kPathSize]) {
    if (!browsingProjects() || !row || row > filePage.count) return false;
    std::strcpy(path, filePage.rows[row - 1].path);
    return true;
}

bool selectedAsset(char (&ref)[kPathSize]) {
    if (library <= 0 || row >= filePage.count || filePage.rows[row].directory) return false;
    std::strcpy(ref, filePage.rows[row].path);
    return true;
}

void updateMetadata() {
    metadata[0] = 0;
    char ref[kPathSize]{};
    if (!selectedAsset(ref)) return;
    WaveInfo info;
    uint64_t bytes = 0;
    const auto check = withAsset(ref, [&](WaveSource* wave) {
        if (!wave) return WaveStatus::ReadError;
        bytes = wave->size();
        return inspectWave(*wave, info);
    });
    if (check == WaveStatus::Ok) {
        const auto ms = uint64_t{info.frames} * 1000 / info.rate;
        std::snprintf(metadata, sizeof(metadata), "%lu.%03lus | %.1fkHz | %lu B",
                      static_cast<unsigned long>(ms / 1000), static_cast<unsigned long>(ms % 1000),
                      info.rate / 1000.0, static_cast<unsigned long>(bytes));
    } else std::strcpy(metadata, "Unsupported or unavailable WAV");
}

void readPage() {
    SdStream::Lock guard(sdStream);
    filePage = {};
    if (library >= 0 && mounted && !listDirectory(directory, pageNo, filePage, browsingProjects())) {
        ++ioRead;
        status("SD directory unavailable");
    }
    if (browsingProjects()) row = std::min<unsigned>(row, filePage.count);
    else if (library > 0 && row >= filePage.count) row = filePage.count ? filePage.count - 1 : 0;
    updateMetadata();
    dirty = true;
}

void libraryHome(TrackId target = 0) {
    tab = Tab::Library;
    library = -1;
    row = pageNo = rootRow = depth = 0;
    metadata[0] = 0;
    assignmentTarget = target;
    status(target ? "Select a sample   Del cancels" : "");
}

void libraryBack() {
    if (library < 0) {
        assignmentTarget = 0;
        tab = Tab::Sequencer;
        status("");
        return;
    }
    if (!depth) {
        library = -1;
        row = rootRow;
        pageNo = 0;
        readPage();
        return;
    }
    auto* slash = std::strrchr(directory, '/');
    if (slash == directory) slash[1] = 0;
    else *slash = 0;
    const auto previous = ancestry[--depth];
    row = previous.row;
    pageNo = previous.page;
    readPage();
}

void openMenu(Menu next) { menu = next; selected = modalPage = 0; popup = Overlay::Menu; dirty = true; }

void openConfirm(Confirm action) { confirmation = action; popup = Overlay::Confirm; dirty = true; }

void openText(Rename action, const char* seed = "") {
    rename = action;
    std::snprintf(textEntry, sizeof(textEntry), "%s", seed);
    popup = Overlay::Text;
    dirty = true;
}

void libraryEnter() {
    if (library < 0) {
        if (assignmentTarget && row == 0) { status("Choose a WAV to assign", true); return; }
        rootRow = row;
        library = row;
        row = pageNo = depth = 0;
        std::strcpy(directory, library == 0 ? kProjects : library == 1 ? kRecordings : library == 2 ? kSamples : "/");
        readPage();
        return;
    }
    if (browsingProjects()) {
        if (row == 0) openConfirm(Confirm::NewProject);
        else if (selectedProject(picked)) openProject(picked);
        return;
    }
    if (library > 0 && row < filePage.count && filePage.rows[row].directory) {
        if (depth == ancestry.size()) { status("Folder nesting limit"); return; }
        ancestry[depth++] = {row, pageNo};
        std::strcpy(directory, filePage.rows[row].path);
        row = pageNo = 0;
        readPage();
        return;
    }
    if (!selectedAsset(picked)) return;
    if (assignmentTarget) assignTo(assignmentTarget, picked);
    else openMenu(Menu::Sample);
}

void browse(Action action) {
    if (action == Action::Back) {
        if (libraryStreaming) audio.previewStream(false);
        else libraryBack();
        return;
    }
    if (action == Action::Enter) { libraryEnter(); return; }
    if (action == Action::Option && selectedProject(picked)) { openMenu(Menu::Project); return; }
    if (action == Action::Option && selectedAsset(picked)) { openMenu(Menu::Sample); return; }
    if (action != Action::Up && action != Action::Down) return;
    const unsigned limit = library < 0 ? std::size(sourceNames) : filePage.count + browsingProjects();
    if (action == Action::Down && row + 1 < limit) ++row;
    else if (browsingProjects() && action == Action::Up && row == 1 && pageNo) {
        --pageNo; row = kPageSize - 1; readPage(); return;
    } else if (action == Action::Up && row) --row;
    else if (library >= 0 && action == Action::Down && filePage.next) { ++pageNo; row = browsingProjects() ? 1 : 0; readPage(); return; }
    else if (library >= 0 && action == Action::Up && pageNo) { --pageNo; row = kPageSize - 1; readPage(); return; }
    updateMetadata();
    dirty = true;
}

bool inUse(const char* ref) {
    for (unsigned i = 0; i < song.count; ++i)
        if (!strcasecmp(song.lanes[i].source, ref)) return true;
    return false;
}

void deleteLane() {
    if (!idle() || !park()) return;
    const bool removedStream = lane().binding.mode == SampleMode::Stream;
    song.remove(track, kit);
    if (removedStream && !streamLane()) {
        trackStreamReady = false;
        configureTrackStream();
    }
    track = std::min(track, unsigned(song.count - 1));
    plus = false;
    publish();
    resume();
    status("Track deleted");
}

unsigned menuSize() {
    switch (menu) {
        case Menu::Track: return std::size(laneNames);
        case Menu::Add: return 2;
        case Menu::Sample: return std::size(sampleNames);
        case Menu::Take: return std::size(takeNames);
        case Menu::Lanes: return song.count;
        case Menu::Project: return std::size(projectNames);
    }
    return 0;
}

void doMenu() {
    popup = Overlay::None;
    dirty = true;
    switch (menu) {
        case Menu::Track:
            if (selected == 0) { libraryHome(lane().id); return; }
            if (selected == 1) { openText(Rename::Lane); return; }
            if (selected == 4) { writeMidi(); return; }
            if (selected == 5) { writeStem(); return; }
            if (selected == 6) { openText(Rename::SaveProject, project.name); return; }
            if (selected == 7) { openConfirm(Confirm::DeleteLane); return; }
            if (idle() && park()) {
                const int to = static_cast<int>(track) + (selected == 2 ? -1 : 1);
                if (to >= 0 && to < song.count && song.move(track, to, kit)) track = to;
                publish();
                resume();
            }
            return;
        case Menu::Add:
            if (!idle() || !park()) return;
            if (song.insert(track + (selected == 1), kit)) {
                track += selected == 1;
                plus = false;
                step = 0;
                status("Added empty track");
            }
            publish();
            resume();
            return;
        case Menu::Sample:
            if (selected == 0) {
                previewFile(picked);
            } else if (selected == 1) {
                if (assignmentTarget) assignTo(assignmentTarget, picked);
                else { chooseTakeLane = false; openMenu(Menu::Lanes); }
            } else if (selected == 2) {
                if (loadTake(picked)) { assignmentTarget = 0; tab = Tab::Sampler; status("WAV ready"); }
            } else if (!sampleWritable(picked)) status("Read-only source");
            else if (selected == 3) openText(Rename::Sample);
            else if (inUse(picked)) status("WAV in use by a track");
            else openConfirm(Confirm::DeleteSample);
            return;
        case Menu::Take:
            if (selected == 2 && !busy()) { popup = Overlay::Adjust; return; }
            if (busy() || !sampler.length()) { status("Stop and record or open a WAV", true); return; }
            if (selected == 0) {
                trimFirst = sampler.first;
                trimLast = sampler.last;
                trimOut = false;
                popup = Overlay::Trim;
            } else if (selected == 1) {
                sampler.normalize();
                summarizeWaveform();
                status("Peak normalized");
            } else if (selected == 3) { chooseTakeLane = true; openMenu(Menu::Lanes); }
            else if (selected == 4) assignTake(true);
            else if (selected == 5) openText(Rename::Save, "REC_0001");
            else if (selected == 6) openConfirm(Confirm::DiscardTake);
            return;
        case Menu::Project:
            if (selected == 0) openProject(picked);
            else if (selected == 1) openText(Rename::Project);
            else openConfirm(Confirm::DeleteProject);
            return;
        case Menu::Lanes:
            if (selected < song.count) {
                if (chooseTakeLane) assignTake(false, song.lanes[selected].id);
                else assignTo(song.lanes[selected].id, picked);
            }
            return;
    }
}

void renameProject(const char* name) {
    if (!idle()) return;
    SdStream::Lock guard(sdStream);
    ProjectData renamed;
    char path[kPathSize];
    if (!mounted || !namedProject(picked) || !projectPath(name, path) ||
        SD.exists(path) || !readProject(picked, renamed)) {
        status("Project rename blocked or exists", true);
        return;
    }
    std::strcpy(renamed.name, name);
    if (const auto* error = writeProject(path, renamed)) { ++ioWrite; status(error, true); return; }
    const bool removed = SD.remove(picked);
    readPage();
    status(removed ? "Project renamed" : "New name saved  original kept", !removed);
}

void finishText() {
    if (!validName(textEntry)) { status("Use letters, digits, -, or _"); return; }
    popup = Overlay::None;
    if (rename == Rename::Lane) {
        for (auto& ch : textEntry)
            if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        std::snprintf(lane().name, sizeof(lane().name), "%.3s", textEntry);
        status("Track renamed");
    } else if (rename == Rename::Save) saveTake(textEntry);
    else if (rename == Rename::SaveProject) saveNamedProject(textEntry);
    else if (rename == Rename::Project) renameProject(textEntry);
    else {
        if (!idle() || !park()) return;
        SdStream::Lock guard(sdStream);
        if (storedSampleReference(picked)) {
            resume(); status("WAV referenced by saved project", true); return;
        }
        const auto* stream = streamLane();
        const bool streamRenamed = stream && !strcasecmp(stream->source, picked);
        if (streamRenamed) sdStream.select();
        char target[kPathSize];
        if (!renameSample(picked, textEntry, target)) {
            if (streamRenamed) configureTrackStream();
            resume();
            ++ioWrite;
            status("Rename failed / name exists");
            return;
        }
        for (unsigned i = 0; i < song.count; ++i) {
            if (!strcasecmp(song.lanes[i].source, picked)) std::strcpy(song.lanes[i].source, target);
        }
        if (!strcasecmp(takeSource, picked)) std::strcpy(takeSource, target);
        if (streamRenamed) configureTrackStream();
        resume();
        readPage();
        status("WAV renamed");
    }
}

void confirm() {
    popup = Overlay::None;
    dirty = true;
    switch (confirmation) {
        case Confirm::DeleteLane: deleteLane(); break;
        case Confirm::NewProject: newProject(); break;
        case Confirm::DeleteProject: {
            if (!idle()) return;
            SdStream::Lock guard(sdStream);
            if (mounted && namedProject(picked) && SD.remove(picked)) {
                readPage();
                status("Project deleted");
            } else status("Cannot delete project", true);
            break;
        }
        case Confirm::DeleteSample: {
            SdStream::Lock guard(sdStream);
            if (sampleWritable(picked) && !inUse(picked) && !storedSampleReference(picked) && SD.remove(picked)) {
                if (!strcasecmp(takeSource, picked)) takeSource[0] = 0;
                readPage();
                status("WAV deleted");
            } else { ++ioWrite; status("Cannot delete WAV"); }
            break;
        }
        case Confirm::DiscardTake: clearTake(); status("Take discarded"); break;
        case Confirm::ReplaceTake: record(); break;
    }
}

void modal(KeyEvent event) {
    const auto action = event.action;
    if (action == Action::Back) { popup = Overlay::None; dirty = true; return; }
    if (popup == Overlay::Trim) {
        if (action == Action::Enter) {
            sampler.setTrim(trimFirst, trimLast);
            summarizeWaveform();
            popup = Overlay::None;
        } else if (action == Action::Up || action == Action::Down) trimOut = action == Action::Down;
        else if (action == Action::Right || action == Action::Left) {
            const int delta = int(sampler.rate / 50) * (action == Action::Right ? 1 : -1);
            if (trimOut) trimLast = std::clamp(int(trimLast) + delta, int(trimFirst + 1), int(sampler.frames));
            else trimFirst = std::clamp(int(trimFirst) + delta, 0, int(trimLast - 1));
        }
        dirty = true;
        return;
    }
    if (popup == Overlay::Text) {
        if (action == Action::Enter) { finishText(); dirty = true; return; }
        const auto length = std::strlen(textEntry);
        if (action == Action::Left && length) { textEntry[length - 1] = 0; dirty = true; return; }
        if (action != Action::Character) return;
        const char c = event.character;
        const size_t max = rename == Rename::Lane ? 3 : kFileNameSize - 1;
        if (length >= max || !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-' || (length && c == ' '))) return;
        textEntry[length] = c;
        textEntry[length + 1] = 0;
        dirty = true;
    } else if (popup == Overlay::Confirm) {
        if (action == Action::Enter) confirm();
    } else if (popup == Overlay::Adjust) {
        if (action == Action::Enter) { popup = Overlay::None; dirty = true; return; }
        const int delta = int(action == Action::Right || action == Action::Up) -
                          int(action == Action::Left || action == Action::Down);
        if (!delta) return;
        pga = std::clamp(int(pga) + delta, 0, 8);
        dirty = true;
    } else if (popup == Overlay::Menu || popup == Overlay::Help || popup == Overlay::Diagnostics) {
        const unsigned limit = popup == Overlay::Help ? std::size(helpLines) :
                               popup == Overlay::Diagnostics ? diagnosticsCount : menuSize();
        if (action == Action::Up && selected) { --selected; dirty = true; }
        if (action == Action::Down && selected + 1 < limit) { ++selected; dirty = true; }
        if (selected < modalPage) modalPage = selected;
        else if (selected >= modalPage + 6) modalPage = selected - 5;
        if (action == Action::Enter && popup == Overlay::Menu) doMenu();
    }
}

void handleSequencer(Action action) {
    if (action == Action::Up) {
        if (plus) plus = false;
        else if (track) --track;
    } else if (action == Action::Down) {
        if (track + 1 < song.count) ++track;
        else if (song.count < kTracks) plus = true;
    } else if (action == Action::Left && !plus) {
        if (step) --step;
    } else if (action == Action::Right && !plus) {
        if (step + 1 < kSteps) ++step;
    } else if (action == Action::Enter) {
        if (plus) openMenu(Menu::Add);
        else {
            lane().steps[bar] ^= 1u << step;
            if ((lane().steps[bar] & (1u << step)) && lane().binding.mode == SampleMode::Empty) status("Track has no sample");
            else status("");
            publish();
        }
    } else if (action == Action::Option && !plus) {
        openMenu(Menu::Track);
    } else if (!plus && (action == Action::TrackDown || action == Action::TrackUp)) {
        lane().volume = std::clamp(int(lane().volume) + (action == Action::TrackUp ? 1 : -1), 0, 100);
        publish();
    }
    dirty = true;
}

void handleSampler(Action action) {
    if (sampler.recording) {
        if (action == Action::Enter) record();
        if (action == Action::Back) {
            sampler.stopCapture(true);
            status("Discarding capture");
        }
        return;
    }
    if (action == Action::Left && samplerCursor) --samplerCursor;
    if (action == Action::Right && samplerCursor < 3) ++samplerCursor;
    if (action == Action::Option || (action == Action::Enter && samplerCursor == 2)) openMenu(Menu::Take);
    else if (action == Action::Enter && samplerCursor == 0) requestRecording();
    else if (action == Action::Enter && samplerCursor == 1) preview();
    else if (action == Action::Enter && samplerCursor == 3 && !busy() && sampler.length())
        openText(Rename::Save, "REC_0001");
    else if (action == Action::Back && sampler.previewing) sampler.stopPreview();
    dirty = true;
}

void dispatch(KeyEvent key) {
    const auto action = key.action;
    if (action == Action::None || exitPending) return;
    if (action == Action::Launcher) { leaveLauncher(); return; }
    if (popup != Overlay::None) { modal(key); return; }
    switch (action) {
        case Action::Help:
            selected = modalPage = 0;
            popup = Overlay::Help;
            dirty = true;
            return;
        case Action::Diagnostics:
            selected = modalPage = 0;
            popup = Overlay::Diagnostics;
            logDiagnostics();
            dirty = true;
            return;
        case Action::TestTone:
            if (idle() && scratchAvailable()) {
                mixTestTone(sampler.data(), kToneFrames);
                sampler.adopt(kToneFrames, kSampleRate);
                temporaryPreview = preview();
            }
            return;
        case Action::TestWave:
            if (tab == Tab::Library) {
                if (selectedAsset(picked)) previewFile(picked);
            } else {
                if (lane().binding.mode == SampleMode::Empty) { status("Select a sample before WAV test"); return; }
                if (lane().binding.mode == SampleMode::Stream && (!trackStreamReady || sdStream.buffer().fault())) {
                    status("STREAM unavailable  Fn+S remount");
                    return;
                }
                if (!busy() && renderTask) audio.audition(track);
            }
            return;
        case Action::TestMic: tab = Tab::Sampler; requestRecording(); dirty = true; return;
        case Action::Remount:
            if (!idle() || !park()) return;
            remount();
            resume();
            if (tab == Tab::Library) readPage();
            return;
        case Action::Transport: transport(); return;
        case Action::MasterDown:
        case Action::MasterUp:
            song.master = std::clamp(int(song.master) + (action == Action::MasterUp ? 1 : -1), 0, 100);
            if (sampler.previewing) M5Cardputer.Speaker.setChannelVolume(1, uint8_t(255 * std::sqrt(song.master / 100.0)));
            publish();
            return;
        case Action::BpmDown:
        case Action::BpmUp:
            song.bpm = std::clamp(int(song.bpm) + (action == Action::BpmUp ? 1 : -1), 40, 240);
            publish();
            return;
        case Action::SwingDown:
        case Action::SwingUp:
            song.swing = std::clamp(int(song.swing) + (action == Action::SwingUp ? 1 : -1), 50, 75);
            publish();
            return;
        case Action::BarDown:
        case Action::BarUp:
            if (tab == Tab::Sequencer) {
                bar = std::clamp(int(bar) + (action == Action::BarUp ? 1 : -1), 0, int(kReleaseBars - 1));
                dirty = true;
            }
            return;
        case Action::TabDown:
        case Action::TabUp:
            assignmentTarget = 0;
            tab = static_cast<Tab>((static_cast<unsigned>(tab) + (action == Action::TabUp ? 1 : 2)) % 3);
            status("");
            return;
        default: break;
    }
    if (tab == Tab::Sequencer) handleSequencer(action);
    else if (tab == Tab::Sampler) handleSampler(action);
    else browse(action);
}

const char* confirmationTitle() {
    switch (confirmation) {
        case Confirm::DeleteLane: return "Delete selected track?";
        case Confirm::DeleteSample: return "Delete selected WAV?";
        case Confirm::DiscardTake: return "Discard sampler take?";
        case Confirm::ReplaceTake: return "Replace unsaved take?";
        case Confirm::NewProject: return "Create a new project?";
        case Confirm::DeleteProject: return "Delete selected project?";
    }
    return "Confirm";
}

const char* itemLabel(unsigned item) {
    switch (menu) {
        case Menu::Track: return laneNames[item];
        case Menu::Sample: return sampleNames[item];
        case Menu::Take:
            if (item == 4 && song.count >= kTracks) return "Assign to new track [full]";
            return takeNames[item];
        case Menu::Add: return item == 0 ? "Add above" : "Add below";
        case Menu::Lanes: return song.lanes[item].name;
        case Menu::Project: return projectNames[item];
    }
    return "";
}

const char* menuTitle() {
    switch (menu) {
        case Menu::Track: return "TRACK";
        case Menu::Add: return "ADD TRACK";
        case Menu::Sample: return "WAV";
        case Menu::Take: return "SAMPLER";
        case Menu::Lanes: return "ASSIGN TO TRACK";
        case Menu::Project: return "PROJECT";
    }
    return "";
}

void diagnostic(unsigned number, char (&out)[39]) {
    const auto& binding = lane().binding;
    switch (number) {
        case 0:
            std::snprintf(out, sizeof(out), "RAM %uK free %uK min %uK max",
                          unsigned(heap_caps_get_free_size(internal) / 1024),
                          unsigned(heap_caps_get_minimum_free_size(internal) / 1024),
                          unsigned(heap_caps_get_largest_free_block(internal) / 1024));
            break;
        case 1:
            std::snprintf(out, sizeof(out), "PCM %u/%u KiB  Voices %u/24",
                          unsigned(kit.usedFrames() / 512), unsigned(kKitCapacity / 512), audio.voices());
            break;
        case 2:
            std::snprintf(out, sizeof(out), "Render avg %u  max %u us",
                          unsigned(audio.averageUs()), unsigned(audio.peakUs()));
            break;
        case 3:
            std::snprintf(out, sizeof(out), "Queue %u  Capture gaps %u",
                          unsigned(audio.underruns()), unsigned(sampler.gaps));
            break;
        case 4:
            std::snprintf(out, sizeof(out), "SD errors R %u W %u", unsigned(ioRead), unsigned(ioWrite));
            break;
        case 5:
            std::snprintf(out, sizeof(out), "Track ID %u  %u Hz  %u frames",
                          unsigned(lane().id), unsigned(binding.wave.rate), unsigned(binding.wave.frames));
            break;
        case 6:
            std::snprintf(out, sizeof(out), "Started %u  no PCM %u",
                          unsigned(audio.started(track)), unsigned(audio.missing(track)));
            break;
        case 7:
            std::snprintf(out, sizeof(out), "Load %u us  Audition %u us",
                          unsigned(lastLoadUs), unsigned(audio.triggerUs()));
            break;
        case 8:
            std::snprintf(out, sizeof(out), "CLIP %u  Limited %u",
                          unsigned(sampler.input.clipped), unsigned(audio.limitedFrames()));
            break;
        case 9:
            std::snprintf(out, sizeof(out), "Sample %u %s %s",
                          unsigned(binding.id), modeName(binding.mode),
                          binding.mode == SampleMode::Empty ? "" :
                          binding.mode == SampleMode::Stream && !trackStreamReady ? "ERROR" : "READY");
            break;
        case 10:
            std::snprintf(out, sizeof(out), "Streams %u  Buffered %u frames",
                          unsigned(sdStream.buffer().active()), unsigned(sdStream.buffer().bufferedFrames()));
            break;
        case 11:
            std::snprintf(out, sizeof(out), "SD read %u avg %u max us",
                          unsigned(sdStream.meanReadUs()), unsigned(sdStream.maxReadUs()));
            break;
        case 12:
            std::snprintf(out, sizeof(out), "Stream errors %u  Underruns %u",
                          unsigned(sdStream.errors()), unsigned(sdStream.buffer().underruns()));
            break;
        case 13:
            std::snprintf(out, sizeof(out), "DMA %uK free  %uK largest",
                          unsigned(heap_caps_get_free_size(dma) / 1024),
                          unsigned(heap_caps_get_largest_free_block(dma) / 1024));
            break;
        case 14: std::snprintf(out, sizeof(out), "Ring 8 KiB  Attack 4 KiB"); break;
        case 15: std::snprintf(out, sizeof(out), "Session %s",
                              observedProject == savedProject ? "SAVED" : "PENDING"); break;
        default: std::snprintf(out, sizeof(out), "%.38s", lane().source[0] ? lane().source : "No assigned sample"); break;
    }
}

void render() {
    ViewData view;
    view.song = &song;
    view.tab = tab;
    view.overlay = popup;
    view.playing = playing;
    view.mounted = mounted;
    view.adding = plus;
    view.track = track;
    view.step = step;
    view.bar = bar;
    view.position = playing ? audio.playPosition() : -1;
    view.message = message;
    view.warning = messageWarning;
    view.samplerCursor = samplerCursor;
    view.fileName = takeName;
    view.waveform = &waveform;
    view.durationMs = sampler.frames * 1000 / sampler.rate;
    view.rawFrames = sampler.frames;
    view.rate = sampler.rate;
    view.inFrame = popup == Overlay::Trim ? trimFirst : sampler.first;
    view.outFrame = popup == Overlay::Trim ? trimLast : sampler.last;
    view.inMs = view.inFrame * 1000 / sampler.rate;
    view.outMs = view.outFrame * 1000 / sampler.rate;
    view.trimOut = trimOut;
    view.pga = pga * 3;
    view.peakDb = std::lround(dbfs(sampler.input.peak));
    view.rmsDb = std::lround(dbfs(sampler.input.rms));
    view.recording = sampler.recording;
    view.previewing = sampler.previewing;
    view.clip = sampler.input.clipped != 0;
    view.metadata = metadata;

    char breadcrumbs[40], optionText[6][39], trackMenu[26], projectLabels[3][34];
    if (tab == Tab::Library) {
        view.fileCursor = row;
        if (library < 0) {
            view.rows = std::size(sourceNames);
            constexpr uint16_t colors[]{amber, red, mint, accent};
            for (unsigned i = 0; i < view.rows; ++i) view.files[i] = {sourceNames[i], true, colors[i]};
        } else {
            const char* tail = directory;
            const size_t size = std::strlen(directory);
            if (size > 34) tail = directory + size - 34;
            std::snprintf(breadcrumbs, sizeof(breadcrumbs), "%s%s", tail != directory ? "..." : "", tail);
            view.folder = breadcrumbs;
            const unsigned lead = browsingProjects() ? 1 : 0;
            view.rows = filePage.count + lead;
            if (lead) view.files[0] = {"+ New Project", false, amber};
            for (unsigned i = 0; i < filePage.count; ++i) {
                const auto* label = shortName(filePage.rows[i].path);
                if (lead) {
                    const auto length = std::min<size_t>(33, std::strlen(label) - std::strlen(kProjectSuffix));
                    std::snprintf(projectLabels[i], sizeof(projectLabels[i]), "%.*s", int(length), label);
                    label = projectLabels[i];
                }
                view.files[i + lead] = {label, filePage.rows[i].directory};
            }
        }
    }
    view.input = textEntry;
    if (popup == Overlay::Text) {
        view.overlayTitle = rename == Rename::Lane ? "TRACK NAME - 3 CHARACTERS" :
                            rename == Rename::Sample ? "RENAME WAV" : rename == Rename::Project ? "RENAME PROJECT" :
                            rename == Rename::SaveProject ? "SAVE PROJECT AS" : "SAVE WAV";
    } else if (popup == Overlay::Confirm) {
        view.overlayTitle = confirmationTitle();
        view.input = confirmation == Confirm::DeleteSample || confirmation == Confirm::DeleteProject ? shortName(picked) : "";
    } else if (popup == Overlay::Adjust) {
        view.overlayTitle = "INPUT PGA";
        std::snprintf(optionText[0], sizeof(optionText[0]), "+%u dB", pga * 3);
        view.input = optionText[0];
    } else if (popup == Overlay::Menu || popup == Overlay::Help || popup == Overlay::Diagnostics) {
        const unsigned total = popup == Overlay::Menu ? menuSize() :
                               popup == Overlay::Help ? std::size(helpLines) : diagnosticsCount;
        view.overlayTitle = popup == Overlay::Menu ? menuTitle() :
                            popup == Overlay::Help ? "KEYBOARD HELP" : "DIAGNOSTICS  v0.3.4";
        if (popup == Overlay::Menu && menu == Menu::Track) {
            std::snprintf(trackMenu, sizeof(trackMenu), "TRACK %02u / %.3s", track + 1, lane().name);
            view.overlayTitle = trackMenu;
        }
        view.optionCount = std::min(6u, total - modalPage);
        view.optionCursor = selected - modalPage;
        for (unsigned i = 0; i < view.optionCount; ++i) {
            const auto item = modalPage + i;
            if (popup == Overlay::Menu && menu == Menu::Lanes)
                std::snprintf(optionText[i], sizeof(optionText[i]), "%u  %s", item + 1, song.lanes[item].name);
            else if (popup == Overlay::Menu)
                std::snprintf(optionText[i], sizeof(optionText[i]), "%s", itemLabel(item));
            else if (popup == Overlay::Diagnostics) diagnostic(item, optionText[i]);
            else
                std::snprintf(optionText[i], sizeof(optionText[i]), "%-9s %s",
                              helpLines[item].keys, helpLines[item].purpose);
            view.options[i] = optionText[i];
            if (popup == Overlay::Menu && !std::strncmp(optionText[i], "Delete", 6)) view.warningOptions |= 1u << i;
        }
    }
    compose(view, scene);
    display.show(scene);
    shownPosition = view.position;
    dirty = false;
}

} // namespace

void setup() {
    Serial.begin(115200);
    auto cfg = M5.config();
    cfg.internal_spk = true;
    cfg.internal_mic = true;
    cfg.internal_imu = false;
    M5Cardputer.begin(cfg, false);
    if (M5.getBoard() != m5::board_t::board_M5CardputerADV) {
        M5Cardputer.Display.println("Cardputer ADV required");
        return;
    }
    M5Cardputer.Keyboard.begin();
    M5Cardputer.Display.setRotation(1);
    if (!display.begin()) { M5Cardputer.Display.println("Display buffer unavailable"); return; }
    codec = M5.In_I2C.scanID(adv::kCodecAddress);
    speakerOn = beginOutput();
    if (speakerOn) renderTask = audio.begin();
    sdBus.begin(adv::kSdSck, adv::kSdMiso, adv::kSdMosi, adv::kSdCs);
    sdStream.begin();
    mountSd();
    observedProject = savedProject = namedBaseline = projectFingerprint(project);
    if (mounted) {
        SdStream::Lock guard(sdStream);
        ProjectData restored;
        if (loadSession(restored) && park()) {
            startProject(restored, false);
            savedProject = observedProject;
            resume();
        } else if (SD.exists("/CardGroove/Config/SESSION_A.CGP") ||
                   SD.exists("/CardGroove/Config/SESSION_B.CGP")) {
            status("No valid saved session", true);
        }
    }
    if (!speakerOn || !renderTask) status("Audio init failed  Fn+D diagnostics", true);
    else if (mounted && !storage) status("SD folders unavailable");
    ready = true;
    publish();
    render();
}

void loop() {
    if (!ready) { delay(100); return; }
    M5.update();
    pollSampler();
    pollStream();
    dispatch(input.read(popup == Overlay::Text));
    const auto now = millis();
    if (exitPending) pollExit();
    else pollAutosave(now);
    if (now - repaintAfter >= 100 &&
        ((tab == Tab::Sampler && sampler.recording) || popup == Overlay::Diagnostics)) {
        repaintAfter = now;
        if (tab == Tab::Sampler && sampler.recording) summarizeWaveform();
        dirty = true;
    }
    if (dirty || (tab == Tab::Sequencer && playing && shownPosition != audio.playPosition())) render();
    delay(4);
}

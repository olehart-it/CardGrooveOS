#include "Projects.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace groove {
namespace {
constexpr char sessionA[] = "/CardGroove/Config/SESSION_A.CGP";
constexpr char sessionB[] = "/CardGroove/Config/SESSION_B.CGP";
constexpr size_t headerSize = 16 + kFileNameSize;
constexpr size_t laneSize = 4 + 4 + 1 + kReleaseBars * 2 + kPathSize;
static_assert(kProjectBytes == headerSize + laneSize * kTracks + 4);

void writeNumber(uint8_t*& out, uint32_t value, unsigned width) {
    for (unsigned i = 0; i < width; ++i) *out++ = value >> (8 * i);
}

uint32_t readNumber(const uint8_t*& in, unsigned width) {
    uint32_t value = 0;
    for (unsigned i = 0; i < width; ++i) value |= uint32_t{*in++} << (8 * i);
    return value;
}

void writeString(uint8_t*& out, const char* text, size_t width) {
    std::memset(out, 0, width);
    std::memcpy(out, text, std::min(std::strlen(text), width - 1));
    out += width;
}

bool readString(const uint8_t*& in, char* text, size_t width) {
    const auto* end = static_cast<const uint8_t*>(std::memchr(in, 0, width));
    if (!end) return false;
    std::memset(text, 0, width);
    std::memcpy(text, in, end - in);
    in += width;
    return true;
}

bool readFile(const char* path, ProjectBytes& bytes, size_t& size) {
    File file = SD.open(path, FILE_READ);
    if (!file || file.isDirectory()) return false;
    size = file.size();
    return size <= bytes.size() && file.read(bytes.data(), size) == size;
}

const char* writeFile(const char* path, const ProjectData& project, bool slot) {
    ProjectBytes data;
    const auto size = encodeProject(project, data);
    if (!size) return "Invalid project data";
    StagedFile file(path, slot);
    if (file.append(data.data(), size)) file.commit(size);
    return file.error();
}

bool newer(uint32_t a, uint32_t b) {
    const auto distance = a - b;
    return distance && distance < 0x80000000u;
}

struct Slot {
    bool valid = false;
    uint32_t generation = 0;
};

Slot checkSlot(const char* path) {
    ProjectData data;
    if (!readProject(path, data)) return {};
    return {true, data.generation};
}

bool contains(const ProjectData& project, const char* path) {
    for (unsigned i = 0; i < project.song.count; ++i)
        if (!strcasecmp(project.song.lanes[i].source, path)) return true;
    return false;
}

} // namespace

std::array<uint8_t, kTracks> projectLoadOrder(const std::array<uint32_t, kTracks>& frames) {
    std::array<uint8_t, kTracks> order{};
    for (unsigned i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](uint8_t a, uint8_t b) {
        return frames[a] == frames[b] ? a < b : frames[a] < frames[b];
    });
    return order;
}

size_t encodeProject(const ProjectData& project, ProjectBytes& out) {
    const auto& song = project.song;
    if (!song.count || song.count > kTracks || !validName(project.name)) return 0;
    auto* p = out.data();
    std::memcpy(p, "CGP4", 4);
    p += 4;
    *p++ = 1;
    *p++ = song.count;
    *p++ = kReleaseBars;
    *p++ = song.swing;
    *p++ = song.master;
    *p++ = 0;
    writeNumber(p, song.bpm, 2);
    writeNumber(p, project.generation, 4);
    writeString(p, project.name, kFileNameSize);
    for (unsigned i = 0; i < song.count; ++i) {
        const auto& lane = song.lanes[i];
        writeNumber(p, lane.id, 4);
        writeString(p, lane.name, sizeof(lane.name));
        *p++ = lane.volume;
        for (unsigned bar = 0; bar < kReleaseBars; ++bar) writeNumber(p, lane.steps[bar], 2);
        writeString(p, lane.source, kPathSize);
    }
    writeNumber(p, ~updateCrc(UINT32_MAX, out.data(), p - out.data()), 4);
    return p - out.data();
}

bool decodeProject(const ProjectBytes& data, size_t size, ProjectData& project) {
    if (size < headerSize + laneSize + 4 || size > data.size() ||
        std::memcmp(data.data(), "CGP4", 4) || data[4] != 1 || data[6] != kReleaseBars ||
        data[5] < 1 || data[5] > kTracks || size != headerSize + laneSize * data[5] + 4) return false;
    const auto* end = data.data() + size - 4;
    const auto* tail = end;
    if (readNumber(tail, 4) != ~updateCrc(UINT32_MAX, data.data(), size - 4)) return false;
    ProjectData result;
    result.song.count = data[5];
    result.song.swing = data[7];
    result.song.master = data[8];
    const auto* p = data.data() + 10;
    result.song.bpm = readNumber(p, 2);
    result.generation = readNumber(p, 4);
    if (data[9] || result.song.swing < 50 || result.song.swing > 75 || result.song.master > 100 ||
        result.song.bpm < 40 || result.song.bpm > 240 ||
        !readString(p, result.name, kFileNameSize) || !validName(result.name)) return false;
    TrackId highest = 0;
    for (unsigned i = 0; i < result.song.count; ++i) {
        auto& lane = result.song.lanes[i];
        lane.id = readNumber(p, 4);
        if (!lane.id || lane.id > 0x7fffffffu || !readString(p, lane.name, sizeof(lane.name)) ||
            !validName(lane.name)) return false;
        for (unsigned j = 0; j < i; ++j) if (lane.id == result.song.lanes[j].id) return false;
        highest = std::max(highest, lane.id);
        lane.volume = *p++;
        if (lane.volume > 100) return false;
        for (unsigned bar = 0; bar < kReleaseBars; ++bar) lane.steps[bar] = readNumber(p, 2);
        if (!readString(p, lane.source, kPathSize) ||
            (*lane.source && (!safePath(lane.source) || !hasExtension(lane.source, ".wav")))) return false;
    }
    result.song.restoreNextId(highest + 1);
    project = result;
    return true;
}

uint32_t projectFingerprint(const ProjectData& project) {
    ProjectBytes bytes;
    const auto size = encodeProject(project, bytes);
    if (!size) return 0;
    // The generation is an envelope field and does not change the composition.
    std::memset(bytes.data() + 12, 0, 4);
    return ~updateCrc(UINT32_MAX, bytes.data(), size - 4);
}

bool readProject(const char* path, ProjectData& out) {
    ProjectBytes bytes;
    size_t size = 0;
    return readFile(path, bytes, size) && decodeProject(bytes, size, out);
}

const char* writeProject(const char* path, const ProjectData& project) {
    return namedProject(path) ? writeFile(path, project, false) : "Project path invalid";
}

bool loadSession(ProjectData& out) {
    const auto a = checkSlot(sessionA), b = checkSlot(sessionB);
    if (b.valid && (!a.valid || newer(b.generation, a.generation))) return readProject(sessionB, out);
    return a.valid && readProject(sessionA, out);
}

const char* saveSession(const ProjectData& project) {
    if (!ensureDirectory("/CardGroove") || !ensureDirectory(kConfig)) return "Session folder unavailable";
    const auto a = checkSlot(sessionA), b = checkSlot(sessionB);
    const bool useB = a.valid && (!b.valid || !newer(b.generation, a.generation));
    const auto* path = useB ? sessionB : sessionA;
    char part[kPathSize];
    std::snprintf(part, sizeof(part), "%s.part", path);
    if (SD.exists(part) && !SD.remove(part)) return "Session temp unavailable";
    ProjectData next = project;
    const auto& previous = useB ? a : b;
    next.generation = previous.valid ? previous.generation + 1 : 1;
    return writeFile(path, next, true);
}

bool namedProject(const char* path) {
    const auto length = std::strlen(kProjects);
    return !strncasecmp(path, kProjects, length) && path[length] == '/' &&
           !std::strchr(path + length + 1, '/') && safePath(path) && hasExtension(path, kProjectSuffix);
}

bool projectPath(const char* name, char (&path)[kPathSize]) {
    if (!validName(name)) return false;
    const int length = std::snprintf(path, sizeof(path), "%s/%s%s", kProjects, name, kProjectSuffix);
    return length > 0 && length < int(sizeof(path));
}

bool storedSampleReference(const char* path) {
    ProjectData project;
    for (const auto* slot : {sessionA, sessionB})
        if (readProject(slot, project) && contains(project, path)) return true;
    File directory = SD.open(kProjects, FILE_READ);
    if (!directory || !directory.isDirectory()) return true;
    for (File file = directory.openNextFile(); file; file = directory.openNextFile()) {
        const char* entry = file.path();
        if (entry && namedProject(entry) && !file.isDirectory() &&
            readProject(entry, project) && contains(project, path)) return true;
    }
    return false;
}

} // namespace groove

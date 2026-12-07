#include "Storage.hpp"
#include "../audio/SampleEdit.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace groove {
namespace {
bool temporaryPath(const char* target, char (&out)[kPathSize]) {
    const int size = std::snprintf(out, sizeof(out), "%s.part", target);
    return size > 0 && size < int(sizeof(out)) && !SD.exists(target) && !SD.exists(out);
}

bool under(const char* path, const char* folder) {
    const size_t n = std::strlen(folder);
    return strncasecmp(path, folder, n) == 0 && path[n] == '/';
}


}

uint64_t FileSource::size() const {
    // Arduino-ESP32 VFS forwards seek() to fseek with a signed 32-bit offset.
    return std::min<uint64_t>(file_.size(), INT32_MAX);
}

bool FileSource::readAt(uint64_t offset, uint8_t* output, size_t count) {
    if (offset > INT32_MAX || count > INT32_MAX - offset) return false;
    if (file_.position() != offset && !file_.seek(static_cast<uint32_t>(offset))) return false;
    return file_.read(output, count) == count;
}

bool ensureDirectory(const char* path) {
    if (!SD.exists(path)) return SD.mkdir(path);
    File dir = SD.open(path, FILE_READ);
    return dir && dir.isDirectory();
}

bool createDirectories() {
    bool ok = true;
    for (const char* path : {"/CardGroove", kRecordings, kSamples, kExports, kConfig, kProjects})
        ok &= ensureDirectory(path);
    return ok;
}

const char* shortName(const char* path) {
    const auto* slash = std::strrchr(path, '/');
    return slash ? slash + 1 : path;
}

bool hasExtension(const char* path, const char* extension) {
    const size_t length = std::strlen(path);
    const size_t ext = std::strlen(extension);
    return length > ext && strcasecmp(path + length - ext, extension) == 0;
}

bool listDirectory(const char* directory, unsigned page, Page& result, bool projects) {
    result = {};
    File dir = SD.open(directory, FILE_READ);
    if (!dir || !dir.isDirectory()) return false;
    const unsigned limit = projects ? kPageSize - 1 : kPageSize;
    unsigned skipped = 0;
    for (File file = dir.openNextFile(); file; file = dir.openNextFile()) {
        const char* path = file.path();
        if (!path || std::strlen(path) >= kPathSize || !safePath(path) || shortName(path)[0] == '.') continue;
        const bool folder = file.isDirectory();
        if (projects ? (folder || !hasExtension(path, ".cgp")) : (!folder && !hasExtension(path, ".wav"))) continue;
        if (skipped < page * kPageSize) { ++skipped; continue; }
        if (result.count == limit) { result.next = true; break; }
        auto& row = result.rows[result.count++];
        std::strcpy(row.path, path);
        row.size = file.size();
        row.directory = folder;
    }
    return true;
}

bool uniquePath(const char* directory, const char* name, const char* suffix, char (&path)[kPathSize]) {
    if (!validName(name) &&
        (std::strcmp(directory, kExports) || std::strlen(name) > 31 || !*name ||
         std::strspn(name, " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != std::strlen(name))) return false;
    for (unsigned index = 0; index <= 9999; ++index) {
        const bool numberedRecording = !std::strcmp(directory, kRecordings) && !strcasecmp(name, "REC_0001");
        const int chars = numberedRecording ? std::snprintf(path, sizeof(path), "%s/REC_%04u%s", directory, index + 1, suffix)
            : index ? std::snprintf(path, sizeof(path), "%s/%s_%04u%s", directory, name, index, suffix)
                    : std::snprintf(path, sizeof(path), "%s/%s%s", directory, name, suffix);
        if (chars <= 0 || chars + 5 >= int(sizeof(path))) return false;
        char temporary[kPathSize];
        if (temporaryPath(path, temporary)) return true;
    }
    return false;
}

bool sampleWritable(const char* path) {
    return safePath(path) && hasExtension(path, ".wav") &&
           (under(path, kSamples) || under(path, kRecordings));
}

bool renameSample(const char* path, const char* name, char (&target)[kPathSize]) {
    if (!sampleWritable(path) || !validName(name)) return false;
    const auto leaf = shortName(path);
    const int size = std::snprintf(target, sizeof(target), "%.*s%s.wav", int(leaf - path), path, name);
    return size > 0 && size < int(sizeof(target)) && !SD.exists(target) && SD.rename(path, target);
}

uint32_t updateCrc(uint32_t state, const uint8_t* data, size_t size) {
    while (size--) {
        state ^= *data++;
        for (unsigned bit = 0; bit < 8; ++bit)
            state = (state >> 1) ^ ((state & 1) ? 0xedb88320u : 0);
    }
    return state;
}

StagedFile::StagedFile(const char* target, bool replace) : target_(target), replace_(replace) {
    const int size = std::snprintf(part_, sizeof(part_), "%s.part", target);
    if (size <= 0 || size >= int(sizeof(part_))) { error_ = "Temp path invalid"; return; }
    if (!replace && SD.exists(target)) { error_ = "File already exists"; return; }
    if (SD.exists(part_)) { error_ = "Temporary file exists"; return; }
    file_ = SD.open(part_, FILE_WRITE);
    ownsPart_ = file_ && !file_.isDirectory();
    if (!ownsPart_) error_ = "SD open failed";
}

StagedFile::~StagedFile() {
    file_.close();
    if (ownsPart_) SD.remove(part_);
}

bool StagedFile::append(const void* data, size_t size) {
    if (error_) return false;
    const auto* bytes = static_cast<const uint8_t*>(data);
    if (file_.write(bytes, size) != size) { error_ = "SD short write"; return false; }
    crc_ = updateCrc(crc_, bytes, size);
    size_ += size;
    return true;
}

bool StagedFile::commit(uint32_t expectedSize) {
    if (error_) return false;
    file_.flush();
    file_.close();
    File verify = SD.open(part_, FILE_READ);
    if (!verify || size_ != expectedSize || verify.size() != expectedSize) {
        error_ = "SD size/close check failed";
        return false;
    }
    uint8_t bytes[512];
    uint32_t crc = UINT32_MAX;
    for (uint32_t left = expectedSize; left;) {
        const auto count = std::min<size_t>(left, sizeof(bytes));
        if (verify.read(bytes, count) != count) { error_ = "SD readback failed"; return false; }
        crc = updateCrc(crc, bytes, count);
        left -= count;
    }
    verify.close();
    if (crc != crc_) { error_ = "SD checksum mismatch"; return false; }
    if ((SD.exists(target_) && (!replace_ || !SD.remove(target_))) || !SD.rename(part_, target_)) {
        error_ = "SD rename failed";
        return false;
    }
    ownsPart_ = false;
    return true;
}

bool saveWave(const char* path, const int16_t* data, uint32_t count, uint32_t rate, uint32_t gain) {
    if (!count) return false;
    StagedFile file(path);
    uint8_t header[44];
    writeWaveHeader(header, rate, count);
    if (!file.append(header, sizeof(header))) return false;
    int16_t block[256];
    for (uint32_t offset = 0; offset < count;) {
        const auto n = std::min<uint32_t>(256, count - offset);
        for (uint32_t i = 0; i < n; ++i) block[i] = scaled(data[offset + i], gain);
        if (!file.append(block, n * sizeof(int16_t))) return false;
        offset += n;
    }
    return file.commit(sizeof(header) + count * 2);
}

const char* saveMidiError(const char* path, const uint8_t* data, size_t size) {
    if (size < 22 || std::memcmp(data, "MThd", 4) || std::memcmp(data + 14, "MTrk", 4))
        return "Invalid MIDI data";
    const auto trackBytes = uint32_t{data[18]} << 24 | uint32_t{data[19]} << 16 |
                            uint32_t{data[20]} << 8 | data[21];
    if (trackBytes != size - 22) return "Invalid MIDI track length";
    StagedFile file(path);
    if (file.append(data, size)) file.commit(size);
    return file.error();
}

bool validName(const char* name) {
    for (size_t i = 0; i < kFileNameSize; ++i) {
        const char c = name[i];
        if (!c) return i > 0 && name[i - 1] != ' ';
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || (i && c == ' '))) return false;
    }
    return false;
}

bool safePath(const char* path) {
    if (*path++ != '/') return false;
    const char* first = path;
    for (; *path; ++path) {
        const auto c = static_cast<unsigned char>(*path);
        if (c < 32 || c == 127 || c == '\\' || c == ':') return false;
        if (c != '/') continue;
        if (path == first || (path - first == 1 && first[0] == '.') ||
            (path - first == 2 && first[0] == '.' && first[1] == '.')) return false;
        first = path + 1;
    }
    return path != first && std::strcmp(first, ".") && std::strcmp(first, "..");
}

} // namespace groove

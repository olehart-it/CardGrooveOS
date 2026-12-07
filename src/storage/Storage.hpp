#pragma once

#include <SD.h>
#include "../arrangement/Arrangement.hpp"

namespace groove {

constexpr char kRecordings[] = "/CardGroove/Recordings";
constexpr char kSamples[] = "/CardGroove/Samples";
constexpr char kProjects[] = "/CardGroove/Projects";
constexpr char kConfig[] = "/CardGroove/Config";
constexpr char kExports[] = "/CardGroove/Exports";
constexpr size_t kFileNameSize = 21;
constexpr int kPageSize = 4;

class FileSource final : public WaveSource {
public:
    explicit FileSource(File& file) : file_(file) {}
    uint64_t size() const override;
    bool readAt(uint64_t offset, uint8_t* output, size_t count) override;

private:
    File& file_;
};

struct Entry {
    char path[kPathSize]{};
    uint32_t size = 0;
    bool directory = false;
};

struct Page {
    Entry rows[kPageSize]{};
    uint8_t count = 0;
    bool next = false;
};

bool ensureDirectory(const char* path);
bool createDirectories();
bool listDirectory(const char* directory, unsigned page, Page& result, bool projects = false);
bool uniquePath(const char* directory, const char* name, const char* suffix, char (&path)[kPathSize]);
bool sampleWritable(const char* path);
bool renameSample(const char* path, const char* name, char (&target)[kPathSize]);
bool saveWave(const char* path, const int16_t* data, uint32_t count, uint32_t rate, uint32_t gain);
const char* saveMidiError(const char* path, const uint8_t* data, size_t size);
inline bool saveMidi(const char* path, const uint8_t* data, size_t size) {
    return saveMidiError(path, data, size) == nullptr;
}
uint32_t updateCrc(uint32_t state, const uint8_t* data, size_t size);

class StagedFile {
public:
    explicit StagedFile(const char* target, bool replace = false);
    ~StagedFile();
    StagedFile(const StagedFile&) = delete;
    StagedFile& operator=(const StagedFile&) = delete;
    bool append(const void* data, size_t size);
    bool commit(uint32_t expectedSize);
    const char* error() const { return error_; }

private:
    File file_;
    const char* target_;
    char part_[kPathSize]{};
    bool replace_;
    bool ownsPart_ = false;
    const char* error_ = nullptr;
    uint32_t size_ = 0;
    uint32_t crc_ = UINT32_MAX;
};
bool safePath(const char* path);
bool validName(const char* name);
const char* shortName(const char* path);
bool hasExtension(const char* path, const char* extension);

} // namespace groove

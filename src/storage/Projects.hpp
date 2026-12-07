#pragma once

#include "Storage.hpp"

namespace groove {

constexpr char kProjectSuffix[] = ".cgp";
constexpr size_t kProjectBytes = 16 + kFileNameSize + kTracks * (4 + 4 + 1 + kReleaseBars * 2 + kPathSize) + 4;

struct ProjectData {
    Arrangement song;
    char name[kFileNameSize] = "Untitled";
    uint32_t generation = 0;
};

using ProjectBytes = std::array<uint8_t, kProjectBytes>;

std::array<uint8_t, kTracks> projectLoadOrder(const std::array<uint32_t, kTracks>& frames);
size_t encodeProject(const ProjectData& project, ProjectBytes& out);
bool decodeProject(const ProjectBytes& bytes, size_t size, ProjectData& project);
uint32_t projectFingerprint(const ProjectData& project);
bool readProject(const char* path, ProjectData& out);
const char* writeProject(const char* path, const ProjectData& project);
bool loadSession(ProjectData& out);
const char* saveSession(const ProjectData& project);
bool storedSampleReference(const char* path);
bool projectPath(const char* name, char (&path)[kPathSize]);
bool namedProject(const char* path);

} // namespace groove

#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

constexpr auto FILE_READ = "r";
constexpr auto FILE_WRITE = "w";
constexpr auto FILE_APPEND = "a";

class File {
    struct Data {
        std::string path, local, leaf;
        std::fstream f;
        bool dir = false, ok = false;
        size_t next = 0, writable = SIZE_MAX;
        std::vector<std::string> files;
    };
    std::shared_ptr<Data> p;
public:
    File() = default;
    File(const std::string& path, const std::string& local, const char* mode, size_t budget = SIZE_MAX) : p(std::make_shared<Data>()) {
        p->writable = budget;
        p->path=path; p->local=local; p->leaf=std::filesystem::path(local).filename().string();
        if (std::filesystem::is_directory(local)) {
            p->dir=p->ok=true;
            for (const auto& file : std::filesystem::directory_iterator(local))
                p->files.push_back(file.path().filename().string());
        } else {
            auto perm=std::ios::binary;
            if (*mode == 'r') perm |= std::ios::in;
            if (*mode == 'w') perm |= std::ios::out|std::ios::trunc;
            if (*mode == 'a') perm |= std::ios::out|std::ios::app;
            p->f.open(local,perm);p->ok=p->f.is_open();
        }
    }
    explicit operator bool() const { return p && p->ok; }
    bool isDirectory() const { return p && p->dir; }
    const char* path() const { return p ? p->path.c_str() : nullptr; }
    const char* name() const { return p ? p->leaf.c_str() : ""; }
    size_t size() const { return std::filesystem::is_regular_file(p->local) ? std::filesystem::file_size(p->local) : 0; }
    size_t position() const { return p->f.tellg(); }
    bool seek(uint32_t at) { return bool(p->f.seekg(at)); }
    size_t read(uint8_t* out,size_t count) { p->f.read(reinterpret_cast<char*>(out),count);return p->f.gcount(); }
    size_t write(const uint8_t* in, size_t count) {
        count = std::min(p->writable, count);
        p->f.write(reinterpret_cast<const char*>(in), count);
        p->writable -= count;
        return p->f ? count : 0;
    }
    void flush() { if (p) p->f.flush(); }
    void close() { if (p && p->f.is_open()) p->f.close(); p.reset(); }
    File openNextFile() {
        if(p->next==p->files.size()) return {};
        const auto leaf=p->files[p->next++];
        return File((p->path=="/"?"":p->path)+"/"+leaf,p->local+"/"+leaf,FILE_READ);
    }
};

struct FakeSD {
    std::string root, failOpen, failRename;
    size_t writable = SIZE_MAX;
    std::string local(const char* path) const { return root+path; }
    bool exists(const char* path) const { return std::filesystem::exists(local(path)); }
    bool remove(const char* path) { return std::filesystem::is_regular_file(local(path)) && std::filesystem::remove(local(path)); }
    bool mkdir(const char* path) { return std::filesystem::create_directory(local(path)); }
    File open(const char* path, const char* mode = FILE_READ) {
        if (path == failOpen) return {};
        return File(path, local(path), mode, writable);
    }
    bool rename(const char* from,const char* to) {
        if (to == failRename) return false;
        std::error_code result;
        std::filesystem::rename(local(from),local(to),result);
        return !result;
    }
};
extern FakeSD SD;

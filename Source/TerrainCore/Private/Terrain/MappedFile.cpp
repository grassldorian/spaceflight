#include "Terrain/MappedFile.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#pragma warning(push, 0)
#include <windows.h>
#pragma warning(pop)
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace terrain {

namespace {

bool Fail(std::string* error, const std::string& message) {
    if (error) {
        *error = message;
    }
    return false;
}

#if defined(_WIN32)
std::wstring Wide(const std::string& path) {
    const int length = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring out(length > 0 ? static_cast<size_t>(length) : 1u, L'\0');
    if (length > 0) {
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, out.data(), length);
    }
    out.resize(out.size() - 1);  // the terminator
    return out;
}
#endif

}  // namespace

MappedFile::~MappedFile() {
    Close();
}

bool MappedFile::Open(const std::string& path, std::string* error) {
    Close();
#if defined(_WIN32)
    HANDLE file = CreateFileW(Wide(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return Fail(error, "cannot open " + path);
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0) {
        CloseHandle(file);
        return Fail(error, path + " is empty");
    }
    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    void* data = mapping ? MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0) : nullptr;
    if (!data) {
        if (mapping) {
            CloseHandle(mapping);
        }
        CloseHandle(file);
        return Fail(error, "cannot map " + path);
    }
    file_ = file;
    mapping_ = mapping;
    data_ = data;
    size_ = static_cast<uint64_t>(size.QuadPart);
#else
    const int fd = open(path.c_str(), O_RDONLY);
    struct stat info {};
    if (fd < 0 || fstat(fd, &info) != 0 || info.st_size <= 0) {
        if (fd >= 0) {
            close(fd);
        }
        return Fail(error, "cannot open " + path);
    }
    void* data = mmap(nullptr, static_cast<size_t>(info.st_size), PROT_READ, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        close(fd);
        return Fail(error, "cannot map " + path);
    }
    descriptor_ = fd;
    data_ = data;
    size_ = static_cast<uint64_t>(info.st_size);
#endif
    writable_ = false;
    return true;
}

bool MappedFile::Create(const std::string& path, uint64_t bytes, std::string* error) {
    return Make(path, bytes, error, false);
}

bool MappedFile::CreateTemporary(const std::string& path, uint64_t bytes, std::string* error) {
    return Make(path, bytes, error, true);
}

bool MappedFile::Make(const std::string& path, uint64_t bytes, std::string* error, bool temporary) {
    Close();
    if (bytes == 0) {
        return Fail(error, "nothing to make at " + path);
    }
#if defined(_WIN32)
    const DWORD attributes = temporary ? FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE : FILE_ATTRIBUTE_NORMAL;
    HANDLE file = CreateFileW(Wide(path).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, attributes, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return Fail(error, "cannot make " + path);
    }
    // Mapping more than the file holds makes it that long, filled with zeros.
    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READWRITE, static_cast<DWORD>(bytes >> 32), static_cast<DWORD>(bytes & 0xffffffffu), nullptr);
    void* data = mapping ? MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, 0) : nullptr;
    if (!data) {
        if (mapping) {
            CloseHandle(mapping);
        }
        CloseHandle(file);
        return Fail(error, "cannot map " + path + " for writing");
    }
    file_ = file;
    mapping_ = mapping;
    data_ = data;
#else
    const int fd = open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd < 0 || ftruncate(fd, static_cast<off_t>(bytes)) != 0) {
        if (fd >= 0) {
            close(fd);
        }
        return Fail(error, "cannot make " + path);
    }
    void* data = mmap(nullptr, static_cast<size_t>(bytes), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        close(fd);
        return Fail(error, "cannot map " + path + " for writing");
    }
    if (temporary) {
        unlink(path.c_str());  // the mapping keeps it while it lasts
    }
    descriptor_ = fd;
    data_ = data;
#endif
    size_ = bytes;
    writable_ = true;
    return true;
}

void MappedFile::Close() {
#if defined(_WIN32)
    if (data_) {
        UnmapViewOfFile(data_);
    }
    if (mapping_) {
        CloseHandle(static_cast<HANDLE>(mapping_));
    }
    if (file_) {
        CloseHandle(static_cast<HANDLE>(file_));
    }
#else
    if (data_) {
        munmap(data_, static_cast<size_t>(size_));
    }
    if (descriptor_ >= 0) {
        close(descriptor_);
    }
#endif
    data_ = nullptr;
    mapping_ = nullptr;
    file_ = nullptr;
    descriptor_ = -1;
    size_ = 0;
    writable_ = false;
}

}  // namespace terrain

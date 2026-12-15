// TerrainCore: a whole file mapped into memory. Big maps (a planet's heights) are read through it,
// so that only the parts in use are in memory; planetgen also writes its biggest fields through it.
#pragma once

#include "Terrain/TerrainApi.h"

#include <cstdint>
#include <string>

namespace terrain {

class MappedFile {
public:
    MappedFile() = default;
    TERRAINCORE_API ~MappedFile();
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;

    // Maps an existing file for reading.
    TERRAINCORE_API bool Open(const std::string& path, std::string* error = nullptr);
    // Makes a file of this many bytes (all zero) and maps it for reading and writing.
    TERRAINCORE_API bool Create(const std::string& path, uint64_t bytes, std::string* error = nullptr);
    // The same for scratch: the system keeps it in memory while it can, and it is deleted on Close.
    TERRAINCORE_API bool CreateTemporary(const std::string& path, uint64_t bytes, std::string* error = nullptr);
    TERRAINCORE_API void Close();

    bool IsOpen() const { return data_ != nullptr; }
    const void* Data() const { return data_; }
    void* MutableData() const { return writable_ ? data_ : nullptr; }
    uint64_t Size() const { return size_; }

private:
    bool Make(const std::string& path, uint64_t bytes, std::string* error, bool temporary);

    void* data_ = nullptr;
    uint64_t size_ = 0;
    bool writable_ = false;
    void* file_ = nullptr;     // the platform's handles
    void* mapping_ = nullptr;
    int descriptor_ = -1;
};

}  // namespace terrain

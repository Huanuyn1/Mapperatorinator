#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace harker::platform {

// One file inside an archive.
struct ZipEntry {
  std::string name;
  std::uint64_t size = 0;        // the bytes it has when it is taken out
  std::uint64_t compressed = 0;  // the bytes it has inside the archive
  std::uint16_t method = 0;      // 0: stored as it is, 8: deflated
  std::uint64_t offset = 0;      // where its local header is in the archive
};

// Reads a ZIP archive: an osu! `.osz` package is one. The whole file is read
// into memory once; an entry is then taken out with read().
//
// Only what a package needs is here: entries stored as they are and entries
// deflated (the two ways ZIP files are written), and no writing. The inflate
// is the one from RFC 1951, written out in zip_reader.cpp, so that nothing
// has to be linked in for it.
class ZipReader {
 public:
  // Opens the archive at `path`. Returns false and says why in `error` when
  // the file cannot be read or is not a ZIP archive.
  bool open(const std::string& path, std::string* error);
  // Opens an archive that is already in memory.
  bool open(std::vector<std::uint8_t> data, std::string* error);

  const std::vector<ZipEntry>& entries() const { return entries_; }

  // The bytes of one entry. Returns false and says why in `error` when the
  // entry is damaged, uses a method this does not know, or does not come out
  // the way the archive says it should.
  bool read(const ZipEntry& entry, std::vector<std::uint8_t>* out, std::string* error) const;

 private:
  std::vector<std::uint8_t> data_;
  std::vector<ZipEntry> entries_;
};

// The CRC-32 of a run of bytes, as ZIP files store it.
std::uint32_t zip_crc32(const std::uint8_t* data, std::size_t size);

}  // namespace harker::platform

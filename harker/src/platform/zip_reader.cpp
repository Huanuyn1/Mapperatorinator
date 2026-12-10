#include "platform/zip_reader.hpp"

#include <bit>
#include <cstdio>
#include <cstring>
#include <new>
#include <utility>

namespace harker::platform {
namespace {

std::uint16_t le16(const std::uint8_t* p) {
  return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

std::uint32_t le32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

constexpr std::uint32_t kEndOfDirectory = 0x06054b50;
constexpr std::uint32_t kDirectoryEntry = 0x02014b50;
constexpr std::uint32_t kLocalHeader = 0x04034b50;

// --- inflate: RFC 1951 ---------------------------------------------------------
//
// A bit reader that keeps a 64-bit buffer full, and two canonical Huffman
// tables per block. A code is looked up in a table indexed by the next bits
// of the stream; only a code longer than the table's reach is walked one bit
// at a time. The output goes straight into a buffer as large as the archive
// says the entry is, which the caller checks the size of afterwards.
//
// The first version decoded every code one bit at a time and appended every
// byte: 40 MB of audio, which deflate hardly shrinks, took four seconds.

// What a length code and a distance code stand for, and how many extra bits
// follow each of them.
constexpr std::uint16_t kLengthBase[29] = {3,  4,  5,  6,  7,  8,  9,  10,  11,  13,
                                           15, 17, 19, 23, 27, 31, 35, 43,  51,  59,
                                           67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::uint16_t kLengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                            2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::uint16_t kDistanceBase[30] = {
    1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
    193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::uint16_t kDistanceExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                              6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

class Inflater {
 public:
  Inflater(const std::uint8_t* data, std::size_t size, std::size_t expected)
      : data_(data), size_(size), limit_(expected) {}

  // `out` is filled with the `expected` bytes of the stream, or with as many
  // as came out before it went wrong.
  bool run(std::vector<std::uint8_t>* out) {
    out->resize(limit_);
    out_ = out->data();
    for (;;) {
      std::uint32_t last = 0;
      std::uint32_t type = 0;
      if (!bits(1, &last) || !bits(2, &type)) return false;
      if (type == 0) {
        if (!stored()) return false;
      } else if (type == 1) {
        if (!fixed()) return false;
      } else if (type == 2) {
        if (!dynamic()) return false;
      } else {
        return false;
      }
      if (last != 0) {
        out->resize(produced_);
        return true;
      }
    }
  }

 private:
  struct Huffman {
    std::uint16_t counts[16] = {};
    std::vector<std::uint16_t> symbols;  // in code order
    // The codes no longer than `root` bits, by the next `root` bits of the
    // stream: the symbol, and the length of its code. Zero where no such
    // code starts with those bits.
    int root = 0;
    std::vector<std::uint16_t> fast;
  };

  // The buffer is little-endian on the wire, and the word is read as the
  // processor keeps it.
  static_assert(std::endian::native == std::endian::little,
                "the bit reader loads little-endian words");

  // Fills the buffer to at least 56 bits, when the input has that many left.
  // The bits above the count are the bytes that come next, already loaded:
  // loading them again later puts the same bits in the same place.
  void fill() {
    if (position_ + 8 <= size_) {
      std::uint64_t word = 0;
      std::memcpy(&word, data_ + position_, sizeof(word));
      bit_buffer_ |= word << bit_count_;
      position_ += static_cast<std::size_t>((63 - bit_count_) >> 3);
      bit_count_ |= 56;
    } else {
      while (bit_count_ <= 56 && position_ < size_) {
        bit_buffer_ |= static_cast<std::uint64_t>(data_[position_++]) << bit_count_;
        bit_count_ += 8;
      }
    }
  }

  // Hands out `need` bits, least significant first.
  bool bits(int need, std::uint32_t* value) {
    if (bit_count_ < need) fill();
    if (bit_count_ < need) return false;
    *value = static_cast<std::uint32_t>(bit_buffer_ & ((1ull << need) - 1ull));
    bit_buffer_ >>= need;
    bit_count_ -= need;
    return true;
  }

  // The bits of `value`, lowest first: `length` of them.
  static std::uint32_t reverse(std::uint32_t value, int length) {
    std::uint32_t out = 0;
    for (int i = 0; i < length; ++i) {
      out = (out << 1) | (value & 1u);
      value >>= 1;
    }
    return out;
  }

  // Reads the code lengths of `count` symbols into `table`, whose lookup
  // table is indexed by `root` bits. Returns false when the lengths describe
  // more codes than there are.
  static bool build(Huffman* table, const std::uint16_t* lengths, int count, int root) {
    for (int length = 0; length <= 15; ++length) table->counts[length] = 0;
    for (int symbol = 0; symbol < count; ++symbol) table->counts[lengths[symbol]]++;
    table->root = root;
    table->fast.assign(std::size_t{1} << root, 0);
    if (table->counts[0] == count) return true;  // no codes at all: an empty table
    int left = 1;
    for (int length = 1; length <= 15; ++length) {
      left <<= 1;
      left -= table->counts[length];
      if (left < 0) return false;  // the lengths describe more codes than there are
    }
    std::uint16_t offsets[16] = {};
    for (int length = 1; length < 15; ++length) {
      offsets[length + 1] = static_cast<std::uint16_t>(offsets[length] + table->counts[length]);
    }
    table->symbols.assign(static_cast<std::size_t>(count), 0);
    for (int symbol = 0; symbol < count; ++symbol) {
      if (lengths[symbol] != 0) table->symbols[offsets[lengths[symbol]]++] = static_cast<std::uint16_t>(symbol);
    }

    // The lookup table: every code no longer than `root`, at every slot its
    // bits can start with. A code is sent most significant bit first and the
    // stream hands out bits least significant first, so the bits of a code
    // are reversed in the index.
    std::uint32_t code = 0;
    int index = 0;
    for (int length = 1; length <= root; ++length) {
      const int at_length = table->counts[length];
      for (int i = 0; i < at_length; ++i) {
        const std::uint16_t entry =
            static_cast<std::uint16_t>((table->symbols[static_cast<std::size_t>(index + i)] << 4) | length);
        const std::uint32_t first = reverse(code + static_cast<std::uint32_t>(i), length);
        for (std::uint32_t slot = first; slot < (1u << root); slot += 1u << length) {
          table->fast[slot] = entry;
        }
      }
      index += at_length;
      code = (code + static_cast<std::uint32_t>(at_length)) << 1;
    }
    return true;
  }

  // The symbol the next code stands for, or -1 when the bits are not a code
  // or the input ends inside one.
  int decode(const Huffman& table) {
    if (bit_count_ < 15) fill();
    const std::uint32_t entry = table.fast[bit_buffer_ & ((1u << table.root) - 1u)];
    const int length = entry & 15;
    if (length != 0 && length <= bit_count_) {
      bit_buffer_ >>= length;
      bit_count_ -= length;
      return entry >> 4;
    }
    // A code longer than the table's reach, or the end of the input: one bit
    // at a time, walking the lengths.
    int code = 0;
    int first = 0;
    int index = 0;
    for (int bit_length = 1; bit_length <= 15; ++bit_length) {
      std::uint32_t bit = 0;
      if (!bits(1, &bit)) return -1;
      code |= static_cast<int>(bit);
      const int count = table.counts[bit_length];
      if (code - count < first) return table.symbols[static_cast<std::size_t>(index + (code - first))];
      index += count;
      first += count;
      first <<= 1;
      code <<= 1;
    }
    return -1;
  }

  bool stored() {
    // The rest of the current byte is skipped, and the whole bytes still in
    // the buffer go back to the input: the length comes as two 16-bit words,
    // followed by its own complement.
    position_ -= static_cast<std::size_t>(bit_count_ / 8);
    bit_buffer_ = 0;
    bit_count_ = 0;
    if (position_ + 4 > size_) return false;
    const std::uint16_t length = le16(data_ + position_);
    const std::uint16_t check = le16(data_ + position_ + 2);
    position_ += 4;
    if (static_cast<std::uint16_t>(~length) != check) return false;
    if (position_ + length > size_) return false;
    if (length > limit_ - produced_) return false;
    std::memcpy(out_ + produced_, data_ + position_, length);
    produced_ += length;
    position_ += length;
    return true;
  }

  // Decodes the symbols of one block. The fast path keeps the reader's state
  // in local variables, which the processor holds in registers: written
  // through a byte pointer, a member has to be read again on every byte.
  // When the input is down to its last bytes it stops, and codes_careful()
  // goes on from where it was.
  bool codes(const Huffman& lengths, const Huffman& distances) {
    const std::uint16_t* const length_fast = lengths.fast.data();
    const std::uint32_t length_mask = (1u << lengths.root) - 1u;
    const std::uint16_t* const length_symbols = lengths.symbols.data();
    const std::uint16_t* const distance_fast = distances.fast.data();
    const std::uint32_t distance_mask = (1u << distances.root) - 1u;
    const std::uint16_t* const distance_symbols = distances.symbols.data();
    const std::uint8_t* const data = data_;
    const std::size_t size = size_;
    std::uint8_t* const out = out_;
    const std::size_t limit = limit_;
    std::size_t position = position_;
    std::uint64_t buffer = bit_buffer_;
    int count = bit_count_;
    std::size_t produced = produced_;
    // What is half done when the loop stops: the index of a length code
    // whose match is not finished yet, or -1. `pending_length` is the length
    // of that match once its extra bits have been read, zero before.
    int pending_index = -1;
    std::size_t pending_length = 0;

    for (;;) {
      // Enough for a code of up to 15 bits.
      if (count < 15) {
        if (position + 8 > size) break;  // the last bytes of the input
        std::uint64_t word = 0;
        std::memcpy(&word, data + position, sizeof(word));
        buffer |= word << count;
        position += static_cast<std::size_t>((63 - count) >> 3);
        count |= 56;
      }
      const std::uint32_t entry = length_fast[buffer & length_mask];
      std::uint32_t symbol = entry >> 4;
      int length = static_cast<int>(entry & 15);
      if (length == 0) {
        // A code longer than the table's reach: walk the lengths, one bit at
        // a time. The buffer holds 15 bits here.
        int code = 0;
        int first = 0;
        int index = 0;
        for (int bits = 1; bits <= 15; ++bits) {
          code |= static_cast<int>((buffer >> (bits - 1)) & 1u);
          const int at_length = lengths.counts[bits];
          if (code - at_length < first) {
            symbol = length_symbols[index + (code - first)];
            length = bits;
            break;
          }
          index += at_length;
          first = (first + at_length) << 1;
          code <<= 1;
        }
        if (length == 0) {
          position_ = position;
          bit_buffer_ = buffer;
          bit_count_ = count;
          produced_ = produced;
          return false;  // the bits are not a code
        }
      } else if (length > count) {
        break;  // the end of the input
      }
      buffer >>= length;
      count -= length;
      if (symbol < 256) {
        if (produced >= limit) {
          position_ = position;
          bit_buffer_ = buffer;
          bit_count_ = count;
          produced_ = produced;
          return false;
        }
        out[produced++] = static_cast<std::uint8_t>(symbol);
        continue;
      }
      if (symbol == 256) {
        position_ = position;
        bit_buffer_ = buffer;
        bit_count_ = count;
        produced_ = produced;
        return true;
      }

      // A match: the extra bits of its length, then the code of its distance
      // and the extra bits of that: 5 + 15 + 13 bits at most.
      const std::uint32_t index = symbol - 257;
      if (index >= 29) {
        position_ = position;
        bit_buffer_ = buffer;
        bit_count_ = count;
        produced_ = produced;
        return false;
      }
      pending_index = static_cast<int>(index);
      if (count < 33) {
        if (position + 8 > size) break;
        std::uint64_t word = 0;
        std::memcpy(&word, data + position, sizeof(word));
        buffer |= word << count;
        position += static_cast<std::size_t>((63 - count) >> 3);
        count |= 56;
      }
      pending_length = kLengthBase[index] + (buffer & ((1u << kLengthExtra[index]) - 1u));
      buffer >>= kLengthExtra[index];
      count -= kLengthExtra[index];
      const std::uint32_t distance_entry = distance_fast[buffer & distance_mask];
      std::uint32_t distance_symbol = distance_entry >> 4;
      int distance_length = static_cast<int>(distance_entry & 15);
      if (distance_length == 0) {
        // A distance code longer than the table's reach.
        int code = 0;
        int first = 0;
        int at = 0;
        for (int bits = 1; bits <= 15; ++bits) {
          code |= static_cast<int>((buffer >> (bits - 1)) & 1u);
          const int at_length = distances.counts[bits];
          if (code - at_length < first) {
            distance_symbol = distance_symbols[at + (code - first)];
            distance_length = bits;
            break;
          }
          at += at_length;
          first = (first + at_length) << 1;
          code <<= 1;
        }
        if (distance_length == 0) {
          position_ = position;
          bit_buffer_ = buffer;
          bit_count_ = count;
          produced_ = produced;
          return false;
        }
      } else if (distance_length > count) {
        break;  // the end of the input
      }
      buffer >>= distance_length;
      count -= distance_length;
      if (distance_symbol >= 30) {
        position_ = position;
        bit_buffer_ = buffer;
        bit_count_ = count;
        produced_ = produced;
        return false;
      }
      const std::size_t distance =
          kDistanceBase[distance_symbol] + (buffer & ((1u << kDistanceExtra[distance_symbol]) - 1u));
      buffer >>= kDistanceExtra[distance_symbol];
      count -= kDistanceExtra[distance_symbol];
      if (distance > produced || pending_length > limit - produced) {
        position_ = position;
        bit_buffer_ = buffer;
        bit_count_ = count;
        produced_ = produced;
        return false;
      }
      // The bytes are copied one at a time when a run overlaps itself.
      std::uint8_t* to = out + produced;
      const std::uint8_t* from = to - distance;
      if (distance >= pending_length) {
        std::memcpy(to, from, pending_length);
      } else {
        for (std::size_t i = 0; i < pending_length; ++i) to[i] = from[i];
      }
      produced += pending_length;
      pending_index = -1;
      pending_length = 0;
    }

    position_ = position;
    bit_buffer_ = buffer;
    bit_count_ = count;
    produced_ = produced;
    return codes_careful(lengths, distances, pending_index, pending_length);
  }

  // The same, one bit at a time, from where the fast path stopped: in the
  // middle of a match (`pending_index` is its length code, whose extra bits
  // are already read when `pending_length` is not zero), or between symbols.
  bool codes_careful(const Huffman& lengths, const Huffman& distances, int pending_index,
                     std::size_t pending_length) {
    if (pending_index >= 0) {
      std::size_t match_length = pending_length;
      if (match_length == 0) {
        std::uint32_t extra = 0;
        if (!bits(kLengthExtra[pending_index], &extra)) return false;
        match_length = kLengthBase[pending_index] + extra;
      }
      if (!match(distances, match_length)) return false;
    }
    for (;;) {
      const int symbol = decode(lengths);
      if (symbol < 0) return false;
      if (symbol < 256) {
        if (produced_ >= limit_) return false;
        out_[produced_++] = static_cast<std::uint8_t>(symbol);
      } else if (symbol == 256) {
        return true;
      } else {
        const int index = symbol - 257;
        if (index >= 29) return false;
        std::uint32_t extra = 0;
        if (!bits(kLengthExtra[index], &extra)) return false;
        if (!match(distances, kLengthBase[index] + extra)) return false;
      }
    }
  }

  // Copies `match_length` bytes from `distance` back, once the code of the
  // distance and its extra bits have been read.
  bool match(const Huffman& distances, std::size_t match_length) {
    const int symbol = decode(distances);
    if (symbol < 0 || symbol >= 30) return false;
    std::uint32_t extra = 0;
    if (!bits(kDistanceExtra[symbol], &extra)) return false;
    const std::size_t distance = kDistanceBase[symbol] + extra;
    if (distance > produced_ || match_length > limit_ - produced_) return false;
    std::uint8_t* to = out_ + produced_;
    const std::uint8_t* from = to - distance;
    if (distance >= match_length) {
      std::memcpy(to, from, match_length);
    } else {
      // A run that overlaps itself.
      for (std::size_t i = 0; i < match_length; ++i) to[i] = from[i];
    }
    produced_ += match_length;
    return true;
  }

  bool fixed() {
    std::uint16_t lengths[288];
    for (int i = 0; i < 144; ++i) lengths[i] = 8;
    for (int i = 144; i < 256; ++i) lengths[i] = 9;
    for (int i = 256; i < 280; ++i) lengths[i] = 7;
    for (int i = 280; i < 288; ++i) lengths[i] = 8;
    std::uint16_t distances[30];
    for (int i = 0; i < 30; ++i) distances[i] = 5;
    return build(&length_table_, lengths, 288, 10) && build(&distance_table_, distances, 30, 9) &&
           codes(length_table_, distance_table_);
  }

  bool dynamic() {
    static const int kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    std::uint32_t length_count = 0;
    std::uint32_t distance_count = 0;
    std::uint32_t code_count = 0;
    if (!bits(5, &length_count) || !bits(5, &distance_count) || !bits(4, &code_count)) return false;
    length_count += 257;
    distance_count += 1;
    code_count += 4;
    if (length_count > 286 || distance_count > 30) return false;
    std::uint16_t lengths[286 + 30] = {};
    for (std::uint32_t i = 0; i < code_count; ++i) {
      std::uint32_t value = 0;
      if (!bits(3, &value)) return false;
      lengths[kOrder[i]] = static_cast<std::uint16_t>(value);
    }
    if (!build(&code_table_, lengths, 19, 7)) return false;
    std::uint32_t index = 0;
    while (index < length_count + distance_count) {
      const int symbol = decode(code_table_);
      if (symbol < 0) return false;
      if (symbol < 16) {
        lengths[index++] = static_cast<std::uint16_t>(symbol);
        continue;
      }
      std::uint16_t value = 0;
      std::uint32_t repeat = 0;
      if (symbol == 16) {
        if (index == 0) return false;
        value = lengths[index - 1];
        if (!bits(2, &repeat)) return false;
        repeat += 3;
      } else if (symbol == 17) {
        if (!bits(3, &repeat)) return false;
        repeat += 3;
      } else {
        if (!bits(7, &repeat)) return false;
        repeat += 11;
      }
      if (index + repeat > length_count + distance_count) return false;
      while (repeat-- > 0) lengths[index++] = value;
    }
    return build(&length_table_, lengths, static_cast<int>(length_count), 10) &&
           build(&distance_table_, lengths + length_count, static_cast<int>(distance_count), 9) &&
           codes(length_table_, distance_table_);
  }

  const std::uint8_t* data_;
  std::size_t size_;
  std::size_t position_ = 0;
  std::uint64_t bit_buffer_ = 0;
  int bit_count_ = 0;
  std::uint8_t* out_ = nullptr;
  std::size_t produced_ = 0;
  std::size_t limit_ = 0;
  // The tables of the block being decoded, kept so that a block does not
  // have to allocate them again.
  Huffman length_table_;
  Huffman distance_table_;
  Huffman code_table_;
};

}  // namespace

std::uint32_t zip_crc32(const std::uint8_t* data, std::size_t size) {
  static std::uint32_t table[256];
  static bool ready = false;
  if (!ready) {
    for (std::uint32_t i = 0; i < 256; ++i) {
      std::uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1u) != 0 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
    ready = true;
  }
  std::uint32_t crc = 0xFFFFFFFFu;
  for (std::size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
  return crc ^ 0xFFFFFFFFu;
}

bool ZipReader::open(const std::string& path, std::string* error) {
  std::FILE* file = std::fopen(path.c_str(), "rb");
  if (file == nullptr) {
    if (error != nullptr) *error = "cannot open " + path;
    return false;
  }
  std::vector<std::uint8_t> data;
  std::uint8_t chunk[65536];
  std::size_t got = 0;
  while ((got = std::fread(chunk, 1, sizeof(chunk), file)) > 0) data.insert(data.end(), chunk, chunk + got);
  std::fclose(file);
  return open(std::move(data), error);
}

bool ZipReader::open(std::vector<std::uint8_t> data, std::string* error) {
  data_ = std::move(data);
  entries_.clear();
  // The end-of-directory record is at the end, after a comment of up to 64 KB.
  std::size_t end = 0;
  bool found = false;
  const std::size_t limit = data_.size() > 22 + 65536 ? data_.size() - 22 - 65536 : 0;
  for (std::size_t at = data_.size() >= 22 ? data_.size() - 22 : 0;; --at) {
    if (le32(data_.data() + at) == kEndOfDirectory) {
      end = at;
      found = true;
      break;
    }
    if (at == limit) break;
  }
  if (!found) {
    if (error != nullptr) *error = "not a ZIP archive";
    return false;
  }
  const std::uint16_t count = le16(data_.data() + end + 10);
  std::size_t at = le32(data_.data() + end + 16);
  for (std::uint16_t i = 0; i < count; ++i) {
    if (at + 46 > data_.size() || le32(data_.data() + at) != kDirectoryEntry) {
      if (error != nullptr) *error = "the ZIP directory is damaged";
      entries_.clear();
      return false;
    }
    ZipEntry entry;
    entry.method = le16(data_.data() + at + 10);
    entry.compressed = le32(data_.data() + at + 20);
    entry.size = le32(data_.data() + at + 24);
    const std::uint16_t name_length = le16(data_.data() + at + 28);
    const std::uint16_t extra_length = le16(data_.data() + at + 30);
    const std::uint16_t comment_length = le16(data_.data() + at + 32);
    entry.offset = le32(data_.data() + at + 42);
    if (at + 46 + name_length > data_.size()) {
      if (error != nullptr) *error = "the ZIP directory is damaged";
      entries_.clear();
      return false;
    }
    entry.name.assign(reinterpret_cast<const char*>(data_.data() + at + 46), name_length);
    entries_.push_back(std::move(entry));
    at += 46 + name_length + extra_length + comment_length;
  }
  return true;
}

bool ZipReader::read(const ZipEntry& entry, std::vector<std::uint8_t>* out, std::string* error) const {
  out->clear();
  const auto fail = [error](const char* why) {
    if (error != nullptr) *error = why;
    return false;
  };
  if (entry.offset + 30 > data_.size() || le32(data_.data() + entry.offset) != kLocalHeader) {
    return fail("the entry's header is damaged");
  }
  const std::size_t start = entry.offset + 30 + le16(data_.data() + entry.offset + 26) +
                            le16(data_.data() + entry.offset + 28);
  if (start + entry.compressed > data_.size()) return fail("the entry runs past the end of the archive");
  if (entry.method == 0) {
    out->assign(data_.begin() + static_cast<std::ptrdiff_t>(start),
                data_.begin() + static_cast<std::ptrdiff_t>(start + entry.compressed));
  } else if (entry.method == 8) {
    // Deflate cannot turn a byte into more than 1032, so a size far beyond
    // that is the archive lying, and there is no reason to make room for it.
    if (entry.size > entry.compressed * 1032 + 1024) {
      return fail("the entry did not come out the size the archive says");
    }
    Inflater inflater(data_.data() + start, static_cast<std::size_t>(entry.compressed),
                      static_cast<std::size_t>(entry.size));
    try {
      if (!inflater.run(out)) return fail("the entry is compressed in a way that cannot be read");
    } catch (const std::bad_alloc&) {
      return fail("the entry is too large to take out");
    }
  } else {
    return fail("the entry is compressed in a way that cannot be read");
  }
  if (out->size() != entry.size) return fail("the entry did not come out the size the archive says");
  return true;
}

}  // namespace harker::platform

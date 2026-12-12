#include "app/library.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "platform/audio_convert.hpp"
#include "platform/zip_reader.hpp"

namespace harker::app {
namespace {

namespace fs = std::filesystem;

std::string lowered(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

}  // namespace

std::vector<Disk> scan_library(const std::string& directory) {
  std::vector<Disk> disks;
  std::error_code error;
  fs::directory_iterator it(directory, error);
  if (error) return disks;
  for (const fs::directory_entry& entry : it) {
    std::error_code kind;
    if (!entry.is_regular_file(kind) || kind) continue;
    const std::string file = entry.path().filename().string();
    if (!file.empty() && file.front() == '.') continue;
    const std::string extension = lowered(entry.path().extension().string());
    if (extension != ".osz" && extension != ".wav") continue;
    Disk disk;
    disk.name = entry.path().stem().string();
    disk.path = entry.path().string();
    disk.has_chart = extension == ".osz";
    disks.push_back(std::move(disk));
  }
  std::sort(disks.begin(), disks.end(), [](const Disk& a, const Disk& b) {
    const std::string left = lowered(a.name);
    const std::string right = lowered(b.name);
    return left != right ? left < right : a.path < b.path;
  });
  return disks;
}

bool extract_audio(const Disk& disk, std::string* error) {
  const auto fail = [error](const std::string& why) {
    if (error != nullptr) *error = why;
    return false;
  };
  platform::ZipReader package;
  if (!package.open(disk.path, error)) return false;
  const platform::ZipEntry* audio = nullptr;
  for (const platform::ZipEntry& entry : package.entries()) {
    if (lowered(fs::path(entry.name).extension().string()) != ".wav") continue;
    audio = &entry;
    break;
  }
  if (audio == nullptr) return fail("the package has no WAV audio in it");
  std::vector<std::uint8_t> bytes;
  if (!package.read(*audio, &bytes, error)) return false;

  const fs::path target = fs::path(disk.path).parent_path() / (fs::path(disk.name).string() + ".wav");
  std::error_code exists;
  if (fs::exists(target, exists)) return fail("there is already a file called " + target.filename().string());
  std::ofstream out(target, std::ios::binary);
  if (!out) return fail("cannot write " + target.string());
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  out.close();
  if (!out) {
    std::error_code ignored;
    fs::remove(target, ignored);
    return fail("cannot write " + target.string());
  }
  std::error_code removed;
  if (!fs::remove(disk.path, removed)) return fail("the package is still there: " + disk.path);
  return true;
}

bool read_package(const std::string& path, Package* out, std::string* error) {
  const auto fail = [error](const std::string& why) {
    if (error != nullptr) *error = why;
    return false;
  };
  platform::ZipReader package;
  if (!package.open(path, error)) return false;
  const platform::ZipEntry* chart = nullptr;
  const platform::ZipEntry* audio = nullptr;
  const platform::ZipEntry* mp3 = nullptr;
  for (const platform::ZipEntry& entry : package.entries()) {
    const std::string extension = lowered(fs::path(entry.name).extension().string());
    if (extension == ".osu" && chart == nullptr) chart = &entry;
    if (extension == ".wav" && audio == nullptr) audio = &entry;
    if (extension == ".mp3" && mp3 == nullptr) mp3 = &entry;
  }
  if (chart == nullptr) return fail("the package has no .osu chart in it");
  // A WAV is what the game plays; an mp3 is what most beatmaps come with,
  // and it has to be converted before it can be played.
  if (audio == nullptr) audio = mp3;
  if (audio == nullptr) return fail("the package has no audio in it");
  std::vector<std::uint8_t> bytes;
  if (!package.read(*chart, &bytes, error)) return false;
  out->osu_text.assign(bytes.begin(), bytes.end());
  out->chart_name = fs::path(chart->name).filename().string();
  if (!package.read(*audio, &out->audio, error)) return false;
  out->audio_name = fs::path(audio->name).filename().string();
  return true;
}

namespace {

// Appends `value` to `out`, least significant byte first.
void put16(std::vector<std::uint8_t>* out, std::uint32_t value) {
  out->push_back(static_cast<std::uint8_t>(value & 0xFFu));
  out->push_back(static_cast<std::uint8_t>((value >> 8) & 0xFFu));
}

void put32(std::vector<std::uint8_t>* out, std::uint32_t value) {
  put16(out, value & 0xFFFFu);
  put16(out, (value >> 16) & 0xFFFFu);
}

struct ZipFile {
  std::string name;
  std::vector<std::uint8_t> data;
};

// A ZIP archive of `files`, every one stored as it is.
std::vector<std::uint8_t> stored_zip(const std::vector<ZipFile>& files) {
  std::vector<std::uint8_t> out;
  std::vector<std::uint32_t> offsets;
  for (const ZipFile& file : files) {
    offsets.push_back(static_cast<std::uint32_t>(out.size()));
    const std::uint32_t crc = platform::zip_crc32(file.data.data(), file.data.size());
    put32(&out, 0x04034b50u);  // a local header
    put16(&out, 20);           // the version needed
    put16(&out, 0);            // flags
    put16(&out, 0);            // stored
    put16(&out, 0);            // time
    put16(&out, 0);            // date
    put32(&out, crc);
    put32(&out, static_cast<std::uint32_t>(file.data.size()));
    put32(&out, static_cast<std::uint32_t>(file.data.size()));
    put16(&out, static_cast<std::uint32_t>(file.name.size()));
    put16(&out, 0);  // no extra
    out.insert(out.end(), file.name.begin(), file.name.end());
    out.insert(out.end(), file.data.begin(), file.data.end());
  }
  const std::uint32_t directory = static_cast<std::uint32_t>(out.size());
  for (std::size_t i = 0; i < files.size(); ++i) {
    const ZipFile& file = files[i];
    put32(&out, 0x02014b50u);  // a directory entry
    put16(&out, 20);           // the version that made it
    put16(&out, 20);           // the version needed
    put16(&out, 0);
    put16(&out, 0);
    put16(&out, 0);
    put16(&out, 0);
    put32(&out, platform::zip_crc32(file.data.data(), file.data.size()));
    put32(&out, static_cast<std::uint32_t>(file.data.size()));
    put32(&out, static_cast<std::uint32_t>(file.data.size()));
    put16(&out, static_cast<std::uint32_t>(file.name.size()));
    put16(&out, 0);  // no extra
    put16(&out, 0);  // no comment
    put16(&out, 0);  // the first disk
    put16(&out, 0);  // no internal attributes
    put32(&out, 0);  // no external attributes
    put32(&out, offsets[i]);
    out.insert(out.end(), file.name.begin(), file.name.end());
  }
  const std::uint32_t directory_size = static_cast<std::uint32_t>(out.size()) - directory;
  put32(&out, 0x06054b50u);  // the end of the directory
  put16(&out, 0);
  put16(&out, 0);
  put16(&out, static_cast<std::uint32_t>(files.size()));
  put16(&out, static_cast<std::uint32_t>(files.size()));
  put32(&out, directory_size);
  put32(&out, directory);
  put16(&out, 0);  // no comment
  return out;
}

bool read_file(const std::string& path, std::vector<std::uint8_t>* out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}

bool write_file(const std::string& path, const std::vector<std::uint8_t>& bytes) {
  std::ofstream out(path, std::ios::binary);
  if (!out) return false;
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  out.close();
  return static_cast<bool>(out);
}

}  // namespace

bool write_package(const std::string& path, const std::string& osu_text, const std::string& osu_name,
                   const std::string& wav_path, std::string* error) {
  const auto fail = [error](const std::string& why) {
    if (error != nullptr) *error = why;
    return false;
  };
  std::vector<std::uint8_t> wav;
  if (!read_file(wav_path, &wav)) return fail("cannot read " + wav_path);
  ZipFile chart;
  chart.name = osu_name;
  chart.data.assign(osu_text.begin(), osu_text.end());
  ZipFile audio;
  audio.name = fs::path(wav_path).filename().string();
  audio.data = std::move(wav);
  if (!write_file(path, stored_zip({chart, audio}))) return fail("cannot write " + path);
  return true;
}

namespace {

// The chart's text with the name of the audio in it changed. A chart that
// does not name an audio keeps the one it has.
std::string rename_audio(const std::string& osu_text, const std::string& audio_name) {
  std::string out;
  out.reserve(osu_text.size() + audio_name.size());
  std::size_t at = 0;
  while (at < osu_text.size()) {
    std::size_t end = osu_text.find('\n', at);
    if (end == std::string::npos) end = osu_text.size();
    std::string line = osu_text.substr(at, end - at);
    const std::size_t first = line.find_first_not_of(" \t\r");
    if (first != std::string::npos && line.compare(first, 13, "AudioFilename") == 0) {
      line = "AudioFilename: " + audio_name;
    }
    out += line;
    if (end < osu_text.size()) out += '\n';
    at = end + 1;
  }
  return out;
}

}  // namespace

bool prepare_package(const std::string& path, const std::string& work_dir, int sample_rate,
                     std::string* prepared, std::string* error) {
  const auto fail = [error](const std::string& why) {
    if (error != nullptr) *error = why;
    return false;
  };
  Package package;
  if (!read_package(path, &package, error)) return false;
  const std::string extension = lowered(fs::path(package.audio_name).extension().string());
  if (extension == ".wav") {
    *prepared = path;
    return true;
  }
  // The audio is in another format. The game plays WAV and nothing else, so
  // it is converted with an external program and put back into a package.
  const fs::path directory = work_dir.empty() ? fs::path(path).parent_path() : fs::path(work_dir);
  const std::string stem = fs::path(path).stem().string();
  const fs::path original = directory / (stem + ".original." + extension);
  const fs::path wav = directory / (stem + ".converted.wav");
  const fs::path target = directory / (stem + ".converted.osz");
  std::error_code ignored;
  if (!write_file(original.string(), package.audio)) return fail("cannot write " + original.string());
  const bool converted =
      platform::convert_audio_to_wav(original.string(), wav.string(), sample_rate, error);
  fs::remove(original, ignored);
  if (!converted) {
    fs::remove(wav, ignored);
    return false;
  }
  // The chart names the audio it was made with, and it has to name the WAV
  // that is in the package now.
  const std::string chart = rename_audio(package.osu_text, wav.filename().string());
  const bool written = write_package(target.string(), chart,
                                     package.chart_name.empty() ? "beatmap.osu" : package.chart_name,
                                     wav.string(), error);
  fs::remove(wav, ignored);
  if (!written) {
    fs::remove(target, ignored);
    return false;
  }
  *prepared = target.string();
  return true;
}

bool copy_file(const std::string& from, const std::string& to, std::string* error) {
  std::vector<std::uint8_t> bytes;
  if (!read_file(from, &bytes)) {
    if (error != nullptr) *error = "cannot read " + from;
    return false;
  }
  if (!write_file(to, bytes)) {
    if (error != nullptr) *error = "cannot write " + to;
    return false;
  }
  return true;
}

bool remove_disk(const Disk& disk, std::string* error) {
  std::error_code removed;
  if (!std::filesystem::remove(disk.path, removed)) {
    if (error != nullptr) *error = "cannot remove " + disk.path;
    return false;
  }
  return true;
}

}  // namespace harker::app

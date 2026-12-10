#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace harker::app {

// One floppy on the rack: a file in the music directory.
struct Disk {
  // The file's name without its extension, for the label.
  std::string name;
  // The file.
  std::string path;
  // An `.osz` package holds the audio and its chart; a loose `.wav` has no
  // chart yet.
  bool has_chart = false;
};

// The files of a music directory that can go on the rack: `.osz` packages
// and loose `.wav` files, in the order of their names. A directory that does
// not exist has nothing in it.
std::vector<Disk> scan_library(const std::string& directory);

// Takes the audio out of a package and leaves it in its place: the `.osz`
// becomes a `.wav` next to it, and the package is removed. Returns false and
// says why in `error` when the package has no WAV audio in it, or a file of
// that name is already there.
bool extract_audio(const Disk& disk, std::string* error);

// Removes the file of a disk.
bool remove_disk(const Disk& disk, std::string* error);

// What a package holds that a run needs.
struct Package {
  std::string osu_text;             // the chart
  std::string audio_name;           // the name of the audio inside the package
  std::vector<std::uint8_t> audio;  // the audio, a WAV file
};

// Reads the chart and the audio out of an `.osz`: the `.osu` entry, and the
// `.wav` entry. The game decodes WAV and nothing else, so a package whose
// audio is another format is refused, with that said.
bool read_package(const std::string& path, Package* out, std::string* error);

// Makes an `.osz` out of a chart's text and a WAV file, stored and not
// compressed, the way osu! writes one.
bool write_package(const std::string& path, const std::string& osu_text, const std::string& osu_name,
                   const std::string& wav_path, std::string* error);

// Copies a file, replacing what is there.
bool copy_file(const std::string& from, const std::string& to, std::string* error);

}  // namespace harker::app

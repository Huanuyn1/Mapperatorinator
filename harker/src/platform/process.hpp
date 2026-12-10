#pragma once

#include <string>
#include <utility>
#include <vector>

namespace harker::platform {

// A child process whose output is read while it runs. Its standard output and
// its standard error go into one pipe, so a caller sees the lines in the order
// they were written. One implementation per system: posix/ and windows/.
class Process {
 public:
  Process() = default;
  ~Process();
  Process(const Process&) = delete;
  Process& operator=(const Process&) = delete;

  // Starts `argv[0]` with the arguments after it, with `environment` added to
  // what it inherits. Returns false and says why in `error` when it cannot be
  // started.
  bool start(const std::vector<std::string>& argv,
             const std::vector<std::pair<std::string, std::string>>& environment, std::string* error);

  // Whatever the process has written since the last call, appended to `out`;
  // waits up to `wait_ms` for some. Returns false once the process has ended
  // and there is nothing left to read.
  bool read(std::string* out, int wait_ms);

  // True while the process has not ended.
  bool running();

  // Ends the process.
  void kill();

  // Waits for the process to end and returns its exit status; -1 when it was
  // killed or never started.
  int wait();

 private:
#if defined(_WIN32)
  void* process_ = nullptr;
  void* thread_ = nullptr;
  void* read_ = nullptr;
#else
  int pid_ = -1;
  int fd_ = -1;
  bool reaped_ = false;
  int status_ = 0;
#endif
};

}  // namespace harker::platform

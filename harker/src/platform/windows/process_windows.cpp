#include "platform/process.hpp"

#include <windows.h>

#include <cstring>
#include <string>
#include <vector>

namespace harker::platform {
namespace {

// The command line for argv, as the C runtime of a child reads it: every
// argument in double quotes, and a backslash before a quote doubled.
std::string command_line(const std::vector<std::string>& argv) {
  std::string line;
  for (const std::string& arg : argv) {
    if (!line.empty()) line += ' ';
    line += '"';
    for (std::size_t i = 0; i < arg.size(); ++i) {
      std::size_t slashes = 0;
      while (i < arg.size() && arg[i] == '\\') {
        ++slashes;
        ++i;
      }
      if (i == arg.size()) {
        line.append(slashes * 2, '\\');
        break;
      }
      if (arg[i] == '"') {
        line.append(slashes * 2 + 1, '\\');
        line += '"';
      } else {
        line.append(slashes, '\\');
        line += arg[i];
      }
    }
    line += '"';
  }
  return line;
}

// The environment of this process as a block of "NAME=VALUE" strings, with
// `extra` appended: the form CreateProcess takes.
std::vector<char> environment_block(const std::vector<std::pair<std::string, std::string>>& extra) {
  std::vector<char> block;
  const char* inherited = GetEnvironmentStringsA();
  if (inherited != nullptr) {
    for (const char* entry = inherited; *entry != '\0'; entry += std::strlen(entry) + 1) {
      block.insert(block.end(), entry, entry + std::strlen(entry) + 1);
    }
    FreeEnvironmentStringsA(inherited);
  }
  for (const auto& [name, value] : extra) {
    const std::string entry = name + "=" + value;
    block.insert(block.end(), entry.begin(), entry.end());
    block.push_back('\0');
  }
  block.push_back('\0');
  return block;
}

}  // namespace

Process::~Process() {
  if (process_ != nullptr) {
    if (running()) TerminateProcess(process_, 1);
    CloseHandle(process_);
  }
  if (thread_ != nullptr) CloseHandle(thread_);
  if (read_ != nullptr) CloseHandle(read_);
}

bool Process::start(const std::vector<std::string>& argv,
                    const std::vector<std::pair<std::string, std::string>>& environment,
                    std::string* error) {
  const auto fail = [error](const std::string& why) {
    if (error != nullptr) *error = why;
    return false;
  };
  if (process_ != nullptr) return fail("the process is already started");
  if (argv.empty()) return fail("there is no program to run");

  SECURITY_ATTRIBUTES inheritable = {sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
  HANDLE read = nullptr;
  HANDLE write = nullptr;
  if (!CreatePipe(&read, &write, &inheritable, 0)) return fail("CreatePipe failed");
  // The child gets the writing end; the reading end stays with this process.
  SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
  // Nothing is typed at the child: its standard input is the null device.
  HANDLE null = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ, &inheritable, OPEN_EXISTING, 0, nullptr);

  STARTUPINFOA startup = {};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = null;
  startup.hStdOutput = write;
  startup.hStdError = write;
  PROCESS_INFORMATION info = {};
  std::string line = command_line(argv);
  std::vector<char> block = environment_block(environment);
  const BOOL started = CreateProcessA(nullptr, line.data(), nullptr, nullptr, TRUE, 0, block.data(),
                                      nullptr, &startup, &info);
  CloseHandle(write);
  if (null != INVALID_HANDLE_VALUE) CloseHandle(null);
  if (!started) {
    CloseHandle(read);
    return fail("CreateProcess failed");
  }
  process_ = info.hProcess;
  thread_ = info.hThread;
  read_ = read;
  return true;
}

bool Process::read(std::string* out, int wait_ms) {
  if (read_ == nullptr) return false;
  DWORD available = 0;
  if (PeekNamedPipe(read_, nullptr, 0, nullptr, &available, nullptr) && available > 0) {
    char buffer[4096];
    DWORD got = 0;
    const DWORD want = available < sizeof(buffer) ? available : static_cast<DWORD>(sizeof(buffer));
    if (ReadFile(read_, buffer, want, &got, nullptr) && got > 0) {
      out->append(buffer, got);
      return true;
    }
  }
  Sleep(static_cast<DWORD>(wait_ms < 0 ? 0 : wait_ms));
  return running();
}

bool Process::running() {
  if (process_ == nullptr) return false;
  DWORD code = 0;
  return GetExitCodeProcess(process_, &code) && code == STILL_ACTIVE;
}

void Process::kill() {
  if (process_ != nullptr) TerminateProcess(process_, 1);
}

int Process::wait() {
  if (process_ == nullptr) return -1;
  WaitForSingleObject(process_, INFINITE);
  DWORD code = 0;
  if (!GetExitCodeProcess(process_, &code)) return -1;
  return static_cast<int>(code);
}

}  // namespace harker::platform

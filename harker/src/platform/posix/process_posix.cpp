#include "platform/process.hpp"

#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace harker::platform {

Process::~Process() {
  if (pid_ > 0 && !reaped_) {
    ::kill(pid_, SIGKILL);
    int status = 0;
    ::waitpid(pid_, &status, 0);
  }
  if (fd_ >= 0) ::close(fd_);
}

bool Process::start(const std::vector<std::string>& argv,
                    const std::vector<std::pair<std::string, std::string>>& environment,
                    std::string* error) {
  const auto fail = [error](const std::string& why) {
    if (error != nullptr) *error = why;
    return false;
  };
  if (pid_ > 0 || fd_ >= 0) return fail("the process is already started");
  if (argv.empty()) return fail("there is no program to run");

  int fds[2] = {-1, -1};
  if (::pipe(fds) != 0) return fail(std::string("pipe: ") + std::strerror(errno));

  // Everything the child needs is made ready before the fork: between the
  // fork and the exec the child may only do what is safe in a signal handler.
  std::vector<char*> args;
  args.reserve(argv.size() + 1);
  for (const std::string& arg : argv) args.push_back(const_cast<char*>(arg.c_str()));
  args.push_back(nullptr);

  const pid_t pid = ::fork();
  if (pid < 0) {
    const std::string why = std::string("fork: ") + std::strerror(errno);
    ::close(fds[0]);
    ::close(fds[1]);
    return fail(why);
  }
  if (pid == 0) {
    ::close(fds[0]);
    ::dup2(fds[1], STDOUT_FILENO);
    ::dup2(fds[1], STDERR_FILENO);
    if (fds[1] > STDERR_FILENO) ::close(fds[1]);
    // Nothing is typed at the child: its standard input is /dev/null.
    const int null = ::open("/dev/null", O_RDONLY);
    if (null >= 0) {
      ::dup2(null, STDIN_FILENO);
      if (null > STDERR_FILENO) ::close(null);
    }
    for (const auto& [name, value] : environment) ::setenv(name.c_str(), value.c_str(), 1);
    ::execvp(args[0], args.data());
    ::_exit(127);
  }

  ::close(fds[1]);
  pid_ = pid;
  fd_ = fds[0];
  reaped_ = false;
  status_ = 0;
  const int flags = ::fcntl(fd_, F_GETFL, 0);
  if (flags >= 0) ::fcntl(fd_, F_SETFL, flags | O_NONBLOCK);
  return true;
}

bool Process::read(std::string* out, int wait_ms) {
  if (fd_ < 0) return false;
  for (;;) {
    struct pollfd pfd = {fd_, POLLIN, 0};
    const int ready = ::poll(&pfd, 1, wait_ms);
    if (ready < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    if (ready == 0) return running();  // nothing yet; false once it has ended
    char buffer[4096];
    const ssize_t got = ::read(fd_, buffer, sizeof(buffer));
    if (got > 0) {
      out->append(buffer, static_cast<std::size_t>(got));
      return true;
    }
    if (got == 0) return false;  // the writer is gone: that was all of it
    if (errno == EINTR || errno == EAGAIN) continue;
    return false;
  }
}

bool Process::running() {
  if (pid_ <= 0 || reaped_) return false;
  int status = 0;
  const pid_t done = ::waitpid(pid_, &status, WNOHANG);
  if (done == 0) return true;
  reaped_ = true;
  status_ = status;
  return false;
}

void Process::kill() {
  if (pid_ > 0 && !reaped_) ::kill(pid_, SIGKILL);
}

int Process::wait() {
  if (pid_ <= 0) return -1;
  if (!reaped_) {
    int status = 0;
    ::waitpid(pid_, &status, 0);
    reaped_ = true;
    status_ = status;
  }
  return WIFEXITED(status_) ? WEXITSTATUS(status_) : -1;
}

}  // namespace harker::platform
